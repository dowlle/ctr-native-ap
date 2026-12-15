#ifndef CTR_NATIVE_SETTINGS_IO_H
#define CTR_NATIVE_SETTINGS_IO_H

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <platform/native_win32.h>
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

// The unity client installs the UI callback after validation-only startup.
// Never remove read-only protection on a player's behalf.
static void (*NativeSettings_Notify)(const char *name);
static bool s_nativeSettingsWarned[2];

static inline void NativeSettings_Result(const char *name, bool ok)
{
	const int index = strcmp(name, "config.ini") != 0;
	if (ok)
	{
		s_nativeSettingsWarned[index] = false;
		return;
	}
	fprintf(stderr, "[Settings] Could not save %s. Check file and folder permissions.\n", name);
	if (NativeSettings_Notify && !s_nativeSettingsWarned[index])
	{
		s_nativeSettingsWarned[index] = true;
		NativeSettings_Notify(name);
	}
}

static inline void NativeSettings_Probe(const char *name)
{
	// No creation or truncation. Missing files are expected on first launch.
	FILE *fp = fopen(name, "r+b");
	if (fp)
		fclose(fp);
	else if (errno != ENOENT)
		NativeSettings_Result(name, false);
}

// Both INIs have fixed, short names in the working directory. Write a new
// sibling exclusively and only replace the original after a successful close.
typedef struct NativeSettingsWrite
{
	const char *name;
	char temp[64];
	bool existing;
} NativeSettingsWrite;

static inline FILE *NativeSettings_Begin(NativeSettingsWrite *save, const char *name)
{
	save->name = name;
	// A writable directory alone would allow rename over a protected file.
	// Don't replace a link with a regular file, either.
#ifdef _WIN32
	DWORD attrs = GetFileAttributesA(name);
	save->existing = attrs != INVALID_FILE_ATTRIBUTES;
	if (save->existing ? (attrs & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
	                   : GetLastError() != ERROR_FILE_NOT_FOUND)
		return NULL;
#else
	struct stat st;
	save->existing = lstat(name, &st) == 0;
	if (save->existing ? (!S_ISREG(st.st_mode) || st.st_nlink != 1 || !(st.st_mode & 0222)) : errno != ENOENT)
		return NULL;
#endif
	if (save->existing)
	{
		FILE *probe = fopen(name, "r+b");
		if (!probe || fclose(probe) != 0)
			return NULL;
	}
#ifdef _WIN32
	for (int attempt = 0; attempt < 16; ++attempt)
	{
		snprintf(save->temp, sizeof save->temp, "%s.%lu.%d.tmp", name, GetCurrentProcessId(), attempt);
		int fd = _open(save->temp, _O_WRONLY | _O_CREAT | _O_EXCL | _O_TEXT, _S_IREAD | _S_IWRITE);
		if (fd < 0)
		{
			if (errno == EEXIST) continue;
			return NULL;
		}
		FILE *fp = _fdopen(fd, "w");
		if (fp) return fp;
		_close(fd);
		remove(save->temp);
		return NULL;
	}
	return NULL;
#else
	snprintf(save->temp, sizeof save->temp, "%s.XXXXXX", name);
	int fd = mkstemp(save->temp);
	if (fd < 0) return NULL;
	if (!save->existing || fchmod(fd, st.st_mode & 0777) == 0)
	{
		FILE *fp = fdopen(fd, "w");
		if (fp) return fp;
	}
	close(fd);
	remove(save->temp);
	return NULL;
#endif
}

static inline bool NativeSettings_Commit(NativeSettingsWrite *save, FILE *fp)
{
	bool ok = !ferror(fp) && fflush(fp) == 0;
#ifdef _WIN32
	if (ok) ok = _commit(_fileno(fp)) == 0;
#else
	if (ok) ok = fsync(fileno(fp)) == 0;
#endif
	if (fclose(fp) != 0)
		ok = false;
	if (ok)
	{
#ifdef _WIN32
		// ReplaceFile retains the original file's access controls.
		ok = save->existing ? ReplaceFileA(save->name, save->temp, NULL, 0, NULL, NULL) != 0
		                    : MoveFileExA(save->temp, save->name, MOVEFILE_WRITE_THROUGH) != 0;
#else
		ok = rename(save->temp, save->name) == 0;
#endif
	}
	if (!ok) remove(save->temp);
	NativeSettings_Result(save->name, ok);
	return ok;
}

#endif
