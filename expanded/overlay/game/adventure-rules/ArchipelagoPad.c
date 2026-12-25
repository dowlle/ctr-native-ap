// Included by ArchipelagoSession.c. Expanded owns the pad and all instances.
// The bound AP route supplies presentation only, never a new entry gate.
#include <ap_content_modes.h>
#include <ap_box_spot_logic.h>
#include <ap_glow_slots_logic.h>
#include <ap_marker_model_data.h>
#include <ap_pad_colour.h>
#include <ap_spoiler_items_logic.h>
#include <ap_trap_display_logic.h>
#include <ap_cup_box_policy.h>
#include <ap_boss_won_flags.h>
#include <ap_hint_filters_logic.h>
#include <ap_pad_hints_logic.h>
#include <ap_pad_logic_look.h>
#include <ap_pad_stage2_line.h>
#include <ap_sanity_host.h>
#include <ap_unlock_reasons_logic.h>

const char *APHub_PadTitle(int physical)
{
	if (!s_ap.attached) { return NULL; }
	if (!s_ap.ready || !ap_content_plan_active()) { return s_ap.serverDown ? "SOLO SERVER STOPPED" : "AP RECONNECTING"; }
	const ctr_content_pad *pad = ap_content_plan_pad(physical);
	if (!pad || !pad->occupied) { return "EMPTY PAD"; }
	if (HostHiddenNode(physical)) { return HOST_HIDDEN_TITLE; }
	if (pad->cup) { return ArchipelagoSession_CupTitle(physical); }
	// A negative host level can also mean an unsupported mode. A known
	// destination still has a name, independent of the reward spoiler item.
	if (pad->retail_id < 0 || pad->crystal || !pad->mode_count)
	{
		return pad->room_title[0] ? pad->room_title : pad->display_name;
	}
	return NULL; // keep Expanded's translated title for a retail race
}

// Native AP's untextured marker, sized from the loaded gem. Never replace
// an entry in Expanded's model table. Credits in native/THIRD_PARTY_NOTICES.md.
static struct Model *PadMarker(void)
{
	static struct { struct ModelFrame frame; u8 vertices[sizeof s_apMarkerVerts + 4]; } mesh;
	static struct ModelHeader header;
	static struct Model marker = {.name = "ap", .id = PU_RANDOM_CRATE, .numHeaders = 1, .headers = &header};
	if (!header.ptrFrameData)
	{
		mesh.frame.pos = (SVec3){-128, -128, -128};
		mesh.frame.vertexOffset = sizeof(struct ModelFrame);
		memcpy(mesh.vertices, s_apMarkerVerts, sizeof s_apMarkerVerts);
		header = (struct ModelHeader){.name = "ap", .maxDistanceLOD = 0x7fff,
		    .ptrCommandList = (u32)(uintptr_t)s_apMarkerCommands, .ptrFrameData = &mesh.frame,
		    .ptrColors = (u32 *)(uintptr_t)s_apMarkerColors};
	}
	const struct Model *gem = GAME_TRACKER->modelPtr[STATIC_GEM];
	const s16 scale = gem && gem->headers && gem->numHeaders > 0 ? gem->headers[0].scale.x : 0x1000;
	header.scale.x = header.scale.y = header.scale.z = scale;
	return &marker;
}

static int HostPrizeKind(long long item)
{
	switch (AP_ItemCategory(item))
	{
	case AP_CAT_TROPHY: return ADV_REWARD_KIND_TROPHY;
	case AP_CAT_SAPPHIRE: return ADV_REWARD_KIND_RELIC_SAPPHIRE;
	case AP_CAT_GOLD: return ADV_REWARD_KIND_RELIC_GOLD;
	case AP_CAT_PLATINUM: return ADV_REWARD_KIND_RELIC_PLATINUM;
	case AP_CAT_KEY: return ADV_REWARD_KIND_KEY;
	case AP_CAT_TOKEN: return ADV_REWARD_KIND_TOKEN_RED + (int)(item - AP_ITEM_BASE - AP_IDX_TOKEN_RED);
	case AP_CAT_GEM: return ADV_REWARD_KIND_GEM_RED + (int)(item - AP_ITEM_BASE - AP_IDX_GEM_RED);
	default: return ADV_REWARD_KIND_NONE;
	}
}

int AP_SpoilerPadPreviewShown(void)
{
	const ctr_content_reveal *reveal = ap_content_plan_reveal();
	if (reveal->present) { return reveal->pads == AP_REVEAL_ALWAYS || (reveal->pads == AP_REVEAL_AFTER_UNLOCK && s_ap.padPreview); }
	return AP_Spoiler_PadPreviewShown(ctr_cfg.spoiler_items, s_ap.padPreview);
}

// The model of a newly paid check when the room gives this player its item.
static int HostPrize(const ap_xroute_award *award, int64_t check)
{
	// A replay still wins its event. Only a new check in the settled
	// award can show an item, and a paired Trophy has a separate location.
	if (check <= 0 || !s_ap.ready || !AP_SpoilerPadPreviewShown())
	{
		return ADV_REWARD_KIND_NONE;
	}
	for (int i = 0; i < award->count; ++i)
	{
		if (award->codes[i] != check) { continue; }
		long long item;
		unsigned flags;
		int player;
		if (ap_net_scout_known(check, &item, &player, &flags) && player > 0 && player == ap_net_self_slot())
		{
			return HostPrizeKind(item);
		}
	}
	return ADV_REWARD_KIND_NONE;
}

static struct APPadPrize PadPrize(int64_t code)
{
	// The same packed colour words as native AP's classified markers.
	static const u32 colors[] = {
		[AP_ITEM_CLASS_PROGRESSION] = 0x0c088f00, [AP_ITEM_CLASS_USEFUL] = 0x05078e00,
		[AP_ITEM_CLASS_FILLER] = 0x040e8e00, [AP_ITEM_CLASS_TRAP] = 0x0ff80600,
	};
	struct APPadPrize marker = {.model = PadMarker(), .tint = 0x0d0d0c80};
	long long item;
	unsigned flags;
	int player;
	if (!code || !ap_net_scout_known(code, &item, &player, &flags)) { return marker; }
	const bool own = player == ap_net_self_slot();
	if (!own && (!ap_net_scouts_ready() || !ap_net_slot_info_ready())) { return marker; }
	if (own || ap_net_player_is_ctr(player))
	{
		const int kind = HostPrizeKind(item);
		int model = NOFUNC;
		u32 tint = 0;
		switch (AP_ItemCategory(item))
		{
		case AP_CAT_CRYSTAL: model = STATIC_CRYSTAL; tint = 0x0d22fff0; break;
		case AP_CAT_WUMPA: model = PU_WUMPA_FRUIT; break;
		default: break;
		}
		if (kind != ADV_REWARD_KIND_NONE) { model = AdventureSession_PrizeModel(kind); }
		if (model != NOFUNC && GAME_TRACKER->modelPtr[model])
		{
			return (struct APPadPrize){.model = GAME_TRACKER->modelPtr[model], .kind = kind, .ghost = !own, .tint = tint};
		}
	}
	if (ctr_cfg.ap_item_type_colors)
	{
		flags = AP_TrapDisplayFlags(ctr_cfg.trap_display, ctr_cfg.trap_display_salt, code, flags);
		marker.tint = colors[AP_ItemFlagsClass(flags)];
	}
	return marker;
}

// Preserve the retail beam's vertex fade and texture coordinates. The
// subtractive copy removes sky blue behind an additive green column.
struct APPadBeam
{
	struct Model model;
	struct ModelHeader headers[2];
	u32 colors[2][32];
	struct TextureLayout textures[2][48], *refs[2][48];
	struct Model *source;
};

static struct Model *PadBeam(struct Model *source, int look, int part)
{
	static struct APPadBeam copies[3][3];
	const int palette = look == AP_PAD_LOOK_DONE ? 2 : look == AP_PAD_LOOK_OPEN ? 1 : 0;
	struct APPadBeam *copy = &copies[palette][part];
	const u32 rgb = part == 2 ? AP_PadLookBeamFilter(look) :
	                part == 1 ? AP_PadLookWispHue(look) : AP_PadLookBeamHue(look);
	struct Model *fallback = part == 2 ? NULL : source;
	if (!rgb || !source || !source->headers || source->numHeaders < 1 || source->numHeaders > 2) { return fallback; }
	if (copy->source == source && copy->headers[0].ptrCommandList == source->headers[0].ptrCommandList &&
	    copy->headers[0].ptrFrameData == source->headers[0].ptrFrameData) { return &copy->model; }
	copy->source = NULL;
	for (int h = 0; h < source->numHeaders; ++h)
	{
		const struct ModelHeader *m = &source->headers[h];
		const u32 *cmd = (const u32 *)(uintptr_t)m->ptrCommandList;
		if (!cmd || !m->ptrColors || !cmd[0] || cmd[0] > 32) { return fallback; }
		copy->headers[h] = *m;
		for (u32 i = 0; i < cmd[0]; ++i) { copy->colors[h][i] = AP_PadBeamHueWord(m->ptrColors[i], rgb); }
		copy->headers[h].ptrColors = copy->colors[h];
		if (part != 2) { continue; }
		if (!m->ptrTexLayout) { return NULL; }
		unsigned count = 0, k = 1;
		for (; k < 2048 && cmd[k] != 0xffffffffu; ++k)
		{
			if ((cmd[k] >> 16) && (cmd[k] & 0x1ffu) > count) { count = cmd[k] & 0x1ffu; }
		}
		if (k == 2048 || !count || count > 48) { return NULL; }
		for (unsigned i = 0; i < count; ++i)
		{
			copy->refs[h][i] = NULL;
			if (!m->ptrTexLayout[i]) { continue; }
			copy->textures[h][i] = *m->ptrTexLayout[i];
			copy->textures[h][i].tpage = AP_PadTpageBlend(copy->textures[h][i].tpage, 2);
			copy->refs[h][i] = &copy->textures[h][i];
		}
		copy->headers[h].ptrTexLayout = copy->refs[h];
	}
	copy->model = *source;
	copy->model.headers = copy->headers;
	copy->source = source;
	return &copy->model;
}

// The native client's own list of a pad's locations, for its prizes, colour and hints.
static int AP_ContentCodeChecked(int64_t code) { return code > 0 && HostChecked(code); }
static int AP_ContentModeOpen(const ctr_content_pad *pad, int mode) { return ap_content_mode_open(pad, mode, s_ap.counts, HostChecked); }
int AP_LocationInLogic(long long code) { return AP_LocationLogicState(code) == AP_PAD_LOGIC_IN; }
static int AP_ContentPadOpen(const ctr_content_pad *pad)
{
	return pad && ap_content_pad_open(pad, s_ap.counts) && (pad->racer_lock < 0 || HostRacer(pad->racer_lock));
}
int AP_OxideOffersFinalChallenge(void)
{
	struct AdventureGarageView oxide = {.level = -1};
	HostGarage(GEM_STONE_VALLEY, &oxide);
	return oxide.final;
}
#define AP_PAD_DISPLAY_BITS_MAX 256
#include <ap_pad_codes.c>
#include <ap_pad_shared.h>
#include <ap_pad_shared.c>

static int HostSharedLeft(const ctr_content_pad *pad) { return AP_ContentPadSharedChecks(pad, AP_CONTENT_PLAIN_MODES, NULL); }

// Green only while an open check is in logic, as in the native client. Ordinary
// pickups and shared checks count for the colour and have no prize.
static int PadLogicLook(int physical, const int64_t *codes, int count)
{
	for (int i = 0; i < count; ++i) { if (AP_LocationLogicState(codes[i]) != AP_PAD_LOGIC_OUT) { return AP_PAD_LOOK_OPEN; } }
	for (int family = 0; family < 3; ++family)
	{
		int64_t pickups[AP_PAD_DISPLAY_BITS_MAX];
		const int n = ap_content_plan_sanity_pad(physical, family, pickups, len(pickups));
		for (int i = 0; i < n; ++i)
		{
			if (HostChecked(pickups[i])) { continue; }
			if (AP_LocationLogicState(pickups[i]) != AP_PAD_LOGIC_OUT) { return AP_PAD_LOOK_OPEN; }
		}
	}
	const ctr_content_pad *pad = ap_content_plan_pad(physical);
	ap_pad_shared_check shared[AP_PAD_SHARED_CHECKS_MAX];
	unsigned modes = 0;
	for (int i = 0; i < pad->mode_count; ++i)
	{
		if (AP_ContentModeOpen(pad, pad->modes[i])) { modes |= 1u << pad->modes[i]; }
	}
	const int n = AP_ContentPadSharedChecks(pad, modes, shared);
	for (int i = 0; i < n; ++i)
	{
		if (AP_LocationLogicState(shared[i].code) != AP_PAD_LOGIC_OUT) { return AP_PAD_LOOK_OPEN; }
	}
	return AP_PAD_LOOK_STAGE2_WAITING;
}

void APHub_PadDisplay(int physical, bool complete, struct APPadDisplay *out)
{
	*out = (struct APPadDisplay){0};
	const ctr_content_pad *pad = ap_content_plan_pad(physical);
	if (!s_ap.attached || !pad || !pad->occupied || !GAME_TRACKER) { return; }
	int64_t codes[AP_PAD_DISPLAY_BITS_MAX];
	int bits[AP_PAD_DISPLAY_BITS_MAX], selected[3], count = 0;
	if (!complete && APHub_Live()) { count = AP_VisiblePadGlow(physical, bits, codes, AP_PAD_DISPLAY_BITS_MAX); }
	for (int i = 0; i < count; ++i)
	{
		if (AP_ContentGlowGroup(bits[i]) == 0) { out->trophyPending = true; }
		else { out->challengePending = true; }
	}
	const int look = complete ? AP_PAD_LOOK_DONE : APHub_Live() ? PadLogicLook(physical, codes, count) : AP_PAD_LOOK_STAGE2_WAITING;
	out->beam = PadBeam(GAME_TRACKER->modelPtr[STATIC_BEAM], look, 0);
	out->beamAlpha = AP_PadLookBeamAlpha(look);
	if (complete) { return; }
	out->wisp = PadBeam(GAME_TRACKER->modelPtr[STATIC_BOTTOMRING], look, 1);
	out->filter = PadBeam(GAME_TRACKER->modelPtr[STATIC_BEAM], look, 2);
	out->filterAlpha = AP_PAD_BEAM_FILTER_ALPHA;
	if (!count) { return; }
	if (!AP_SpoilerPadPreviewShown())
	{
		out->prizes[out->count++] = PadPrize(0);
		return;
	}
	AP_GlowSlots_Select(bits, count, (int)((u32)GAME_TRACKER->timer / 60),
	                    ctr_cfg.warp_pad_item_display == WARP_PAD_DISPLAY_BY_REWARD_TYPE, AP_ContentGlowGroup, selected);
	for (int i = 0; i < 3; ++i)
	{
		for (int k = 0; selected[i] >= 0 && k < count; ++k)
		{
			if (bits[k] == selected[i]) { out->prizes[out->count++] = PadPrize(codes[k]); break; }
		}
	}
}

void APHub_PadNamed(int physical)
{
	if (APHub_Live() && ctr_cfg.pad_approach_hints && HostCanLoad(physical)) { AP_PadApproachHints(physical); }
}

void APHub_GarageNamed(void)
{
	if (APHub_Live() && ctr_cfg.pad_approach_hints) { AP_BossGarageApproachHints(GAME_TRACKER->levelID - GEM_STONE_VALLEY); }
}

// What the pad's second stage asks for, under its name.
bool APHub_PadStage2(int physical, char *line, int size, int *color)
{
	const ctr_content_pad *pad = APHub_Live() && ap_content_plan_active() ? ap_content_plan_pad(physical) : NULL;
	if (!pad || !pad->occupied) { return false; }
	const int owned = ap_content_stage2_owned(pad, s_ap.counts);
	const int state = ap_pad_stage2_line_state(pad, ap_xroute_pad_state(&s_io, physical), owned, ap_pad_stage2_left(pad, AP_ContentCodeChecked));
	ap_pad_stage2_line_text(pad, state, owned, line, (size_t)size);
	*color = state == AP_S2LINE_DONE ? GRAY : state == AP_S2LINE_MET ? LIME_GREEN : RED;
	return state != AP_S2LINE_NONE;
}

int APHub_PadBoxes(int physical)
{
	return APHub_Live() && ap_content_plan_active() ? ap_content_boxes_line(ap_content_plan_pad(physical), HostChecked) : 0;
}

const char *APHub_PadRacer(int physical, bool *ready)
{
	const ctr_content_pad *pad = s_ap.ready && ap_content_plan_active() ? ap_content_plan_pad(physical) : NULL;
	if (!pad || !pad->occupied || pad->racer_lock < 0) { return NULL; }
	const char *racer = ArchipelagoKart_RacerName(pad->racer_lock);
	*ready = HostRacer(pad->racer_lock);
	static char line[80];
	snprintf(line, sizeof(line), *ready ? "YOU RACE AS %s" : "REQUIRES %s", racer ? racer : "ANOTHER RACER");
	for (char *c = line; *c; ++c) { if (*c >= 'a' && *c <= 'z') { *c -= 'a' - 'A'; } }
	return line;
}
