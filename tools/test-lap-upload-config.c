// cc -m32 -Wall -Wextra -DCTR_AP -DCTR_NATIVE -DCTR_AP_LAP_UPLOAD -DBUILD=926 -I ap -I . -I include -o /tmp/test-lap-upload-config tools/test-lap-upload-config.c -lm && /tmp/test-lap-upload-config

#include <assert.h>
#include <unistd.h>
#include <common.h>

struct sData sdata_static;

static unsigned long long SDL_GetTicksNS(void)
{
	return 42; // Only used to name temporary files.
}

#include "../platform/native_fs_utf8.c"
#include "../platform/native_config.c"

int main(void)
{
	char directory[] = "/tmp/ctr-lap-config-XXXXXX";
	const char first[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
	const char other[] = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
	struct stat information;

	assert(mkdtemp(directory) && chdir(directory) == 0);
	NativeConfig_Save();
	assert(!NativeConfig_LapUploadKey()[0]);
	assert(NativeConfig_SetLapUploadKey(first));
	assert(strcmp(NativeConfig_LapUploadKey(), first) == 0);
	assert(stat("config.ini", &information) == 0 && (information.st_mode & 0777) == 0600);

	// Model an instance that loaded settings before the first upload.
	g_lapUploadKey[0] = '\0';
	assert(NativeConfig_SetLapUploadKey(other));
	assert(strcmp(NativeConfig_LapUploadKey(), first) == 0);
	g_lapUploadKey[0] = '\0';
	NativeConfig_Save();
	g_lapUploadKey[0] = '\0';
	NativeConfig_Load();
	assert(strcmp(NativeConfig_LapUploadKey(), first) == 0);

	NativeFsLock *lock = NativeFs_TryLockFile("lap-upload-config.lock");
	assert(lock && !NativeConfig_SetLapUploadKey(other));
	NativeFs_UnlockFile(lock);
	assert(strcmp(NativeConfig_LapUploadKey(), first) == 0);

	assert(unlink("config.ini") == 0 && unlink("lap-upload-config.lock") == 0);
	assert(chdir("/") == 0 && rmdir(directory) == 0);
	puts("5 lap upload config cases passed");
	return 0;
}
