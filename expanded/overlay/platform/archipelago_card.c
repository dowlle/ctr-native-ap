#include <common.h>
#include <game/adventure-rules/AdventureSlots.h>
#include <platform/archipelago_card.h>
#include <platform/archipelago_options.h>
#include <platform/config/native_config.h>
#include <platform/native_memcard.h>
#include <platform/native_ini.h>
#include <platform/native_replay_scheduler.h>
#include <errno.h>
#if !defined(_WIN32)
#include <sys/stat.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Never issue an ordinary card action while the AP profiles are visible.
// The suspended local card keeps its own payload, seen flag and pending polls.
static union
{
	struct MemcardData profiles;
	unsigned char bytes[MEMCARD_FILE_DATA_SIZE];
} s_preview;
static struct
{
	char root[AP_CARD_PATH];
	unsigned char *local;
	void *first;
	void *second;
	int localCheats;
} s_card;

struct Region
{
	void *address;
	size_t size;
};

#define AP_REGION(field) { &(field), sizeof(field) }
static bool TransferLocalState(bool restore)
{
	const struct Region regions[] = {
		AP_REGION(sdata->gameSave), AP_REGION(sdata->advProgress), AP_REGION(sdata->advMultiplayer),
		AP_REGION(sdata->advDifficulty), AP_REGION(sdata->chaosSettings), AP_REGION(sdata->advProfileIndex),
		AP_REGION(sdata->customCharacterAdventure), AP_REGION(sdata->customCharacterAdventureSaved),
		AP_REGION(sdata->customCharacters), AP_REGION(sdata->customCharactersBackup),
		AP_REGION(sdata->customRecordIdentities), AP_REGION(sdata->customRecordIdentitiesSaved),
		AP_REGION(sdata->selectedEngineClass), AP_REGION(data.characterIDs), AP_REGION(sdata->characterIDs_backup),
		AP_REGION(sdata->memcard), AP_REGION(sdata->selectProfileState), AP_REGION(sdata->memcardAction),
		AP_REGION(sdata->profilesFile), AP_REGION(sdata->ghostAction), AP_REGION(sdata->cupWinsBeingSaved),
		AP_REGION(sdata->autosave),
		AP_REGION(sdata->mcScreenText), AP_REGION(sdata->boolMemcardDataOutdated),
		AP_REGION(sdata->mcStart), AP_REGION(sdata->boolAdvProfilesChecked), AP_REGION(sdata->unk8008d95c),
		AP_REGION(sdata->unk8008d964), AP_REGION(sdata->unk_memcardRelated_8008d928),
		AP_REGION(sdata->unk_8008d73C_relatedToRowHighlighted), AP_REGION(sdata->boolSaveCupProgress),
		AP_REGION(GAME_TRACKER->prevNameEntered), AP_REGION(GAME_TRACKER->currNameEntered),
		AP_REGION(GAME_TRACKER->currAdvProfile),
		{AdventureSession_State(), (size_t)AdventureSession_StateSize()},
		{AdventureSlots_State(), (size_t)AdventureSlots_StateSize()},
	};
	if (!restore)
	{
		size_t bytes = 0;
		for (size_t i = 0; i < len(regions); ++i)
		{
			bytes += regions[i].size;
		}
		s_card.local = malloc(bytes);
		if (!s_card.local)
		{
			return false;
		}
	}
	unsigned char *cursor = s_card.local;
	for (size_t i = 0; i < len(regions); ++i)
	{
		const struct Region *r = &regions[i];
		if (restore)
		{
			memcpy(r->address, cursor, r->size);
		}
		else
		{
			memcpy(cursor, r->address, r->size);
		}
		cursor += r->size;
	}
	return true;
}
#undef AP_REGION

bool APCard_Active(void)
{
	return s_card.local != NULL;
}

static bool Busy(int action)
{
	return action != 0 && action != MC_ACTION_GetInfo;
}

bool APCard_Open(void)
{
	if (APCard_Active() || !sdata || !GAME_TRACKER || NativeReplayScheduler_IsCapturing() ||
	    sdata->memcard_stage != MC_STAGE_IDLE || sdata->mcStart != 2 || sdata->ptrLoadSaveObj || sdata->autosave.writing ||
	    AdventureSlots_WritePending() || AdventureSession_HasPadHost() ||
	    Busy(sdata->memcard.frame1_memcardAction) || Busy(sdata->memcard.frame2_memcardAction))
	{
		return false;
	}
	const char *root = NativeMemcard_GetRoot();
	char privateRoot[AP_CARD_PATH];
	if (snprintf(privateRoot, sizeof(privateRoot), "%s-ap040", root) >= (int)sizeof(privateRoot) || !TransferLocalState(false))
	{
		return false;
	}
	strcpy(s_card.root, root);
	if (NativeMemcard_SetRoot(privateRoot) != NATIVE_MEMCARD_OK)
	{
		NativeMemcard_SetRoot(s_card.root);
		free(s_card.local);
		s_card.local = NULL;
		return false;
	}
	s_card.first = sdata->ptrToMemcardBuffer1;
	s_card.second = sdata->ptrToMemcardBuffer2;
	s_card.localCheats = GAME_TRACKER->gameMode2 & CHEAT_ALL;
	GAME_TRACKER->gameMode2 &= ~CHEAT_ALL;
	NativeConfig_EnterAP();
	memset(&s_preview, 0, sizeof(s_preview));
	sdata->ptrToMemcardBuffer1 = s_preview.bytes;
	sdata->ptrToMemcardBuffer2 = s_preview.bytes;
	memset(&sdata->memcard, 0, sizeof(sdata->memcard));
	sdata->profilesFile = CARD_PROFILES_UNKNOWN;
	sdata->ghostAction = false;
	memset(sdata->cupWinsBeingSaved, 0, sizeof(sdata->cupWinsBeingSaved));
	memset(&sdata->autosave, 0, sizeof(sdata->autosave));
	memset(&sdata->selectProfileState, 0, sizeof(sdata->selectProfileState));
	memset(sdata->selectedEngineClass, 0, sizeof(sdata->selectedEngineClass));
	memset(sdata->customCharacters, 0, sizeof(sdata->customCharacters));
	memset(sdata->customCharactersBackup, 0, sizeof(sdata->customCharactersBackup));
	memset(data.characterIDs, 0, sizeof(data.characterIDs));
	memset(sdata->characterIDs_backup, 0, sizeof(sdata->characterIDs_backup));
	memset(GAME_TRACKER->prevNameEntered, 0, sizeof(GAME_TRACKER->prevNameEntered));
	memset(&GAME_TRACKER->currAdvProfile, 0, sizeof(GAME_TRACKER->currAdvProfile));
	memset(GAME_TRACKER->currNameEntered, 0, sizeof(GAME_TRACKER->currNameEntered));
	sdata->boolMemcardDataOutdated = 0;
	sdata->boolSaveCupProgress = 0;
	sdata->mcScreenText = MC_SCREEN_NULL;
	sdata->advProfileIndex = -1;
	sdata->unk_8008d73C_relatedToRowHighlighted = 0;
	GAMEPROG_InitFullMemcard(&s_preview.profiles);
	GAMEPROG_NewProfile_OutsideAdv(&sdata->gameSave);
	GAMEPROG_NewProfile_InsideAdv(&sdata->advProgress);
	GAMEPROG_ResetAdvMultiplayer(&sdata->advMultiplayer);
	GAMEPROG_ResetChaosSettings(&sdata->chaosSettings);
	sdata->advDifficulty = DIFFICULTY_NORMAL;
	return true;
}

void APCard_Close(void)
{
	if (!APCard_Active())
	{
		return;
	}
	// No pending local write was allowed on entry. Retire a stray preview
	// transaction before the local buffers can become rollback targets.
	AdventureSlots_ResetCard();
	NativeMemcard_SetRoot(s_card.root);
	sdata->ptrToMemcardBuffer1 = s_card.first;
	sdata->ptrToMemcardBuffer2 = s_card.second;
	TransferLocalState(true);
	GAME_TRACKER->gameMode2 = (GAME_TRACKER->gameMode2 & ~CHEAT_ALL) | s_card.localCheats;
	NativeConfig_LeaveAP();
	free(s_card.local);
	memset(&s_card, 0, sizeof(s_card));
	memset(&s_preview, 0, sizeof(s_preview));
}

static bool ProfilePath(int slot, char *path, bool create)
{
	if (!APCard_Active() || slot < 0 || slot >= MEMCARD_ADV_PROFILE_COUNT)
	{
		return false;
	}
	char device[48];
	snprintf(device, sizeof(device), "bu00:ap-profile-%d", slot + 1);
	return NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, device, create) != 0;
}

// Kept outside the four room bindings and Expanded's local profiles.
bool APCard_StreamMode(void)
{
	char path[AP_CARD_PATH];
	if (!APCard_Active() || !NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, "bu00:ap-streamer", false)) { return true; }
	FILE *file = fopen(path, "rb");
	if (!file) { return errno != ENOENT; }
	bool hidden = fgetc(file) != '0';
	fclose(file);
	return hidden;
}

static bool WriteToggle(FILE *file, const void *context)
{
	return fprintf(file, "%d\n", *(const bool *)context ? 1 : 0) > 0;
}

bool APCard_SetStreamMode(bool hidden)
{
	char path[AP_CARD_PATH];
	return APCard_Active() && NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, "bu00:ap-streamer", true) &&
	       NativeIni_Save(path, WriteToggle, &hidden);
}

// Alpha5 rejects the entire AP1 record if it has trailing fields. Store the
// sound switch separately so switching back preserves all existing choices.
static bool CueMuted(void)
{
	char path[AP_CARD_PATH];
	if (!NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, "bu00:ap-mute-cue", false)) { return false; }
	FILE *file = fopen(path, "rb");
	if (!file) { return false; }
	const bool muted = fgetc(file) == '1';
	fclose(file);
	return muted;
}

bool APCard_SetCueMuted(bool muted)
{
	char path[AP_CARD_PATH];
	return APCard_Active() && NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, "bu00:ap-mute-cue", true) &&
	       NativeIni_Save(path, WriteToggle, &muted);
}

struct APOptions APCard_Options(void)
{
	struct APOptions p = {0};
	char path[AP_CARD_PATH];
	if (!APCard_Active() || !NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, "bu00:ap-options", false)) { return p; }
	p.muteCue = CueMuted();
	FILE *file = fopen(path, "rb");
	if (!file) { return p; }
	char extra;
	bool valid = fscanf(file, "AP1 %1d %1d %1d %1d", &p.feed, &p.banners, &p.hideBank, &p.selector) == 4;
	// Older files end here, after the trap setting or after the DeathLink rows.
	const int added = fscanf(file, " %1d %1d %1d %1d %1d %1d %1d %1d %1d %1d %1d %1d", &p.trapTime, &p.deathLink, &p.sendFall, &p.sendHit, &p.sendLoss,
	                         &p.trackMusic, &p.steadyMap, &p.plainBoxes, &p.boxNumbers, &p.pickupNumbers, &p.partialPads, &p.difficulty);
	valid = valid && (added == EOF || added == 1 || added == 5 || added == 12) && fscanf(file, " %c", &extra) == EOF;
	fclose(file);
	return valid && APOptions_Valid(p) ? p : (struct APOptions){.muteCue = p.muteCue};
}

static bool WriteAPOptions(FILE *file, const void *context)
{
	const struct APOptions *p = context;
	return fprintf(file, "AP1 %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n", p->feed, p->banners, p->hideBank, p->selector, p->trapTime,
	               p->deathLink, p->sendFall, p->sendHit, p->sendLoss, p->trackMusic, p->steadyMap, p->plainBoxes, p->boxNumbers,
	               p->pickupNumbers, p->partialPads, p->difficulty) > 0;
}

bool APCard_SaveOptions(struct APOptions options)
{
	char path[AP_CARD_PATH];
	return APCard_Active() && APOptions_Valid(options) &&
	       NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, "bu00:ap-options", true) &&
	       NativeIni_Save(path, WriteAPOptions, &options);
}

bool APCard_Journal(int slot, char directory[AP_CARD_PATH])
{
	if (!ProfilePath(slot, directory, true))
	{
		return false;
	}
	int n = (int)strlen(directory);
	return snprintf(directory + n, AP_CARD_PATH - n, ".journal") < AP_CARD_PATH - n;
}

static bool SafeText(const char *text, size_t capacity)
{
	if (!memchr(text, 0, capacity))
	{
		return false;
	}
	for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
	{
		if (*p < 32 || *p == 127)
		{
			return false;
		}
	}
	return true;
}

bool APCard_ValidSetup(const struct APProfile *p)
{
	if (!p || !*p->address || !*p->player || !SafeText(p->address, sizeof(p->address)) || !SafeText(p->player, sizeof(p->player)) ||
	    !SafeText(p->password, sizeof(p->password)))
	{
		return false;
	}
	const char *host = p->address;
	if (!strncmp(host, "ws://", 5))
	{
		host += 5;
	}
	else if (!strncmp(host, "wss://", 6))
	{
		host += 6;
	}
	return *host && !strpbrk(host, " /@?#\\");
}

static bool Valid(const struct APProfile *p)
{
	return APCard_ValidSetup(p) && p->room && p->racer >= 0 && p->racer < AP_CARD_RACERS && p->face >= 0 && p->face < GAME_CHARACTER_COUNT &&
	       p->hub >= GEM_STONE_VALLEY && p->hub <= CITADEL_CITY;
}

static bool Write(FILE *file, const void *context)
{
	const struct APProfile *p = context;
	// The face is only there for a custom racer, the last line for a room with a password.
	return fprintf(file, "AP040 %016llx %d %d", p->room, p->racer, p->hub) > 0 &&
	       (p->racer < GAME_CHARACTER_COUNT || fprintf(file, " %d", p->face) > 0) &&
	       fprintf(file, "\n%s\n%s\n", p->address, p->player) > 0 &&
	       (!*p->password || fprintf(file, "%s\n", p->password) > 0);
}

static bool ReadLine(FILE *file, char *value, int size)
{
	if (!fgets(value, size, file))
	{
		return false;
	}
	char *end = strchr(value, '\n');
	if (!end)
	{
		return false;
	}
	*end = 0;
	return true;
}

enum APProfileStatus APCard_Read(int slot, struct APProfile *profile)
{
	char path[AP_CARD_PATH];
	memset(profile, 0, sizeof(*profile));
	if (!ProfilePath(slot, path, false))
	{
		return AP_PROFILE_INVALID;
	}
	FILE *file = fopen(path, "rb");
	if (!file)
	{
		return errno == ENOENT ? AP_PROFILE_EMPTY : AP_PROFILE_INVALID;
	}
	struct APProfile value = {0};
	char header[64], address[AP_CARD_ADDRESS + 1], player[AP_CARD_PLAYER + 1], password[AP_CARD_PASSWORD + 1] = "", extra;
	bool ok = ReadLine(file, header, sizeof(header));
	const int fields = ok ? sscanf(header, "AP040 %16llx %3d %2d %2d%c", &value.room, &value.racer, &value.hub, &value.face, &extra) : 0;
	if (fields == 3) { value.face = value.racer; }
	ok = ok && fields == (value.racer < GAME_CHARACTER_COUNT ? 3 : 4) &&
	          ReadLine(file, address, sizeof(address)) && ReadLine(file, player, sizeof(player));
	const int next = ok ? fgetc(file) : EOF;
	if (next != EOF)
	{
		ungetc(next, file);
		ok = ReadLine(file, password, sizeof(password)) && *password && fgetc(file) == EOF;
	}
	ok = ok && !ferror(file);
	fclose(file);
	if (!ok)
	{
		return AP_PROFILE_INVALID;
	}
	strcpy(value.address, address);
	strcpy(value.player, player);
	strcpy(value.password, password);
	if (!Valid(&value))
	{
		return AP_PROFILE_INVALID;
	}
	*profile = value;
	return AP_PROFILE_SAVED;
}

// A slot may hold a password, so only this player may read the file. On Windows
// the folder's own rights apply.
static bool WriteProfile(const char *path, const struct APProfile *profile)
{
#if defined(_WIN32)
	return NativeIni_Save(path, Write, profile);
#else
	const unsigned before = umask(S_IRWXG | S_IRWXO);
	const bool saved = NativeIni_Save(path, Write, profile);
	umask(before);
	return saved;
#endif
}

bool APCard_Save(int slot, const struct APProfile *profile)
{
	char path[AP_CARD_PATH];
	struct APProfile previous;
	if (!Valid(profile) || !ProfilePath(slot, path, true))
	{
		return false;
	}
	enum APProfileStatus status = APCard_Read(slot, &previous);
	if (status == AP_PROFILE_INVALID || (status == AP_PROFILE_SAVED && previous.room != profile->room))
	{
		return false;
	}
	return WriteProfile(path, profile);
}

// Only called after a separate confirmation and successful admission to the
// requested new room. Neither the old nor the new journal is touched here.
bool APCard_Replace(int slot, unsigned long long previousRoom, const struct APProfile *verified)
{
	struct APProfile previous;
	char path[AP_CARD_PATH];
	if (!previousRoom || !Valid(verified) || previousRoom == verified->room ||
	    APCard_Read(slot, &previous) != AP_PROFILE_SAVED || previous.room != previousRoom ||
	    !ProfilePath(slot, path, false)) { return false; }
	return WriteProfile(path, verified);
}

bool APCard_Clear(int slot)
{
	// Deliberately leave the sibling journal intact for this room's next visit.
	char path[AP_CARD_PATH];
	return !AdventureSession_HasPadHost() && ProfilePath(slot, path, false) && remove(path) == 0;
}

bool APCard_RememberHub(int slot, unsigned long long room, int hub)
{
	struct APProfile p;
	if (!room || hub < GEM_STONE_VALLEY || hub > CITADEL_CITY ||
	    APCard_Read(slot, &p) != AP_PROFILE_SAVED || p.room != room) { return false; }
	if (hub == p.hub) { return true; }
	p.hub = hub;
	return APCard_Save(slot, &p);
}

bool APCard_RememberRacer(int slot, unsigned long long room, int racer, int face)
{
	struct APProfile p;
	if (!room || APCard_Read(slot, &p) != AP_PROFILE_SAVED || p.room != room) { return false; }
	if (racer == p.racer) { return true; }
	p.racer = racer;
	p.face = face;
	return APCard_Save(slot, &p);
}
