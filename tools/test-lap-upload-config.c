// cc -m32 -Wall -Wextra -DCTR_AP -DCTR_NATIVE -DCTR_AP_LAP_UPLOAD -DBUILD=926 -I ap -I . -I include -o /tmp/test-lap-upload-config tools/test-lap-upload-config.c -lm && /tmp/test-lap-upload-config

#include <assert.h>
#include <unistd.h>
#include <common.h>

struct sData sdata_static;

#define NativeFs_FlushDirectory FixtureFlushDirectory
#include "../platform/native_fs_utf8.c"
#undef NativeFs_FlushDirectory

static bool failDirectorySync;

static int NativeFs_FlushDirectory(const char *path)
{
	return failDirectorySync ? 0 : FixtureFlushDirectory(path);
}

#include "../platform/native_lap_upload_key.c"

int main(void)
{
	char directory[] = "/tmp/ctr-lap-config-XXXXXX";
	const char first[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
	const char other[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
	struct stat information;
	char saved[65];

	assert(mkdtemp(directory) && chdir(directory) == 0);
	assert(NativeLapUpload_Key(NULL, saved) == NATIVE_LAP_KEY_MISSING && !saved[0]);

	failDirectorySync = true;
	assert(NativeLapUpload_Key(first, saved) == NATIVE_LAP_KEY_ERROR && !saved[0]);
	failDirectorySync = false;
	assert(NativeLapUpload_Key(other, saved) == NATIVE_LAP_KEY_READY && strcmp(saved, first) == 0);
	assert(stat("lap-upload-key-v2.txt", &information) == 0 && (information.st_mode & 0777) == 0600);
	assert(NativeLapUpload_LegacyKey(saved) == NATIVE_LAP_KEY_MISSING);
	assert(rename("lap-upload-key-v2.txt", "lap-upload-key.txt") == 0);
	assert(NativeLapUpload_Key(NULL, saved) == NATIVE_LAP_KEY_MISSING);
	assert(NativeLapUpload_Key(other, saved) == NATIVE_LAP_KEY_READY && strcmp(saved, other) == 0);
	assert(NativeLapUpload_LegacyKey(saved) == NATIVE_LAP_KEY_READY && strcmp(saved, first) == 0);
	assert(!NativeFs_FileExists("config.ini"));
	FILE *settings = fopen("config.ini", "w");
	assert(settings && fputs("ordinary settings rewrite\n", settings) > 0 && fclose(settings) == 0);
	assert(NativeLapUpload_Key(NULL, saved) == NATIVE_LAP_KEY_READY && strcmp(saved, other) == 0);

	NativeFsLock *lock = NativeFs_TryLockFile("lap-upload-key.lock");
	assert(lock && NativeLapUpload_Key(other, saved) == NATIVE_LAP_KEY_ERROR && !saved[0]);
	NativeFs_UnlockFile(lock);
	assert(NativeLapUpload_Key(NULL, saved) == NATIVE_LAP_KEY_READY && strcmp(saved, other) == 0);

	assert(chmod("lap-upload-key-v2.txt", 0644) == 0);
	assert(NativeLapUpload_Key(other, saved) == NATIVE_LAP_KEY_ERROR && !saved[0]);
	assert(chmod("lap-upload-key-v2.txt", 0600) == 0);
	FILE *invalid = fopen("lap-upload-key-v2.txt", "w");
	assert(invalid && fputs("corrupt\n", invalid) > 0 && fclose(invalid) == 0);
	assert(NativeLapUpload_Key(other, saved) == NATIVE_LAP_KEY_ERROR && !saved[0]);
	assert(unlink("lap-upload-key-v2.txt") == 0 && symlink("config.ini", "lap-upload-key-v2.txt") == 0);
	assert(NativeLapUpload_Key(other, saved) == NATIVE_LAP_KEY_ERROR && !saved[0]);

	assert(unlink("config.ini") == 0 && unlink("lap-upload-key.lock") == 0 && unlink("lap-upload-key.txt") == 0);
	assert(unlink("lap-upload-key-v2.txt") == 0);
	assert(chdir("/") == 0 && rmdir(directory) == 0);
	puts("Lap upload key storage and legacy separation checks passed");
	return 0;
}
