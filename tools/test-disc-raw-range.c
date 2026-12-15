// Behavioral harness for NativeDiscImage_ReadRawSectors, the raw sector range
// read behind XA music streaming and the STR video reader. It includes the
// production disc image unit and its filesystem layer directly, so the
// assertions run against the code main.c compiles, on a synthetic raw disc.
//
// The block read is ported from CTR Native Expanded by thecodingbob
// (https://github.com/thecodingbob/ctr-native, commits d009365863 and
// 9ff4b1fb46, range test in tests/test_disc_images.c), adapted to this tree's
// single mounted disc.
//
//   cc -Wall -Wextra -I . -I include -o /tmp/test-disc-raw-range tools/test-disc-raw-range.c
//
// Covers:
//   * a range longer than one 64-sector read block comes back in order, with
//     the right bytes in every sector
//   * a range that ends on a block boundary and one that does not
//   * a range starting past the first sector
//   * the one-sector path returns the same bytes as the block path
//   * an empty range succeeds, and a range past the end of the file is rejected
//   * a bad sector header in the middle of a block fails the whole read
//
// Exit 0 = every assertion held; failures are printed otherwise.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "platform/native_fs_utf8.c"
#include "platform/native_disc_image.c"

static int g_checks;
static int g_failures;

static void expect(int condition, const char *name)
{
	g_checks++;
	if (!condition)
	{
		g_failures++;
		printf("FAIL: %s\n", name);
	}
}

#define DISC_SECTOR_SIZE   2352u
#define DISC_USER_OFFSET   24u
#define DISC_USER_SIZE     2048u
#define DISC_PVD_LBA       16u
#define DISC_ROOT_LBA      18u
#define DISC_CNF_LBA       19u
#define DISC_ROOT_SIZE     2048u
#define RANGE_LBA          20u
#define RANGE_SECTORS      150u
#define DISC_TOTAL_SECTORS (RANGE_LBA + RANGE_SECTORS)
#define RAW_USER_BYTES     2336u

static void putLE32(u8 *dst, u32 value)
{
	dst[0] = (u8)value;
	dst[1] = (u8)(value >> 8);
	dst[2] = (u8)(value >> 16);
	dst[3] = (u8)(value >> 24);
}

static void initRawSector(u8 *sector)
{
	memset(sector, 0, DISC_SECTOR_SIZE);
	memset(&sector[1], 0xFF, 10);
	sector[15] = 0x02;
	sector[18] = 0x08;
	sector[22] = 0x08;
}

static void setDirRecord(u8 *record, u32 lba, u32 size, u8 flags, const u8 *name, u8 nameLen)
{
	u32 length = 33u + nameLen;

	if ((length & 1u) != 0)
		length++;

	memset(record, 0, length);
	record[0] = (u8)length;
	putLE32(&record[2], lba);
	putLE32(&record[10], size);
	record[25] = flags;
	record[32] = nameLen;
	memcpy(&record[33], name, nameLen);
}

// A valid mountable disc whose sectors from RANGE_LBA on carry one byte value
// each (the sector's index within the range) across their whole user area.
static int buildDisc(const char *path)
{
	u8 *image = (u8 *)calloc(DISC_TOTAL_SECTORS, DISC_SECTOR_SIZE);
	u8 *pvd;
	u8 *root;
	char cnf[64];
	FILE *file;
	u32 sector;
	int ok;

	if (image == NULL)
		return 0;

	for (sector = 0; sector < DISC_TOTAL_SECTORS; sector++)
		initRawSector(&image[sector * DISC_SECTOR_SIZE]);

	pvd = &image[DISC_PVD_LBA * DISC_SECTOR_SIZE + DISC_USER_OFFSET];
	pvd[0] = 1;
	memcpy(&pvd[1], "CD001", 5);
	pvd[6] = 1;
	setDirRecord(&pvd[156], DISC_ROOT_LBA, DISC_ROOT_SIZE, 0x02, (const u8 *)"\0", 1);

	root = &image[DISC_ROOT_LBA * DISC_SECTOR_SIZE + DISC_USER_OFFSET];
	setDirRecord(&root[0], DISC_ROOT_LBA, DISC_ROOT_SIZE, 0x02, (const u8 *)"\0", 1);
	setDirRecord(&root[34], DISC_ROOT_LBA, DISC_ROOT_SIZE, 0x02, (const u8 *)"\x01", 1);
	snprintf(cnf, sizeof(cnf), "BOOT = cdrom:\\SCUS_944.26;1\r\n");
	setDirRecord(&root[68], DISC_CNF_LBA, (u32)strlen(cnf), 0x00, (const u8 *)"SYSTEM.CNF;1", 12);
	memcpy(&image[DISC_CNF_LBA * DISC_SECTOR_SIZE + DISC_USER_OFFSET], cnf, strlen(cnf));

	// The raw user area starts at byte 16; the mode 2 subheader fills its first 8.
	for (sector = 0; sector < RANGE_SECTORS; sector++)
		memset(&image[(RANGE_LBA + sector) * DISC_SECTOR_SIZE + 16], (int)sector + 1, RAW_USER_BYTES);

	file = fopen(path, "wb");
	ok = (file != NULL) && (fwrite(image, DISC_SECTOR_SIZE, DISC_TOTAL_SECTORS, file) == DISC_TOTAL_SECTORS);
	if (file != NULL)
		fclose(file);
	free(image);
	return ok;
}

// Every sector of `count` read from range offset `first` must hold its own value
// across its full user area.
static int rangeIsOrdered(const u8 *data, u32 first, u32 count)
{
	u32 i;

	for (i = 0; i < count; i++)
	{
		const u8 *sector = &data[(size_t)i * RAW_USER_BYTES];

		if ((sector[0] != (u8)(first + i + 1)) || (sector[RAW_USER_BYTES - 1] != (u8)(first + i + 1)) ||
		    (sector[RAW_USER_BYTES / 2] != (u8)(first + i + 1)))
			return 0;
	}
	return 1;
}

int main(void)
{
	char dir[] = "/tmp/ctr-disc-raw-range-XXXXXX";
	char path[256];
	struct NativeDiscImageFile range;
	u8 *out;
	u8 one[RAW_USER_BYTES];

	if (mkdtemp(dir) == NULL)
	{
		printf("FAIL: could not create a scratch directory\n");
		return 1;
	}
	snprintf(path, sizeof(path), "%s/ctr-u.bin", dir);

	out = (u8 *)malloc((size_t)RANGE_SECTORS * RAW_USER_BYTES);
	expect(out != NULL, "scratch buffer");
	expect(buildDisc(path), "synthetic disc is written");
	expect(NativeDiscImage_ValidateCandidate(path, 1) == NATIVE_DISC_IMAGE_VALID, "synthetic disc mounts");

	range.lba = RANGE_LBA;
	range.size = RANGE_SECTORS * RAW_USER_BYTES;

	memset(out, 0, (size_t)RANGE_SECTORS * RAW_USER_BYTES);
	expect(NativeDiscImage_ReadRawSectors(&range, 0, RANGE_SECTORS, out), "a range longer than one block is read");
	expect(rangeIsOrdered(out, 0, RANGE_SECTORS), "every sector of the long range lands at its own offset");

	memset(out, 0, (size_t)RANGE_SECTORS * RAW_USER_BYTES);
	expect(NativeDiscImage_ReadRawSectors(&range, 0, 64, out) && rangeIsOrdered(out, 0, 64), "exactly one block is read in order");
	expect(NativeDiscImage_ReadRawSectors(&range, 0, 128, out) && rangeIsOrdered(out, 0, 128), "exactly two blocks are read in order");
	expect(NativeDiscImage_ReadRawSectors(&range, 0, 65, out) && rangeIsOrdered(out, 0, 65), "one block and one sector are read in order");
	expect(NativeDiscImage_ReadRawSectors(&range, 3, 140, out) && rangeIsOrdered(out, 3, 140), "a range starting at sector 3 is read in order");

	expect(NativeDiscImage_ReadRawSectors(&range, 70, 1, one) && rangeIsOrdered(one, 70, 1), "the one-sector path reads the right sector");
	expect(NativeDiscImage_ReadRawSectors(&range, 70, 2, out) && memcmp(out, one, RAW_USER_BYTES) == 0,
	       "one-sector and block paths return the same bytes");

	expect(NativeDiscImage_ReadRawSectors(&range, 5, 0, out), "an empty range succeeds");
	expect(!NativeDiscImage_ReadRawSectors(&range, 3, RANGE_SECTORS, out), "a range past the end of the file is rejected");
	expect(!NativeDiscImage_ReadRawSectors(&range, 0, RANGE_SECTORS + 1, out), "one sector too many is rejected");
	expect(!NativeDiscImage_ReadRawSectors(&range, RANGE_SECTORS + 1, 1, out), "a start past the end of the file is rejected");
	expect(NativeDiscImage_ReadRawSectors(&range, RANGE_SECTORS - 2, 2, out) && rangeIsOrdered(out, RANGE_SECTORS - 2, 2),
	       "a range ending exactly at the end of the file is read");

	// Damage the sync pattern of one sector in the middle of the second block.
	{
		FILE *file = fopen(path, "r+b");
		u8 bad = 0x55;

		expect(file != NULL, "disc reopened for damage");
		if (file != NULL)
		{
			fseek(file, (long)((RANGE_LBA + 100u) * DISC_SECTOR_SIZE + 5u), SEEK_SET);
			fwrite(&bad, 1, 1, file);
			fclose(file);
		}
	}
	expect(!NativeDiscImage_ReadRawSectors(&range, 0, RANGE_SECTORS, out), "a bad sector header inside a block fails the read");
	expect(NativeDiscImage_ReadRawSectors(&range, 0, 64, out) && rangeIsOrdered(out, 0, 64), "blocks before the bad sector still read");
	expect(!NativeDiscImage_ReadRawSectors(&range, 100, 1, out), "the one-sector path rejects the bad header too");

	free(out);
	unlink(path);
	rmdir(dir);

	printf("%d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? 0 : 1;
}
