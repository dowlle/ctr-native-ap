// Compiled in the AP transport library: it sees the native client's headers.
// Nothing here prints a host, a player, a room or the link itself.
#include <platform/archipelago_link.h>
#include <platform/native_fs_utf8.h>
#include <platform/native_link_handoff.h>
#include <platform/native_link_host.h>
#include <platform/native_link_register.h>
#include <platform/native_link_route.h>
#include <platform/native_steam_route.h>
#include <ap_net.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
enum { LINK_STEAM = 1 };
#else
enum { LINK_STEAM = 0 }; // the Steam route is measured on Windows only
#endif
enum { LINK_POLL_MS = 1000, LINK_WINDOWS = 8 };

const char *NativeAssets_GetBaseDir(void);
void AP_LogLine(const char *msg);

static struct
{
	NativeLinkHost host;
	NativeLinkFsOps ops;
	NativeLinkHandoff handoff;
	NativeFsLock *window; // held by every game window after the first
	bool ready, claims, atMenu, notice;
	unsigned long long polled;
#if defined(_WIN32)
	NativeLinkRegOps registry;
	NativeLinkRegStatus owner;
	char exe[NATIVE_LINK_REG_TEXT_MAX];
	bool canRegister;
#endif
} s_link;

bool ArchipelagoLink_First(void) { return NativeLinkHost_IsPrimary(&s_link.host); }

static NativeFsLock *Link_Window(int window)
{
	char path[NATIVE_LINK_HOST_PATH_MAX];
	const int length = snprintf(path, sizeof(path), "%s/%s/window-%d.lock", NativeAssets_GetBaseDir(), NATIVE_LINK_STATE_DIR, window);
	return length < (int)sizeof(path) ? NativeFs_TryLockFile(path) : NULL;
}

bool ArchipelagoLink_Alone(void)
{
	if (!ArchipelagoLink_First()) { return false; }
	for (int window = 0; window < LINK_WINDOWS; window++)
	{
		NativeFsLock *lock = Link_Window(window);
		if (!lock) { return false; }
		NativeFs_UnlockFile(lock);
	}
	return true;
}

void ArchipelagoLink_Release(void) { NativeLinkHost_ReleasePrimary(&s_link.host); }

static void Link_Record(NativeLinkRecord *record, const NativeLaunchRequest *request)
{
	memset(record, 0, sizeof(*record));
	record->request = *request;
	record->token = NativeLinkHost_NewToken();
	record->createdUnixMs = NativeLinkHost_NowUnixMs();
}

static bool Link_Publish(const NativeLaunchRequest *request)
{
	NativeLinkFsOps ops;
	NativeLinkRecord record;
	Link_Record(&record, request);
	NativeLinkHost_Ops(&s_link.host, &ops);
	const NativeLinkPendingStatus status = NativeLinkPending_Publish(&ops, &record, record.createdUnixMs);
	printf("[AP LINK] %s\n", NativeLinkPending_StatusText(status));
	fflush(stdout);
	return status == NATIVE_LINK_PENDING_PUBLISHED || status == NATIVE_LINK_PENDING_REPLACED || status == NATIVE_LINK_PENDING_COALESCED;
}

static bool Link_Live(void)
{
	const int status = ap_net_status();
	return !s_link.atMenu && (status == AP_NET_STATUS_CONNECTED || status == AP_NET_STATUS_CONNECTING || status == AP_NET_STATUS_UNREACHABLE);
}

static void Link_Offer(const NativeLinkRecord *record)
{
	const NativeLinkOfferResult result = NativeLinkHandoff_Offer(&s_link.handoff, record, NativeLinkHost_NowUnixMs(), (long long)SDL_GetTicks(), Link_Live());
	const bool waits = result == NATIVE_LINK_OFFER_WAITING || result == NATIVE_LINK_OFFER_REPLACED;
	if (waits) { s_link.notice = true; }
	AP_LogLine(waits ? "[AP LINK] room link waiting\n" : "[AP LINK] room link not needed: expired, repeated or already open\n");
}

// Returns whether there was a usable link. `asked` also counts a damaged one.
static bool Link_Argument(int argc, char **argv, NativeLaunchRequest *found, bool *asked)
{
	bool have = false;
	for (int i = 1; i < argc; i++)
	{
		const NativeLaunchRequestArgForm form = NativeLaunchRequest_ClassifyArg(argv[i]);
		const char *uri = form == NATIVE_LAUNCH_REQUEST_ARG_BARE ? argv[i] : NULL;
		if (form == NATIVE_LAUNCH_REQUEST_ARG_CONNECT && i + 1 < argc) { uri = argv[++i]; }
		if (!uri) { continue; }
		*asked = true;
		NativeLaunchRequest request;
		const NativeLaunchRequestStatus status = NativeLaunchRequest_Parse(uri, &request);
		printf("[AP LINK] room link %s\n", status == NATIVE_LAUNCH_REQUEST_OK ? "accepted" : NativeLaunchRequest_StatusText(status));
		fflush(stdout);
		if (status == NATIVE_LAUNCH_REQUEST_OK)
		{
			*found = request;
			have = true;
		}
	}
	return have;
}

static void Link_Register(void)
{
#if defined(_WIN32)
	NativeLinkReg_WinOps(&s_link.registry);
	s_link.canRegister = NativeLinkReg_WinExePath(s_link.exe, sizeof(s_link.exe)) != 0;
	if (!s_link.canRegister) { return; }
	// The last CTR AP client that started opens room links. Another program keeps them.
	const NativeLinkRegResult result = NativeLinkReg_Register(&s_link.registry, s_link.exe, 0, &s_link.owner);
	printf("[AP LINK] room links: %s (%s)\n", NativeLinkReg_ResultText(result), NativeLinkReg_StatusText(s_link.owner));
#endif
}

int ArchipelagoLink_Startup(int argc, char **argv)
{
	char directory[NATIVE_LINK_HOST_PATH_MAX];
	NativeLaunchRequest request;
	bool asked = false;
	NativeLinkRouteInput input = {.haveRequest = Link_Argument(argc, argv, &request, &asked), .steamRoutingEnabled = LINK_STEAM};
	unsigned long long steamRoute = 0, steamGame = 0;
	NativeLinkHandoff_Init(&s_link.handoff);
	s_link.ready = true;
	if (snprintf(directory, sizeof(directory), "%s/%s", NativeAssets_GetBaseDir(), NATIVE_LINK_STATE_DIR) < (int)sizeof(directory) &&
	    NativeLinkHost_Init(&s_link.host, directory))
	{
		input.storeUsable = 1;
		input.isPrimary = NativeLinkHost_TryPrimary(&s_link.host);
	}
	input.launchedBySteam = NativeSteamRoute_ParseGameId(getenv("SteamGameId"), &steamGame);
	input.steamRouteKnown = input.storeUsable && NativeSteamRoute_Load(directory, &steamRoute);

	bool keep = input.haveRequest; // the link stays with this process
	switch (NativeLinkRoute_Decide(&input))
	{
	case NATIVE_LINK_ROUTE_HAND_OFF:
		return Link_Publish(&request) ? 0 : 1;
	case NATIVE_LINK_ROUTE_VIA_STEAM:
	{
		char url[NATIVE_STEAM_ROUTE_URL_MAX];
		if (!NativeSteamRoute_FormatUrl(steamRoute, url, sizeof(url)) || !Link_Publish(&request)) { break; }
		// The game that Steam starts takes the link from the store.
		NativeLinkHost_ReleasePrimary(&s_link.host);
		if (SDL_OpenURL(url)) { return 0; }
		keep = false;
		input.isPrimary = NativeLinkHost_TryPrimary(&s_link.host);
		if (!input.isPrimary) { return 0; } // another launch has it by now
		break;
	}
	// Expanded may run twice from one folder, but a link never starts a second
	// game. Only the first one takes links.
	case NATIVE_LINK_ROUTE_ALREADY_RUNNING:
		if (asked) { return 1; }
		break;
	case NATIVE_LINK_ROUTE_RUN_WITH_REQUEST:
	case NATIVE_LINK_ROUTE_RUN: break;
	}
	if (keep)
	{
		NativeLinkRecord record;
		Link_Record(&record, &request);
		Link_Offer(&record);
	}
	if (!input.isPrimary)
	{
		for (int window = 0; window < LINK_WINDOWS && !s_link.window; window++) { s_link.window = Link_Window(window); }
		return -1;
	}
	NativeLinkHost_Ops(&s_link.host, &s_link.ops);
	s_link.claims = true;
	if (LINK_STEAM && input.launchedBySteam && steamGame != steamRoute) { NativeSteamRoute_Save(directory, steamGame); }
	Link_Register();
	return -1;
}

static void Link_Poll(void)
{
	NativeLinkRecord record;
	const unsigned long long now = SDL_GetTicks();
	if (!s_link.claims || (s_link.polled && now - s_link.polled < LINK_POLL_MS)) { return; }
	s_link.polled = now;
	const NativeLinkPendingStatus status = NativeLinkPending_Claim(&s_link.ops, &record, NativeLinkHost_NowUnixMs());
	if (status == NATIVE_LINK_PENDING_CLAIMED) { Link_Offer(&record); }
}

void ArchipelagoLink_Frame(bool atMenu)
{
	if (!s_link.ready) { return; }
	s_link.atMenu = atMenu;
	Link_Poll();
	// Never safe here: this only lets an old link expire.
	const NativeLinkFrameInput input = {.sessionLive = 1, .nowMonoMs = (long long)SDL_GetTicks()};
	if (s_link.handoff.haveOffer) { NativeLinkHandoff_Frame(&s_link.handoff, &input, NULL, NULL); }
}

bool ArchipelagoLink_Waiting(void) { return s_link.handoff.haveOffer != 0; }

bool ArchipelagoLink_Take(char address[AP_CARD_ADDRESS], char player[AP_CARD_PLAYER])
{
	NativeLinkRecord taken;
	// The slot page asks the question, so the hand-over itself does not.
	const NativeLinkFrameInput input = {.safe = 1, .nowMonoMs = (long long)SDL_GetTicks()};
	if (!s_link.handoff.haveOffer) { return false; }
	const NativeLinkFrameAction action = NativeLinkHandoff_Frame(&s_link.handoff, &input, &taken, NULL);
	NativeLinkHandoff_SetActive(&s_link.handoff, NULL); // not connected yet
	s_link.notice = false;
	if (action != NATIVE_LINK_FRAME_ADMIT || strlen(taken.request.slot) >= AP_CARD_PLAYER ||
	    !NativeLinkIdentity_ToConnectionUri(&taken.request, address, AP_CARD_ADDRESS)) { return false; }
	strcpy(player, taken.request.slot);
	return true;
}

bool ArchipelagoLink_SameServer(const char *a, const char *b)
{
	NativeLaunchRequest one, two;
	return NativeLinkIdentity_FromConnection(a, "", &one) && NativeLinkIdentity_FromConnection(b, "", &two) &&
	       one.port == two.port && !SDL_strcasecmp(one.host, two.host);
}

static bool Link_Host(const char *address, NativeLaunchRequest *out)
{
	char ported[AP_CARD_ADDRESS + 4];
	if (NativeLinkIdentity_FromConnection(address, "", out)) { return true; }
	snprintf(ported, sizeof(ported), "%s:1", address); // it was typed without a port
	return *address && NativeLinkIdentity_FromConnection(ported, "", out);
}

bool ArchipelagoLink_SameHost(const char *a, const char *b)
{
	NativeLaunchRequest one, two;
	return Link_Host(a, &one) && Link_Host(b, &two) && !SDL_strcasecmp(one.host, two.host);
}

void ArchipelagoLink_NoteRoom(const char *address, const char *player)
{
	NativeLaunchRequest room;
	if (!s_link.ready) { return; }
	NativeLinkHandoff_SetActive(&s_link.handoff, NativeLinkIdentity_FromConnection(address, player, &room) ? &room : NULL);
}

bool ArchipelagoLink_TakeNotice(void)
{
	const bool due = s_link.notice && s_link.handoff.haveOffer && !s_link.atMenu;
	if (due) { s_link.notice = false; }
	return due;
}

#if defined(_WIN32)
bool ArchipelagoLink_CanRegister(void) { return s_link.canRegister; }
void ArchipelagoLink_ReadOwner(void)
{
	if (s_link.canRegister) { s_link.owner = NativeLinkReg_Status(&s_link.registry, s_link.exe); }
}
const char *ArchipelagoLink_Owner(void)
{
	return s_link.owner == NATIVE_LINK_REG_THIS_CLIENT ? "THIS GAME" : s_link.owner == NATIVE_LINK_REG_OTHER_CLIENT ? "ANOTHER CTR AP" :
	       s_link.owner == NATIVE_LINK_REG_OTHER_PROGRAM ? "ANOTHER PROGRAM" : s_link.owner == NATIVE_LINK_REG_NONE ? "OFF" : "UNKNOWN";
}
bool ArchipelagoLink_ToggleOwner(void)
{
	// The player's own choice may take links from another program.
	const NativeLinkRegResult result = s_link.owner == NATIVE_LINK_REG_THIS_CLIENT ?
	    NativeLinkReg_Unregister(&s_link.registry, s_link.exe, &s_link.owner) :
	    NativeLinkReg_Register(&s_link.registry, s_link.exe, 1, &s_link.owner);
	return result == NATIVE_LINK_REG_OK;
}
#else
bool ArchipelagoLink_CanRegister(void) { return false; }
void ArchipelagoLink_ReadOwner(void) {}
const char *ArchipelagoLink_Owner(void) { return ""; }
bool ArchipelagoLink_ToggleOwner(void) { return false; }
#endif
