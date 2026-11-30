#include "../ap/ap_lap_upload.h"
#include <platform/native_fs_utf8.h>

#include <errno.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif

#define AP_LAP_UPLOAD_KEY_FILE "lap-upload-key.txt"

static bool NativeLapUpload_ValidKey(const char *key)
{
	return strspn(key, "0123456789abcdef") == 64 && key[64] == '\0';
}

static bool NativeLapUpload_WriteKey(const char *key)
{
	char path[80];
	FILE *file = NULL;
	const unsigned long long stamp = (unsigned long long)SDL_GetTicksNS();
	for (int attempt = 0; !file && attempt < 8; attempt++)
	{
		snprintf(path, sizeof path, "%s.%llx-%d.tmp", AP_LAP_UPLOAD_KEY_FILE, stamp, attempt);
		file = NativeFs_CreateExclusive(path);
	}
	if (!file)
		return false;
#ifndef _WIN32
	const bool privateFile = fchmod(fileno(file), S_IRUSR | S_IWUSR) == 0;
#else
	const bool privateFile = true; // Inherits the game directory's access controls.
#endif
	const bool saved = privateFile && fwrite(key, 1, 64, file) == 64 &&
		fputc('\n', file) != EOF && NativeFs_FlushToDisk(file);
	const bool closed = fclose(file) == 0;
	if (!saved || !closed || !NativeFs_Replace(path, AP_LAP_UPLOAD_KEY_FILE))
	{
		NativeFs_Delete(path);
		return false;
	}
	return NativeFs_FlushDirectory(".");
}

enum NativeLapUploadKeyStatus NativeLapUpload_Key(const char *candidate, char out[65])
{
	out[0] = '\0';
	NativeFsLock *lock = NativeFs_TryLockFile("lap-upload-key.lock");
	if (!lock)
		return NATIVE_LAP_KEY_ERROR;

	enum NativeLapUploadKeyStatus result = NATIVE_LAP_KEY_ERROR;
	FILE *file = NativeFs_OpenRead(AP_LAP_UPLOAD_KEY_FILE);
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
