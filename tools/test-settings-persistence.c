// cc -DCTR_AP -I. -Iinclude tools/test-settings-persistence.c -o /tmp/test-settings-persistence
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>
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
	g_config.skipIntro = false;
	NativeConfig_Save();
	g_config.skipIntro = true;
	NativeConfig_Load();
	assert(!g_config.skipIntro);
	char text[4096] = {0};
	fp = fopen("config.ini", "r");
	assert(fp && fread(text, 1, sizeof(text)-1, fp) > 0 && fclose(fp) == 0);
	assert(strstr(text, "keep = yes"));
	assert(remove("config.ini") == 0 && remove("controls.ini") == 0);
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
