#ifndef CTR_NATIVE_SETTINGS_IO_H
#define CTR_NATIVE_SETTINGS_IO_H

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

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

static inline bool NativeSettings_Close(FILE *fp, const char *name)
{
	bool ok = !ferror(fp);
	if (fclose(fp) != 0)
		ok = false;
	NativeSettings_Result(name, ok);
	return ok;
}

#endif
