#include "../ap/ap_lap_upload.h"
#include <platform/native_fs_utf8.h>

#include <errno.h>
#ifdef CTR_EXPANDED_AP
// The native client gets these from the files compiled before this one.
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#endif
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// Earlier clients sent the v1 key in manual requests. Only use it to
// authenticate existing queues. New installations never create a v1 key.
#define AP_LAP_UPLOAD_KEY_FILE "lap-upload-key-v2.txt"

static bool NativeLapUpload_ValidKey(const char *key)
{
	return strspn(key, "0123456789abcdef") == 64 && key[64] == '\0';
}

static FILE *NativeLapUpload_OpenKey(const char *path)
{
#ifdef _WIN32
	return NativeFs_OpenRead(path);
#else
	int fd = open(path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return NULL;
	struct stat info;
	if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != geteuid() ||
	    info.st_nlink != 1 || (info.st_mode & 0077))
	{
		close(fd);
		errno = EACCES;
		return NULL;
	}
	FILE *file = fdopen(fd, "rb");
	if (!file)
	{
		close(fd);
		errno = EACCES;
	}
	return file;
#endif
}

static FILE *NativeLapUpload_CreateTemp(char path[80])
{
#ifdef _WIN32
	FILE *file = NULL;
	const unsigned long long stamp = (unsigned long long)SDL_GetTicksNS();
	for (int attempt = 0; !file && attempt < 8; attempt++)
	{
		snprintf(path, 80, "%s.%llx-%d.tmp", AP_LAP_UPLOAD_KEY_FILE, stamp, attempt);
		file = NativeFs_CreateExclusive(path);
	}
	return file;
#else
	strcpy(path, AP_LAP_UPLOAD_KEY_FILE ".XXXXXX");
	// mkstemp creates the file exclusively with mode 0600 before any bytes
	// are written. A different user cannot acquire a reader during creation.
	int fd = mkstemp(path);
	if (fd < 0)
		return NULL;
	FILE *file = fchmod(fd, S_IRUSR | S_IWUSR) == 0 ? fdopen(fd, "wb") : NULL;
	if (!file)
	{
		close(fd);
		NativeFs_Delete(path);
	}
	return file;
#endif
}

static bool NativeLapUpload_WriteKey(const char *key)
{
	char path[80];
	FILE *file = NativeLapUpload_CreateTemp(path);
	if (!file)
		return false;
	const bool saved = fwrite(key, 1, 64, file) == 64 &&
		fputc('\n', file) != EOF && NativeFs_FlushToDisk(file);
	const bool closed = fclose(file) == 0;
	if (!saved || !closed || !NativeFs_Replace(path, AP_LAP_UPLOAD_KEY_FILE))
	{
		NativeFs_Delete(path);
		return false;
	}
	return NativeFs_FlushDirectory(".");
}

static enum NativeLapUploadKeyStatus NativeLapUpload_LoadKey(const char *path, const char *candidate, char out[65])
{
	out[0] = '\0';
	NativeFsLock *lock = NativeFs_TryLockFile("lap-upload-key.lock");
	if (!lock)
		return NATIVE_LAP_KEY_ERROR;

	enum NativeLapUploadKeyStatus result = NATIVE_LAP_KEY_ERROR;
	FILE *file = NativeLapUpload_OpenKey(path);
	if (file)
	{
		char bytes[66];
		const size_t length = fread(bytes, 1, sizeof bytes, file);
		const bool complete = !ferror(file) && length == 65 && bytes[64] == '\n';
		fclose(file);
		if (complete)
		{
			bytes[64] = '\0';
			// The previous writer may have reached the rename and failed to
			// sync its directory entry. Require durability before using it.
			if (NativeLapUpload_ValidKey(bytes) && NativeFs_FlushDirectory("."))
			{
				memcpy(out, bytes, 65);
				result = NATIVE_LAP_KEY_READY;
			}
		}
	}
	else if (errno == ENOENT)
	{
		if (!candidate)
			result = NATIVE_LAP_KEY_MISSING;
		else if (NativeLapUpload_ValidKey(candidate) && NativeLapUpload_WriteKey(candidate))
		{
			memcpy(out, candidate, 65);
			result = NATIVE_LAP_KEY_READY;
		}
	}
	NativeFs_UnlockFile(lock);
	return result;
}

enum NativeLapUploadKeyStatus NativeLapUpload_Key(const char *candidate, char out[65])
{
	return NativeLapUpload_LoadKey(AP_LAP_UPLOAD_KEY_FILE, candidate, out);
}

enum NativeLapUploadKeyStatus NativeLapUpload_LegacyKey(char out[65])
{
	return NativeLapUpload_LoadKey("lap-upload-key.txt", NULL, out);
}
