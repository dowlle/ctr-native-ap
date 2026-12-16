// cc -DCTR_AP -I. -Iinclude tools/test-settings-persistence.c -o /tmp/test-settings-persistence
#include <assert.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

// Inject failures only in the staged writer. All I/O still uses real files.
static int failFlush, failClose;
static FILE *writer;
static int TestFlush(FILE *fp)
{
	writer = fp;
	return failFlush ? EOF : fflush(fp);
}
static int TestClose(FILE *fp)
{
	int fail = fp == writer && failClose;
	if (fp == writer) writer = NULL;
	int result = fclose(fp);
	return fail ? EOF : result;
}
#define fflush TestFlush
#define fclose TestClose
#include <platform/native_settings_io.h>
#undef fclose
#undef fflush
#include "platform/native_config.c"
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#endif

static int options, bindings;
static void Notice(const char *name)
{
	if (!strcmp(name, "config.ini"))
		options++;
	else
	{
		assert(!strcmp(name, "controls.ini"));
		bindings++;
	}
}

int main(void)
{
#ifdef _WIN32
	char dir[80];
	snprintf(dir, sizeof(dir), "test-settings-%d", _getpid());
	assert(_mkdir(dir) == 0);
#else
	char dir[] = "/tmp/ctr-settings-XXXXXX";
	assert(mkdtemp(dir));
#endif
	assert(chdir(dir) == 0);
	NativeSettings_Notify = Notice;
	NativeSettings_Probe("config.ini");
	NativeSettings_Probe("controls.ini");
	assert(!options && !bindings && access("config.ini", 0) != 0);
	FILE *fp = fopen("config.ini", "w");
	assert(fp);
	fputs("[Video & QoL]\nskip_intro = true\n[Future]\nkeep = yes\n", fp);
	fprintf(fp, "long = %0400d-still-here\n", 1);
	assert(fclose(fp) == 0);
	fp = fopen("controls.ini", "w");
	assert(fp && fclose(fp) == 0);
	assert(chmod("config.ini", 0400) == 0 && chmod("controls.ini", 0400) == 0);
	NativeConfig_Load();
	assert(g_config.skipIntro);
	if (access("config.ini", 2) != 0)
	{
		NativeSettings_Probe("config.ini");
		NativeSettings_Probe("controls.ini");
		assert(options == 1 && bindings == 1);
		g_config.skipIntro = false;
		NativeConfig_Save();
		NativeConfig_Save();
		assert(options == 1 && bindings == 1);
		NativeConfig_Load();
		assert(g_config.skipIntro);
		puts("Read-only warning and preservation passed");
	}
	assert(chmod("config.ini", 0600) == 0 && chmod("controls.ini", 0600) == 0);
	for (int failure = 0; failure < 2; ++failure)
	{
		failFlush = failure == 0;
		failClose = failure == 1;
		g_config.skipIntro = false;
		NativeConfig_Save();
		NativeConfig_Load();
		assert(g_config.skipIntro);

		NativeSettingsWrite save;
		fp = NativeSettings_Begin(&save, "controls.ini");
		assert(fp && fputs("partial", fp) >= 0);
		assert(!NativeSettings_Commit(&save, fp));
		assert(access(save.temp, 0) != 0);
		fp = fopen("controls.ini", "r");
		assert(fp && fgetc(fp) == EOF && !ferror(fp) && fclose(fp) == 0);
	}
	failFlush = failClose = 0;
	puts("Both INIs survive injected flush and close failures");
	g_config.skipIntro = false;
	NativeConfig_Save();
	g_config.skipIntro = true;
	NativeConfig_Load();
	assert(!g_config.skipIntro);
	char text[4096] = {0};
	fp = fopen("config.ini", "r");
	assert(fp && fread(text, 1, sizeof(text)-1, fp) > 0 && fclose(fp) == 0);
	assert(strstr(text, "keep = yes"));
	assert(strstr(text, "1-still-here"));
#ifndef _WIN32
	struct stat st;
	assert(stat("config.ini", &st) == 0 && (st.st_mode & 0777) == 0600);
#endif
	assert(remove("config.ini") == 0 && remove("controls.ini") == 0);
	// A directory can appear between opening the temporary file and
	// publishing it. A failed replacement leaves no temporary file behind.
	NativeSettingsWrite blocked;
	fp = NativeSettings_Begin(&blocked, "controls.ini");
	assert(fp && fputs("new", fp) >= 0);
#ifdef _WIN32
	assert(_mkdir("controls.ini") == 0);
#else
	assert(mkdir("controls.ini", 0700) == 0);
#endif
	assert(!NativeSettings_Commit(&blocked, fp));
	assert(access(blocked.temp, 0) != 0 && rmdir("controls.ini") == 0);
	// First save must not publish a partial file, either.
	failClose = 1;
	NativeConfig_Save();
	assert(access("config.ini", 0) != 0);
	failClose = 0;
	NativeConfig_Save();
	assert(remove("config.ini") == 0);
	int previous = options;
#ifdef _WIN32
	assert(_mkdir("config.ini") == 0);
#else
	assert(mkdir("config.ini", 0700) == 0);
#endif
	NativeConfig_Save();
	assert(options == previous + 1);
	assert(rmdir("config.ini") == 0);
	assert(chdir("..") == 0 && rmdir(dir) == 0);
	puts("Save, reload, unknown keys and renewed failure passed");
	return 0;
}
