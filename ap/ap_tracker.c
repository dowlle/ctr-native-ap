#include <platform/native_menu.h>
/* Adventure map tracker. A native overlay, drawn after presentation
 * so its text and pins are not reduced through the PS1 framebuffer. */
#include "ap_tracker.h"
#include "ap_tracker_assets.h"
#include "ap_tracker_boss_node_logic.h"
#include "ap_tracker_card_focus.h"
#include "ap_tracker_progress.h"
#include "ap_tracker_tabs.h"
#include "ap_tracker_checks.h"
#ifdef CTR_AP_LAP_UPLOAD
#include "ap_logic_reports.h"
#endif
#include "ap_tracker_requirements.h"
#include "ap_goal_line.h"
#include "ap_text_clip.h"
#include <platform/native_assets.h>
#include <platform/native_disc_image.h>
#include <platform/native_renderer.h>
#include <platform/native_custom_tracks.h>
#include <SDL3/SDL.h>
extern SDL_Window *g_window;

#define TRACKER_W 1280
#define TRACKER_H 800
#define TRACKER_MINT AP_TrackerRGBA(112, 232, 190, 255)
#define TRACKER_WHITE AP_TrackerRGBA(245, 245, 245, 255)
#define TRACKER_GOLD AP_TrackerRGBA(255, 161, 24, 255)
#define TRACKER_GRAY AP_TrackerRGBA(132, 140, 147, 255)
#define TRACKER_GREEN AP_TrackerRGBA(83, 246, 121, 255)
#define TRACKER_RED AP_TrackerRGBA(255, 70, 65, 255)
#define TRACKER_ORANGE AP_TrackerRGBA(255, 126, 50, 255)
#define TRACKER_UNKNOWN AP_TrackerRGBA(158, 185, 211, 255)

typedef struct { int w, h; uint32_t *pixels; } AP_TrackerSprite;
typedef struct {
	int physical, destination, kind, bit, x, y, cx, cy, cw, ch;
	char title[160], pad[192], rival[48];
} AP_TrackerNode;

static struct {
	int open, hub, tab, focus, pinned, count, loaded;
	/* #375 activity list for the focused node: open, cursor, rows. */
	int acts_open, acts_cursor;
	int checks_open, checks_page, checks_detail, shop_open;
	int list_page, route_index;
	ap_padact_list acts;
	float mouse_x, mouse_y;
	unsigned mouse_buttons;
	AP_TrackerHubAsset hubs[AP_TRACKER_HUBS];
	AP_TrackerSprite glyphs[2][96];
	AP_TrackerNode nodes[AP_TRACKER_PADS + 1];
	AP_TrackerCardPosition cards[AP_TRACKER_PADS + 1];
	uint32_t *canvas;
	int map_x, map_y, map_w, map_h;
} ap_tracker;

static void AP_TrackerPaintRect(int x, int y, int w, int h, uint32_t color)
{
	int i, j;
	if (x < 0) { w += x; x = 0; } if (y < 0) { h += y; y = 0; }
	if (x + w > TRACKER_W) w = TRACKER_W - x;
	if (y + h > TRACKER_H) h = TRACKER_H - y;
	for (j = y; j < y + h; j++) for (i = x; i < x + w; i++) ap_tracker.canvas[j * TRACKER_W + i] = color;
}
static void AP_TrackerPaintLine(int x0, int y0, int x1, int y1, uint32_t color, int thick)
{
	int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
	int err = dx + dy, e;
	for (;;) {
		AP_TrackerPaintRect(x0 - thick / 2, y0 - thick / 2, thick, thick, color);
		if (x0 == x1 && y0 == y1) break;
		e = 2 * err; if (e >= dy) { err += dy; x0 += sx; } if (e <= dx) { err += dx; y0 += sy; }
	}
}
static void AP_TrackerPaintCircle(int x, int y, int radius, uint32_t color, int outline)
{
	int i, j, d;
	for (j = -radius; j <= radius; j++) for (i = -radius; i <= radius; i++) {
		d = i * i + j * j;
		if (d <= radius * radius && (!outline || d >= (radius - outline) * (radius - outline)))
			AP_TrackerPaintRect(x + i, y + j, 1, 1, color);
	}
}
static void AP_TrackerPaintBlit(const uint32_t *pixels, int sw, int sh, int x, int y, int w, int h, uint32_t tint)
{
	int i, j; unsigned char mod[4]; memcpy(mod, &tint, 4);
	if (!pixels || sw < 1 || sh < 1 || w < 1 || h < 1) return;
	for (j = 0; j < h; j++) for (i = 0; i < w; i++) {
		unsigned char src[4]; uint32_t pixel = pixels[(j * sh / h) * sw + i * sw / w];
		if (x + i < 0 || x + i >= TRACKER_W || y + j < 0 || y + j >= TRACKER_H) continue;
		memcpy(src, &pixel, 4); if (!src[3]) continue;
		ap_tracker.canvas[(y + j) * TRACKER_W + x + i] = AP_TrackerRGBA(src[0] * mod[0] / 255,
			src[1] * mod[1] / 255, src[2] * mod[2] / 255, src[3]);
	}
}

/* Compare the final drawing commands instead of predicting which AP changes
 * affect the UI. Glyphs and hub sprites stay immutable until tracker shutdown.
 * The bounded list is also the replay buffer. Excess commands draw immediately
 * after the prefix and force the next frame to repaint. */
enum AP_TrackerOpKind { TRACKER_RECT, TRACKER_LINE, TRACKER_CIRCLE, TRACKER_BLIT };
typedef struct {
	enum AP_TrackerOpKind kind;
	int x, y, w, h, a, b;
	uint32_t color;
	const uint32_t *pixels;
} AP_TrackerOp;

#define TRACKER_MAX_OPS 8192
static struct {
	AP_TrackerOp ops[TRACKER_MAX_OPS];
	int previous, count, changed, overflow;
} ap_tracker_draw;
static uint32_t ap_tracker_revision;

static void AP_TrackerPaint(const AP_TrackerOp *op)
{
	switch (op->kind) {
	case TRACKER_RECT: AP_TrackerPaintRect(op->x, op->y, op->w, op->h, op->color); break;
	case TRACKER_LINE: AP_TrackerPaintLine(op->x, op->y, op->w, op->h, op->color, op->a); break;
	case TRACKER_CIRCLE: AP_TrackerPaintCircle(op->x, op->y, op->w, op->color, op->a); break;
	case TRACKER_BLIT: AP_TrackerPaintBlit(op->pixels, op->a, op->b, op->x, op->y, op->w, op->h, op->color); break;
	}
}

static void AP_TrackerRepaint(void)
{
	memset(ap_tracker.canvas, 0, TRACKER_W * TRACKER_H * 4);
	for (int i = 0; i < ap_tracker_draw.count; ++i) AP_TrackerPaint(&ap_tracker_draw.ops[i]);
	++ap_tracker_revision;
}

static void AP_TrackerQueue(AP_TrackerOp op)
{
	if (ap_tracker_draw.count == TRACKER_MAX_OPS) {
		if (!ap_tracker_draw.overflow) AP_TrackerRepaint();
		ap_tracker_draw.overflow = 1;
		AP_TrackerPaint(&op);
		return;
	}
	int i = ap_tracker_draw.count++;
	AP_TrackerOp *prev = &ap_tracker_draw.ops[i];
	if (!ap_tracker_draw.changed && i < ap_tracker_draw.previous &&
	    prev->kind == op.kind && prev->x == op.x && prev->y == op.y &&
	    prev->w == op.w && prev->h == op.h && prev->a == op.a && prev->b == op.b &&
	    prev->color == op.color && prev->pixels == op.pixels) return;
	ap_tracker_draw.changed = 1;
	*prev = op;
}

static void AP_TrackerRect(int x, int y, int w, int h, uint32_t color)
{
	AP_TrackerQueue((AP_TrackerOp){TRACKER_RECT, x, y, w, h, 0, 0, color, NULL});
}
static void AP_TrackerLine(int x0, int y0, int x1, int y1, uint32_t color, int thick)
{
	AP_TrackerQueue((AP_TrackerOp){TRACKER_LINE, x0, y0, x1, y1, thick, 0, color, NULL});
}
static void AP_TrackerCircle(int x, int y, int radius, uint32_t color, int outline)
{
	AP_TrackerQueue((AP_TrackerOp){TRACKER_CIRCLE, x, y, radius, 0, outline, 0, color, NULL});
}
static void AP_TrackerBlit(const uint32_t *pixels, int sw, int sh, int x, int y, int w, int h, uint32_t tint)
{
	AP_TrackerQueue((AP_TrackerOp){TRACKER_BLIT, x, y, w, h, sw, sh, tint, pixels});
}
static void AP_TrackerBorder(int x, int y, int w, int h, uint32_t color, int thick)
{
	AP_TrackerRect(x, y, w, thick, color); AP_TrackerRect(x, y + h - thick, w, thick, color);
	AP_TrackerRect(x, y, thick, h, color); AP_TrackerRect(x + w - thick, y, thick, h, color);
}

static AP_TrackerSprite *AP_TrackerGlyph(unsigned char ch, int index)
{
	if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
	if (ch < 32 || ch > 127) ch = '?';
	return &ap_tracker.glyphs[index][ch - 32];
}

static int AP_TrackerGlyphWidth(AP_TrackerSprite *glyph, int height, char ch)
{
	return ch == ' ' || !glyph->w ? height / 3 : glyph->w * height * 3 / (4 * (glyph->h ? glyph->h : height));
}

static int AP_TrackerTextWidth(const char *text, int len, int height)
{
	int width = 0;
	for (int i = 0; i < len; ++i) {
		AP_TrackerSprite *glyph = AP_TrackerGlyph((unsigned char)text[i], height >= 25);
		width += AP_TrackerGlyphWidth(glyph, height, text[i]) + 1;
	}
	return width ? width - 1 : 0;
}

static void AP_TrackerText(const char *text, int x, int y, int height, uint32_t color, int max_width)
{
	int index = height >= 25, start = x;
	int natural = AP_TrackerTextWidth(text, (int)strlen(text), height);
	if (natural)
		natural++; // Keep the existing fitting rule's trailing spacer.
	if(natural>max_width) height=height*max_width/natural;
	for (; *text; text++) {
		AP_TrackerSprite *g = AP_TrackerGlyph((unsigned char)*text, index);
		int w = AP_TrackerGlyphWidth(g, height, *text);
		if (x + w - start > max_width) break;
		AP_TrackerBlit(g->pixels, g->w, g->h, x + 2, y + 2, w, height, AP_TrackerRGBA(0,0,0,255));
		AP_TrackerBlit(g->pixels, g->w, g->h, x, y, w, height, color);
		x += w + 1;
	}
}
static void AP_TrackerTick(int x, int y, int state)
{
	if (state == 2) {
		AP_TrackerLine(x, y + 7, x + 6, y + 13, TRACKER_GREEN, 4);
		AP_TrackerLine(x + 6, y + 13, x + 18, y, TRACKER_GREEN, 4);
	} else if (state == 1) AP_TrackerCircle(x + 8, y + 6, 6, TRACKER_WHITE, 2);
	else AP_TrackerLine(x, y + 6, x + 14, y + 6, TRACKER_GRAY, 3);
}

static void AP_TrackerLocationMark(int x, int y, int progress, int logic)
{
	if (progress != AP_TRACKER_PROGRESS_PENDING) {
		AP_TrackerTick(x, y, progress);
		return;
	}
	AP_TrackerCircle(x + 8, y + 6, 6,
		logic == 1 ? TRACKER_GREEN : logic == 0 ? TRACKER_RED : TRACKER_UNKNOWN, 3);
}

static void AP_TrackerProgressMark(int x, int y, int progress, long code)
{
	AP_TrackerLocationMark(x, y, progress,
		progress == AP_TRACKER_PROGRESS_PENDING ? AP_LocationLogicState(code) : 2);
}

static const char AP_TRACKER_CHECK_LEGEND[] = "GREEN IN LOGIC   RED OUT   BLUE UNKNOWN   TICK DONE   - ABSENT";
static void AP_TrackerArrow(int x,int y,int angle,int size,uint32_t color)
{
	int s=MATH_Sin(angle),c=MATH_Cos(angle),i;
	int px[3]={0,-size,size},py[3]={-size,size,size},tx[3],ty[3];
	for(i=0;i<3;i++) { tx[i]=x+(px[i]*c+py[i]*s)/4096; ty[i]=y+(py[i]*c-px[i]*s)/4096; }
	for(i=0;i<3;i++) { AP_TrackerLine(tx[i],ty[i],tx[(i+1)%3],ty[(i+1)%3],AP_TrackerRGBA(0,0,0,255),7);
		AP_TrackerLine(tx[i],ty[i],tx[(i+1)%3],ty[(i+1)%3],color,4); }
}
static void AP_TrackerPrize(int x,int y,int kind,int state)
{
	uint32_t color=state?TRACKER_GOLD:TRACKER_GRAY;
	if(kind==0) {
		AP_TrackerBorder(x+3,y,22,14,color,3);
		AP_TrackerLine(x+3,y+12,x+14,y+20,color,3); AP_TrackerLine(x+14,y+20,x+25,y+12,color,3);
		AP_TrackerLine(x+14,y+20,x+14,y+25,color,3); AP_TrackerRect(x+7,y+25,15,3,color);
		AP_TrackerBorder(x-2,y+2,6,10,color,2); AP_TrackerBorder(x+25,y+2,6,10,color,2);
	} else if(kind==1) {
		AP_TrackerCircle(x+14,y+13,14,color,2); AP_TrackerText("CTR",x+3,y+8,10,color,25);
	} else {
		uint32_t tier=state?kind==2?AP_TrackerRGBA(97,202,255,255):kind==3?TRACKER_GOLD:AP_TrackerRGBA(202,211,255,255):TRACKER_GRAY;
		AP_TrackerLine(x+14,y,x+24,y+12,tier,3); AP_TrackerLine(x+24,y+12,x+14,y+27,tier,3);
		AP_TrackerLine(x+14,y+27,x+4,y+12,tier,3); AP_TrackerLine(x+4,y+12,x+14,y,tier,3);
		AP_TrackerText(kind==2?"S":kind==3?"G":"P",x+10,y+7,12,tier,15);
	}
	AP_TrackerTick(x+38,y+11,state);
}
static int AP_TrackerCodeState(long code)
{
	return code >= 0 && ap_net_location_exists(code) ? (ap_net_location_checked(code) ? 2 : 1) : 0;
}
static int AP_TrackerBitState(int bit)
{ return AP_LocationExistsByBit(bit) ? (AP_LocationCheckedByBit(bit) ? 2 : 1) : 0; }

/* Itemsanity / Hit progress panel (#349 sibling). The row model lives in
 * ap_tracker_progress.h so the engine draw and the host harness share it. These
 * asserts keep the UI counts pinned to the canonical engine counts. */
CTR_STATIC_ASSERT(AP_TRACKER_PROGRESS_WEAPONS == AP_ITEMSANITY_WEAPON_COUNT);
CTR_STATIC_ASSERT(AP_TRACKER_PROGRESS_RACERS == CTR_CFG_HIT_CHARACTER_COUNT);

static const int AP_TRACKER_WEAPON_ID[AP_TRACKER_PROGRESS_WEAPONS] = {
	0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11
};

static long AP_TrackerHitCode(int racer)
{
	const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
	/* The parser validates this code for every racer. */
	return hit ? hit->locations[racer] : 35025000L + racer;
}

static const char *const AP_TRACKER_WEAPON_NAME[AP_TRACKER_PROGRESS_WEAPONS] = {
	"TURBO", "BOMB", "MISSILE", "TNT/NITRO", "BEAKER",
	"SHIELD BUBBLE", "MASK", "CLOCK", "WARPBALL", "BOMB X3", "MISSILE X3"
};

/* Engine character order (include/namespace_Vehicle.h enum Characters). */
static const char *const AP_TRACKER_RACER_NAME[AP_TRACKER_PROGRESS_RACERS] = {
	"CRASH", "CORTEX", "TINY", "COCO",
	"N. GIN", "DINGODILE", "POLAR", "PURA",
	"PINSTRIPE", "PAPU PAPU", "RIPPER ROO", "KOMODO JOE",
	"N. TROPY", "PENTA PENGUIN", "FAKE CRASH", "NITROS OXIDE"
};

CTR_STATIC_ASSERT(sizeof(AP_TRACKER_WEAPON_NAME) / sizeof(AP_TRACKER_WEAPON_NAME[0]) ==
	AP_TRACKER_PROGRESS_WEAPONS);
CTR_STATIC_ASSERT(sizeof(AP_TRACKER_RACER_NAME) / sizeof(AP_TRACKER_RACER_NAME[0]) ==
	AP_TRACKER_PROGRESS_RACERS);

/* Gather live state and classify. Reads only existing server-truth queries, so
 * opening the panel emits no network traffic. */
static int AP_TrackerProgressRows(AP_TrackerProgressRow rows[AP_TRACKER_PROGRESS_MAX_ROWS])
{
	unsigned char owned[AP_TRACKER_PROGRESS_WEAPONS] = {0};
	unsigned char weaponExists[AP_TRACKER_PROGRESS_WEAPONS][2] = {{0}};
	unsigned char weaponChecked[AP_TRACKER_PROGRESS_WEAPONS][2] = {{0}};
	unsigned char hitExists[AP_TRACKER_PROGRESS_RACERS] = {0};
	unsigned char hitChecked[AP_TRACKER_PROGRESS_RACERS] = {0};
	int itemsanityOn = ctr_cfg.itemsanity ? 1 : 0;
	int hitOn = AP_HitEncounterEnabled();
	int i, side;

	if (itemsanityOn)
	{
		for (i = 0; i < AP_TRACKER_PROGRESS_WEAPONS; i++)
		{
			owned[i] = AP_ItemsanityWeaponAvailable(AP_TRACKER_WEAPON_ID[i]) ? 1 : 0;
			for (side = 0; side < 2; side++)
			{
				long code = AP_ItemsanityLocationCode(AP_TRACKER_WEAPON_ID[i], side);
				weaponExists[i][side] = ap_net_location_exists(code) ? 1 : 0;
				weaponChecked[i][side] = weaponExists[i][side] &&
					ap_net_location_checked(code) ? 1 : 0;
			}
		}
	}

	if (hitOn)
	{
		for (i = 0; i < AP_TRACKER_PROGRESS_RACERS; i++)
		{
			long code = AP_TrackerHitCode(i);
			hitExists[i] = ap_net_location_exists(code) ? 1 : 0;
			hitChecked[i] = hitExists[i] && ap_net_location_checked(code) ? 1 : 0;
		}
	}

	return AP_TrackerProgressRowsPure(itemsanityOn, hitOn, owned,
		weaponExists, weaponChecked, hitExists, hitChecked, rows);
}

static const char *const AP_TRACKER_BOOST_NAME[AP_CAP_BOOST_COUNT] = {
	"NONE", "BOOST", "ULTIMATE SPEED", "BLUE FIRE"
};
static const char *const AP_TRACKER_RANK_NAME[AP_CAP_STAT_RANK_COUNT] = {
	"VERY LOW", "LOW", "MEDIUM", "HIGH", "VERY HIGH"
};

static int AP_TrackerRacersOn(void)
{
	return AP_TrackerRacersTabPure(ctr_cfg.character_phase_present, ctr_cfg.character_unlocks,
		ctr_cfg.racer_locked_pads, AP_HitEncounterEnabled());
}
static int AP_TrackerWumpaCount(void)
{
	int count;
	ap_content_plan_wumpa_checks(&count);
	return count;
}

/* Shared frame for every tab: panel, border, title between the tab arrows. */
static void AP_TrackerFrame(const char *title)
{
	AP_TrackerRect(16, 24, 1248, 744, AP_TrackerRGBA(0, 5, 10, 172));
	AP_TrackerBorder(16, 24, 1248, 744, TRACKER_MINT, 3);
	AP_TrackerLine(16, 96, 1264, 96, TRACKER_MINT, 2);
	AP_TrackerText(title, 280, 45, 36, TRACKER_GOLD, 750);
	AP_TrackerText("<", 220, 47, 32, AP_TrackerRGBA(255, 52, 30, 255), 50);
	AP_TrackerText(">", 1050, 47, 32, AP_TrackerRGBA(255, 52, 30, 255), 50);
	AP_TrackerLine(16, 708, 1264, 708, TRACKER_MINT, 2);
}
static void AP_TrackerLockIcon(int x, int y)
{
	AP_TrackerBorder(x + 2, y + 8, 11, 10, TRACKER_GRAY, 2); AP_TrackerCircle(x + 7, y + 8, 4, TRACKER_GRAY, 2);
}
/* Physical pad name for the racer list and pad panels, without the "PAD". */
static const char *AP_TrackerPadName(int physical)
{
	if (physical >= 100 && physical < 105) return sdata->lngStrings[data.AdvCups[physical - 100].lngIndex_CupName];
	if (physical >= 0 && physical < 65) return sdata->lngStrings[data.metaDataLEV[physical].name_LNG];
	return "?";
}

/* What a pad leads to this seed (its shuffled destination), for the RACERS
 * list: players know a pad by the race it opens, not by its retail owner.
 * Same naming as the map nodes; falls back to the physical pad name. */
static const char *AP_TrackerPadDestinationName(int physical)
{
	int dest = ctr_cfg_warp_dest(physical);
	if (ap_content_plan_active()) {
		const ctr_content_pad *pad = ap_content_plan_pad(physical);
		if (pad && pad->occupied) return pad->room_title[0] ? pad->room_title : pad->display_name;
		return AP_TrackerPadName(physical);
	}
	if (dest >= 100 && dest < 105) {
		const char *custom = NULL;
#ifdef CTR_CUSTOM_TRACKS
		custom = CustomTrack_CupDisplayName(dest - 100, 1);
#endif
		return custom ? custom : sdata->lngStrings[data.AdvCups[dest - 100].lngIndex_CupName];
	}
	if (dest == AP_CORTEX_DEST) return "CORTEX VORTEX";
	if (dest >= 0 && dest < 65) return sdata->lngStrings[data.metaDataLEV[dest].name_LNG];
	return AP_TrackerPadName(physical);
}

/* RACERS tab: one row per racer, in engine order. UNLOCKED reads the same gate
 * the picker and the pad locks use; the pad list is the per-pad racer lock
 * from slot_data, named by what each pad leads to this seed; HIT is the Hit Character check when that option is on. */
static void AP_TrackerDrawRacers(void)
{
	AP_TrackerRacerRow rows[AP_TRACKER_TAB_RACERS_COUNT];
	AP_TrackerProgressRow hitRows[AP_TRACKER_PROGRESS_MAX_ROWS];
	unsigned char unlocked[AP_TRACKER_TAB_RACERS_COUNT], hit[AP_TRACKER_TAB_RACERS_COUNT] = {0};
	int dense[AP_TRACKER_TAB_DENSE_PADS], cups[AP_TRACKER_TAB_CUP_PADS], i, k, count;
	int hitOn = AP_HitEncounterEnabled(), locksOn = ctr_cfg.racer_locked_pads;
	int boostPc = ctr_cfg.boost_mode == AP_CAP_MODE_PER_CHARACTER && AP_CapabilityBoostTierForCharacter(0) >= 0;
	int padX = 330 + (boostPc ? 200 : 0), hitX = 1170;
	for (i = 0; i < AP_TRACKER_TAB_RACERS_COUNT; i++) unlocked[i] = AP_CharacterUnlocked(i) ? 1 : 0;
	for (i = 0; i < AP_TRACKER_TAB_DENSE_PADS; i++) dense[i] = locksOn ? ctr_cfg_racer_lock(i) : -1;
	for (i = 0; i < AP_TRACKER_TAB_CUP_PADS; i++) cups[i] = locksOn ? ctr_cfg_racer_lock(100 + i) : -1;
	count = AP_TrackerProgressRows(hitRows);
	for (i = 0; i < count; i++)
		if (hitRows[i].kind == AP_TRACKER_PROGRESS_HIT && hitRows[i].index < AP_TRACKER_TAB_RACERS_COUNT)
			hit[hitRows[i].index] = (unsigned char)hitRows[i].plain;
	AP_TrackerRacerRowsPure(dense, cups, unlocked, hit, rows);

	AP_TrackerFrame("RACERS");
	AP_TrackerRect(36, 112, 1208, 584, AP_TrackerRGBA(10, 15, 18, 226));
	AP_TrackerBorder(36, 112, 1208, 584, TRACKER_MINT, 2);
	AP_TrackerText("RACER", 54, 124, 16, TRACKER_WHITE, 200);
	AP_TrackerText("UNLOCKED", 226, 124, 16, TRACKER_WHITE, 100);
	if (boostPc) AP_TrackerText("BOOST", 330, 124, 16, TRACKER_WHITE, 180);
	if (locksOn) AP_TrackerText("REQUIRED AT PADS", padX, 124, 16, TRACKER_WHITE, 400);
	if (hitOn) AP_TrackerText("HIT", hitX - 6, 124, 16, TRACKER_WHITE, 60);
	for (i = 0; i < AP_TRACKER_TAB_RACERS_COUNT; i++) {
		int y = 152 + i * 34; char pads[320]; size_t used = 0;
		AP_TrackerText(AP_TRACKER_RACER_NAME[i], 54, y, 18, rows[i].unlocked ? TRACKER_WHITE : TRACKER_GRAY, 165);
		AP_TrackerText(rows[i].unlocked ? "YES" : "NO", 226, y + 1, 17, rows[i].unlocked ? TRACKER_GREEN : TRACKER_GRAY, 60);
		if (boostPc) {
			int tier = AP_CapabilityBoostTierForCharacter(i);
			AP_TrackerText(tier >= 0 && tier < AP_CAP_BOOST_COUNT ? AP_TRACKER_BOOST_NAME[tier] : "-", 330, y + 1, 16,
				tier > 0 ? TRACKER_GOLD : TRACKER_GRAY, 185);
		}
		pads[0] = 0;
		for (k = 0; k < AP_TRACKER_TAB_DENSE_PADS + AP_TRACKER_TAB_CUP_PADS; k++) {
			int on = k < AP_TRACKER_TAB_DENSE_PADS ? (rows[i].densePads >> k) & 1 : (rows[i].cupPads >> (k - AP_TRACKER_TAB_DENSE_PADS)) & 1;
			int physical = k < AP_TRACKER_TAB_DENSE_PADS ? k : 100 + k - AP_TRACKER_TAB_DENSE_PADS;
			if (!on || used >= sizeof pads - 1) continue;
			used += (size_t)snprintf(pads + used, sizeof pads - used, "%s%s", used ? ", " : "", AP_TrackerPadDestinationName(physical));
		}
		if (locksOn) AP_TrackerText(pads[0] ? pads : "-", padX, y + 2, 15,
			pads[0] ? (rows[i].unlocked ? TRACKER_GOLD : AP_TrackerRGBA(255, 57, 43, 255)) : TRACKER_GRAY, hitX - padX - 24);
		if (hitOn) AP_TrackerProgressMark(hitX, y + 4, rows[i].hit, AP_TrackerHitCode(i));
	}
	{
		if (locksOn) AP_TrackerText("RED PAD NAMES NEED THAT RACER", 54, 98, 12, TRACKER_WHITE, 1160);
		if (hitOn) AP_TrackerText(AP_TRACKER_CHECK_LEGEND, 32, 716, 16, TRACKER_WHITE, 1210);
	}
}

/* ITEMS tab: received progression the client counts, plus the Itemsanity
 * weapon checks when that option is on. */
static void AP_TrackerDrawItems(void)
{
	AP_TrackerProgressRow rows[AP_TRACKER_PROGRESS_MAX_ROWS];
	static const char *const colours[5] = {"RED", "GREEN", "BLUE", "YELLOW", "PURPLE"};
	static const int shades[5][3] = {{255, 70, 60}, {80, 230, 100}, {90, 150, 255}, {255, 220, 60}, {200, 110, 255}};
	static const char *const stats[3] = {"TOP SPEED", "ACCELERATION", "TURNING"};
	int count = AP_TrackerProgressRows(rows), weapons = ctr_cfg.itemsanity ? 1 : 0;
	int px = weapons ? 36 : 346, y = 170, i, current = data.characterIDs[0];
	int boost = AP_CapabilityBoostTierForCharacter(current);
	char line[96];

	AP_TrackerFrame("ITEMS");
	AP_TrackerRect(px, 112, 588, 584, AP_TrackerRGBA(10, 15, 18, 226));
	AP_TrackerBorder(px, 112, 588, 584, TRACKER_MINT, 2);
	AP_TrackerText("RECEIVED", px + 18, 124, 25, TRACKER_GOLD, 260);
	snprintf(line, sizeof line, "%d", AP_GateCount(AP_IDX_KEY));
	AP_TrackerText("KEYS", px + 18, y, 19, TRACKER_WHITE, 220); AP_TrackerText(line, px + 250, y, 19, TRACKER_GOLD, 80); y += 40;
	snprintf(line, sizeof line, "%d", AP_GateCount(AP_IDX_TROPHY));
	AP_TrackerText("TROPHIES", px + 18, y, 19, TRACKER_WHITE, 220); AP_TrackerText(line, px + 250, y, 19, TRACKER_GOLD, 80); y += 40;
	AP_TrackerText("RELICS", px + 18, y, 19, TRACKER_WHITE, 220);
	for (i = 0; i < 3; i++) {
		snprintf(line, sizeof line, "%c %d", "SGP"[i], AP_GateCount(AP_IDX_SAPPHIRE + i));
		AP_TrackerText(line, px + 250 + i * 100, y, 19, i == 0 ? AP_TrackerRGBA(97, 202, 255, 255) : i == 1 ? TRACKER_GOLD : AP_TrackerRGBA(202, 211, 255, 255), 90);
	}
	y += 40;
	for (i = 0; i < 2; i++) {
		int c;
		AP_TrackerText(i ? "GEMS" : "CTR TOKENS", px + 18, y, 19, TRACKER_WHITE, 220);
		for (c = 0; c < 5; c++) {
			snprintf(line, sizeof line, "%c %d", colours[c][0], i ? AP_GateCountGemColour(c) : AP_GateCountTokenColour(c));
			AP_TrackerText(line, px + 250 + c * 64, y, 19, AP_TrackerRGBA(shades[c][0], shades[c][1], shades[c][2], 255), 60);
		}
		y += 40;
	}
	if (boost >= 0) {
		AP_TrackerText(ctr_cfg.boost_mode == AP_CAP_MODE_PER_CHARACTER ? "BOOST (THIS RACER)" : "BOOST", px + 18, y, 19, TRACKER_WHITE, 225);
		AP_TrackerText(boost < AP_CAP_BOOST_COUNT ? AP_TRACKER_BOOST_NAME[boost] : "?", px + 250, y, 19, boost ? TRACKER_GOLD : TRACKER_GRAY, 320);
		y += 40;
	}
	for (i = 0; i < 3; i++) {
		int rank = AP_CapabilityStatRankForCharacter(AP_CAP_CHAIN_TOP_SPEED + i, current);
		if (rank < 0) continue;
		AP_TrackerText(stats[i], px + 18, y, 19, TRACKER_WHITE, 225);
		AP_TrackerText(rank < AP_CAP_STAT_RANK_COUNT ? AP_TRACKER_RANK_NAME[rank] : "?", px + 250, y, 19, rank ? TRACKER_GOLD : TRACKER_GRAY, 320);
		y += 40;
	}
	if (ctr_cfg.stats_mode == AP_CAP_MODE_PER_CHARACTER && AP_CapabilityStatRankForCharacter(AP_CAP_CHAIN_TOP_SPEED, current) >= 0)
		AP_TrackerText("STATS ARE FOR THE RACER YOU ARE DRIVING", px + 18, y, 14, TRACKER_GRAY, 550);

	if (weapons) {
		int itemRow = 0;
		AP_TrackerRect(648, 112, 596, 584, AP_TrackerRGBA(10, 15, 18, 226));
		AP_TrackerBorder(648, 112, 596, 584, TRACKER_MINT, 2);
		AP_TrackerText("ITEMSANITY", 666, 124, 25, TRACKER_GOLD, 220);
		AP_TrackerText("OWN", 950, 130, 16, TRACKER_WHITE, 55);
		AP_TrackerText("PLAIN", 1030, 130, 16, TRACKER_WHITE, 75);
		AP_TrackerText("JUICED", 1126, 130, 16, TRACKER_WHITE, 85);
		for (i = 0; i < count; i++) {
			AP_TrackerProgressRow *row = &rows[i]; int ry;
			if (row->kind != AP_TRACKER_PROGRESS_WEAPON) continue;
			ry = 166 + itemRow++ * 46;
			AP_TrackerText(AP_TRACKER_WEAPON_NAME[row->index], 666, ry, 19, TRACKER_WHITE, 270);
			AP_TrackerText(row->owned ? "YES" : "NO", 950, ry, 17, row->owned ? TRACKER_GREEN : TRACKER_GRAY, 54);
			int weapon = AP_TRACKER_WEAPON_ID[row->index];
			AP_TrackerProgressMark(1046, ry + 5, row->plain, AP_ItemsanityLocationCode(weapon, 0));
			AP_TrackerProgressMark(1147, ry + 5, row->juiced, AP_ItemsanityLocationCode(weapon, 1));
		}
	}
	AP_TrackerText(weapons ? AP_TRACKER_CHECK_LEGEND : "COUNTS ARE RECEIVED ITEMS",
		32, 716, 16, TRACKER_WHITE, 1210);
}

static unsigned char *AP_TrackerReadSubfile(int index, size_t *size)
{
	struct BigHeader *big = sdata->ptrBigfile1; struct BigEntry *e; unsigned char *bytes; FILE *f;
	struct NativeDiscImageFile disc; size_t rounded;
	if (!big || index < 0 || index >= big->numEntry) return NULL;
	e = &((struct BigEntry *)BIG_GETENTRY(big))[index];
	if (e->offset < 0 || e->size < 1 || e->size > 8 * 1024 * 1024) return NULL;
	rounded = ((size_t)e->size + 2047) & ~(size_t)2047;
	bytes = (unsigned char *)malloc(rounded); if (!bytes) return NULL;
	f = NativeAssets_OpenHostBigfile("rb");
	if (f) {
		int ok = fseek(f, (long)e->offset * 2048, SEEK_SET) == 0 && fread(bytes, 1, e->size, f) == (size_t)e->size;
		fclose(f); if (!ok) { free(bytes); return NULL; }
	} else if (!NativeDiscImage_FindFile("BIGFILE.BIG", &disc) ||
	           !NativeDiscImage_ReadDataSectors(&disc, e->offset, (unsigned)(rounded / 2048), bytes)) {
		free(bytes); return NULL;
	}
	*size = (size_t)e->size; return bytes;
}
static int AP_TrackerLoadAssets(void)
{
	int hub, font, ch; uint16_t *vram;
	if (ap_tracker.loaded) return 1;
	vram = (uint16_t *)malloc(AP_TRACKER_VRAM_WORDS * sizeof *vram); if (!vram) return 0;
	for (hub = 0; hub < AP_TRACKER_HUBS; hub++) {
		size_t lev_size = 0, tim_size = 0;
		unsigned char *lev = AP_TrackerReadSubfile(BI_ADVENTUREHUB + hub * 3 + 1, &lev_size);
		unsigned char *tim = AP_TrackerReadSubfile(BI_ADVENTUREHUB + hub * 3, &tim_size);
		int ok = lev && tim && AP_TrackerDecodeVram(vram, tim, tim_size) &&
			AP_TrackerParseHub(&ap_tracker.hubs[hub], lev, lev_size, vram);
		free(lev); free(tim);
		if (!ok) { free(vram); AP_LogLine("[AP TRACKER] Failed to decode retail hub assets\n"); return 0; }
		{
			AP_TrackerHubAsset *h=&ap_tracker.hubs[hub]; int i;
			for(i=0;i<h->width*h->height;i++) {
				unsigned char b[4]; memcpy(b,&h->pixels[i],4);
				/* Retail map CLUT has opaque black outside its white paths. */
				if(b[0]<32 && b[1]<32 && b[2]<32) h->pixels[i]=0;
			}
		}
	}
	/* Font art comes from the game's own active VRAM and glyph mapping. */
	NativeRenderer_ReadVRAM(vram, 0, 0, 1024, 512);
	for (font = 0; font < 2; font++) {
		int type = font ? FONT_BIG : FONT_SMALL;
		struct IconGroup *group = sdata->gGT->iconGroup[data.font_IconGroupID[type]];
		struct Icon **icons;
		if (!group) { free(vram); return 0; } icons = ICONGROUP_GETICONS(group);
		for (ch = 33; ch < 128; ch++) {
			unsigned id = data.font_characterIconID[ch - 33]; AP_TrackerSprite *g = &ap_tracker.glyphs[font][ch - 32];
			int x, y; const unsigned char *t;
			if (id >= (unsigned)group->numIcons) continue;
			t = (const unsigned char *)&icons[id]->texLayout;
			g->w = (int)t[4] - t[0] + 1; g->h = (int)t[9] - t[1] + 1;
			if (g->w <= 0 || g->h <= 0 || g->w > 128 || g->h > 128) continue;
			g->pixels = (uint32_t *)malloc((size_t)g->w * g->h * 4); if (!g->pixels) { free(vram); return 0; }
			for (y = 0; y < g->h; y++) for (x = 0; x < g->w; x++) {
				uint32_t pixel = AP_TrackerTexel(vram, t, x, y); unsigned char b[4]; unsigned value;
				memcpy(b, &pixel, 4); value = b[0] > b[1] ? b[0] : b[1]; if (b[2] > value) value = b[2];
				/* Native font CLUT is dimmed for PSX modulation. Preserve its
				 * outline while restoring a readable face in the overlay. */
				if(value>48) value=255;
				g->pixels[y * g->w + x] = AP_TrackerRGBA(value, value, value, b[3]);
			}
		}
	}
	free(vram);
	ap_tracker.canvas = (uint32_t *)malloc(TRACKER_W * TRACKER_H * 4);
	if (!ap_tracker.canvas) return 0;
	ap_tracker.loaded = 1; return 1;
}

static int AP_TrackerScale8(int v8, int size, int src)
{ /* Round eighths of a map pixel to the canvas, floor-safe for negatives. */
	long n = (long)v8 * size * 2 + (long)src * 8, d = (long)src * 16;
	return (int)(n >= 0 ? n / d : -((-n + d - 1) / d));
}
static void AP_TrackerProject(int kind, int wx, int wz, int *x, int *y)
{
	AP_TrackerHubAsset *h = &ap_tracker.hubs[ap_tracker.hub]; int mx, my;
	AP_TrackerMarkerPoint(h, ap_tracker.hub, kind, wx, wz, &mx, &my);
	*x = ap_tracker.map_x + AP_TrackerScale8(mx, ap_tracker.map_w, h->width);
	*y = ap_tracker.map_y + AP_TrackerScale8(my, ap_tracker.map_h, h->height);
}
static void AP_TrackerBuildNodes(int resetFocus)
{
	AP_TrackerHubAsset *h = &ap_tracker.hubs[ap_tracker.hub]; int i, left = 0, right = 0;
	int order[AP_TRACKER_PADS + 1];
	ap_tracker.map_w = 420; ap_tracker.map_h = h->height * ap_tracker.map_w * 4 / (h->width * 3);
	/* The game's 512x240 UI mapped to this 1280x800 canvas has a 4/3
	 * vertical-to-horizontal pixel ratio. Keep paths and pins in one space. */
	const int mapHeight = 490;
	if (ap_tracker.map_h > mapHeight) {
		ap_tracker.map_h = mapHeight;
		ap_tracker.map_w = h->width * ap_tracker.map_h * 3 / (h->height * 4);
	}
	ap_tracker.map_x = (TRACKER_W - ap_tracker.map_w) / 2;
	ap_tracker.map_y = 115 + (mapHeight - ap_tracker.map_h) / 2;
	ap_tracker.count = h->pad_count;
	for (i = 0; i < h->pad_count; i++) {
		AP_TrackerNode *n = &ap_tracker.nodes[i]; int physical = h->pads[i].physical, dest = ctr_cfg_warp_dest(physical);
		const ctr_content_pad *plan = ap_content_plan_active() ? ap_content_plan_pad(physical) : NULL;
		memset(n, 0, sizeof *n); n->physical = physical; n->destination = dest; n->kind = 0; n->bit = -1;
		AP_TrackerProject(AP_TRACKER_MARK_WORLD, h->pads[i].world_x, h->pads[i].world_z, &n->x, &n->y);
		if (ap_content_plan_active()) {
			/* One generator row 6: the pad's own entry. A plan keys pad state,
			 * requirements and checks by the physical pad. */
			n->destination = physical;
			n->kind = plan && plan->occupied ? (plan->cup ? 2 : plan->crystal ? 1 : 0) : 4;
			snprintf(n->title, sizeof n->title, "%s", !plan || !plan->occupied ? "NO ENTRY"
				: plan->room_title[0] ? plan->room_title : plan->display_name);
		} else if (dest >= 100 && dest < 105) {
			const char *custom = NULL;
#ifdef CTR_CUSTOM_TRACKS
			custom = CustomTrack_CupDisplayName(dest - 100, 1);
#endif
			n->kind = 2; n->bit = dest - 100 + ADV_REWARD_FIRST_GEM;
			snprintf(n->title, sizeof n->title, "%s", custom ? custom : sdata->lngStrings[data.AdvCups[dest - 100].lngIndex_CupName]);
		} else if (dest == AP_CORTEX_DEST) {
			/* Schema 15: Cortex Vortex pad track, a race node with its own codes. */
			snprintf(n->title, sizeof n->title, "%s", "CORTEX VORTEX");
		} else if (dest >= 0 && dest < 65) {
			snprintf(n->title, sizeof n->title, "%s", sdata->lngStrings[data.metaDataLEV[dest].name_LNG]);
			if (dest >= 18 && dest < 25) { n->kind = 1; n->bit = R232.battleTrackArr[dest - 18] + ADV_REWARD_FIRST_PURPLE_TOKEN; }
		} else snprintf(n->title, sizeof n->title, "DESTINATION %d", dest);
		if (physical >= 100 && physical < 105) snprintf(n->pad, sizeof n->pad, "%s PAD", sdata->lngStrings[data.AdvCups[physical - 100].lngIndex_CupName]);
		else if (physical >= 0 && physical < 65) snprintf(n->pad, sizeof n->pad, "%s PAD", sdata->lngStrings[data.metaDataLEV[physical].name_LNG]);
		order[i] = i;
	}
	/* Garage and exits are canonical hub item coordinates, independent of the
 * currently loaded hub. Include a checked garage rather than hiding it. */
	{
		s16 *item = D232.hubItemsXY_ptrArray[ap_tracker.hub];
		for (; item[0] != -1; item += 4) if (item[3] >= 0 && item[3] <= 4) {
			AP_TrackerNode *n = &ap_tracker.nodes[ap_tracker.count];
			static const char *names[] = {"RIPPER ROO", "PAPU PAPU", "KOMODO JOE", "PINSTRIPE"};
			memset(n, 0, sizeof *n); n->physical = -1; n->destination = -1; n->kind = 3;
			n->bit = ap_tracker.hub ? ADV_REWARD_FIRST_BOSS_KEY + ap_tracker.hub - 1 : AP_GOAL_BIT_OXIDE_FIRST;
			snprintf(n->title, sizeof n->title, "%s", ap_tracker.hub ? names[ap_tracker.hub - 1] : "N. OXIDE");
			/* #169: a drawn boss track is shown under the boss name. */
			if (ap_tracker.hub) AP_BossVenueAdvert(ap_tracker.hub - 1, n->pad, (int)sizeof n->pad);
			/* #169 tier 2: a drawn rival is shown under the boss name too. */
			if (ap_tracker.hub) AP_BossRivalAdvert(ap_tracker.hub - 1, n->rival, (int)sizeof n->rival);
			/* J03 (decision 7): N. Oxide's garage shows the racer the final race drew. */
			if (!ap_tracker.hub && AP_BossFinalGarageOpponent() >= 0)
				snprintf(n->rival, sizeof n->rival, "Rival: %s",
				         sdata->lngStrings[data.MetaDataCharacters[AP_BossFinalGarageOpponent()].name_LNG_short]);
			/* The chaos Final Challenge names itself: its rivals do not fit here. */
			if (!ap_tracker.hub) AP_ChaosFinalAdvert(n->pad, (int)sizeof n->pad);
			AP_TrackerProject(AP_TRACKER_MARK_GARAGE, item[0], item[1], &n->x, &n->y);
			order[ap_tracker.count] = ap_tracker.count; ap_tracker.count++; break;
		}
	}
	/* Stable vertical sorting keeps connectors uncrossed on each side. */
	for (i = 1; i < ap_tracker.count; i++) {
		int j = i, value = order[i]; while (j && ap_tracker.nodes[order[j - 1]].y > ap_tracker.nodes[value].y) { order[j] = order[j - 1]; j--; } order[j] = value;
	}
	for (i = 0; i < ap_tracker.count; i++) {
		AP_TrackerNode *n = &ap_tracker.nodes[order[i]]; int side = n->x < TRACKER_W / 2;
		/* Balance clustered pads (Gem Stone Valley has eight nodes). */
		if (side && left >= (ap_tracker.count+1)/2) side = 0;
		if (!side && right >= ap_tracker.count/2) side = 1;
		AP_TrackerCardPosition card = {side ? 0 : 1, side ? left++ : right++};
		ap_tracker.cards[order[i]] = card;
		n->cx = card.column ? 876 : 28; n->cy = 112 + card.row * 142;
		n->cw = 376; n->ch = 126;
	}
	if (resetFocus || ap_tracker.focus >= ap_tracker.count) {
		int first = AP_TrackerCardAt(ap_tracker.cards, ap_tracker.count, 0, 0);
		ap_tracker.focus = first >= 0 ? first : 0;
	}
}

/* All enabled race-family checks are shown, including individual relic tiers.
 * Remaining podium / perfect checks are included in the summary below them. */
static void AP_TrackerRaceStates(int dest, int states[5])
{
	static const int bases[] = {ADV_REWARD_FIRST_TROPHY, ADV_REWARD_FIRST_CTR_TOKEN,
		ADV_REWARD_FIRST_SAPPHIRE_RELIC, ADV_REWARD_FIRST_GOLD_RELIC, ADV_REWARD_FIRST_PLATINUM_RELIC}; int i;
	for (i = 0; i < 5; i++) states[i] = dest >= 0 && dest < 18 ? AP_TrackerBitState(dest + bases[i]) : 0;
	if (dest == AP_CORTEX_DEST) {
		/* Same prize order as bases[]: Trophy, CTR token, Sapphire, Gold, Platinum. */
		static const int slots[5] = {AP_CV_SLOT_TROPHY, AP_CV_SLOT_TOKEN, AP_CV_SLOT_RELIC0,
			AP_CV_SLOT_RELIC0 + 1, AP_CV_SLOT_RELIC0 + 2};
		for (i = 0; i < 5; i++) states[i] = AP_TrackerBitState(AP_CortexTrackBit(slots[i]));
	}
	if (dest == 16 || dest == 17) {
		states[0] = AP_TrackerCodeState(ctr_cfg.trial_track_locations[dest - 16][0]);
		states[1] = AP_TrackerCodeState(ctr_cfg.trial_track_locations[dest - 16][1]);
	}
}
/* One C/T/R cell of a track row. Every row draws through here, so the Cortex
 * Vortex row cannot answer the gold/grey/tick/marker question its own way
 * again (#379); only the state fed in differs per row. */
static int AP_TrackerChecksLogic(int64_t code) { return AP_LocationLogicState(code); }

static uint32_t AP_TrackerCheckColour(int state)
{
	switch (state) {
	case AP_TRACKER_NODE_IN: return TRACKER_GREEN;
	case AP_TRACKER_NODE_PARTIAL: return TRACKER_ORANGE;
	case AP_TRACKER_NODE_OUT: return TRACKER_RED;
	case AP_TRACKER_NODE_UNKNOWN: return TRACKER_UNKNOWN;
	default: return TRACKER_GRAY;
	}
}

static void AP_TrackerDrawLetterCell(int bx, int by, char glyph, int mode, long code, int available)
{
	int state = AP_TrackerCodeState(code);
	AP_TrackerLetterCell cell = AP_TrackerLetterCellPure(mode, state, available);
	char letter[2] = {glyph, 0};
	uint32_t colour = TRACKER_GRAY;
	if (state == 1) {
		int logic = AP_TrackerChecksLogic(code);
		colour = logic == 1 ? TRACKER_GREEN : logic == 0 ? TRACKER_RED : TRACKER_UNKNOWN;
	} else if (cell.gold && !state) colour = TRACKER_WHITE;
	AP_TrackerText(cell.letter?letter:"-",bx,by,20,colour,22);
	if(cell.tick) AP_TrackerTick(bx+17,by+8,2);
	if(cell.locked) { AP_TrackerBorder(bx+19,by+8,11,10,TRACKER_GRAY,2); AP_TrackerCircle(bx+24,by+8,4,TRACKER_GRAY,2); }
}

static int AP_TrackerCupBoxesInLogic(const ctr_content_pad *pad)
{
	ap_content_cup_track_check rows[AP_CONTENT_CUP_TRACK_CHECKS];
	int count = ap_content_cup_track_checks(pad, ap_content_plan_pad, rows);
	int in_logic = 0;
	for (int i = 0; i < count; ++i)
		if (rows[i].box_pad >= 0 && !AP_ContentCodeChecked(rows[i].code) &&
		    AP_TrackerChecksLogic(rows[i].code) == 1)
			++in_logic;
	return in_logic;
}

static void AP_TrackerDrawWumpaMark(int x, int y, long code, int global)
{
	int state = code > 0 ? AP_TrackerCodeState(code) : 0;
	if (!state) return;
	AP_TrackerText(global ? "10W*" : "10W",x+130,y+96,16,TRACKER_GOLD,55);
	AP_TrackerTick(x+179,y+99,state);
}
/* One generator row 6: a plan pad's checks. Every code comes from the pad, never
 * from a retail table keyed by level: the same five prizes and the same bottom
 * row as an ordinary node, for what this pad holds. */
static void AP_TrackerDrawContentNode(const AP_TrackerNode *n, int x, int y)
{
	const ctr_content_pad *pad = ap_content_plan_pad(n->physical);
	const ctr_content_checks *fam = ap_content_plan_checks();
	int i, wumpaGlobal = fam->wumpa == 1; char text[96]; long wumpa;
	if (n->kind == 4) { AP_TrackerText("SPARE PAD, STAYS CLOSED",x+12,y+64,18,TRACKER_GRAY,340); return; }
	if (n->kind == 0) {
		long codes[5] = {(long)pad->trophy_location, (long)pad->ctr_location, (long)pad->relic_locations[0],
			(long)pad->relic_locations[1], (long)pad->relic_locations[2]};
		for (i = 0; i < 5; i++) AP_TrackerPrize(x+12+i*70,y+67,i,AP_TrackerCodeState(codes[i]>0?codes[i]:-1));
	} else {
		/* The cup's card is complete once its rewards, pickups and shared checks are done. */
		int64_t codes[6]; int slots[6], c = ap_content_cup_codes(pad, codes, slots), state = AP_TrackerCodeState((long)pad->trophy_location);
		ap_content_cup_track_check rows[AP_CONTENT_CUP_TRACK_CHECKS];
		for (i = 0; i < c; i++) if (!AP_ContentCodeChecked(codes[i]) && state == 2) state = 1;
		c = ap_content_cup_track_checks(pad, ap_content_plan_pad, rows);
		for (i = 0; i < c; i++) if (!AP_ContentCodeChecked(rows[i].code) && state == 2) state = 1;
		if (pad->cup && state == 2 &&
		    (AP_ContentPadPickupsLeft(pad) || AP_ContentPadSharedChecks(pad, 0, NULL)))
			state = 1;
		for (i = 0; i < pad->crystal_count; i++) if (!AP_ContentCodeChecked(pad->crystal_locations[i]) && state == 2) state = 1;
		AP_TrackerText(n->kind==1?"CRYSTAL CHECK":"CUP CHECK",x+12,y+71,18,TRACKER_GOLD,300);
		AP_TrackerTick(x+315,y+73,(int)state);
	}
	wumpa = n->kind == 0 && pad->wumpa_modes ? (long)(wumpaGlobal ? fam->wumpa_global : pad->wumpa_location) : 0;
	if (pad->cup) wumpa = (long)ap_content_cup_wumpa_code(pad, ap_content_plan_pad, AP_ContentCodeChecked);
	snprintf(text,sizeof text,pad->cup ? "BOX IN %d, ANY ROUTE" : "BOX %d",
	         pad->cup ? AP_TrackerCupBoxesInLogic(pad) : ap_content_box_pending(pad,AP_ContentCodeChecked));
	AP_TrackerText(text,x+12,y+96,16,TRACKER_WHITE,pad->cup ? 250 : 116);
	AP_TrackerDrawWumpaMark(x+(pad->cup ? 140 : 0),y,wumpa,wumpaGlobal);
	if (n->kind == 0) for (i = 0; i < 3; i++) {
		long code = pad->letter_locations[i] > 0 ? (long)pad->letter_locations[i] : -1;
		AP_TrackerDrawLetterCell(x+216+i*49,y+95,ap_content_letter_glyph(pad,i),fam->lettersanity,code,
			pad->letter_items[i] <= 0 || AP_ContentLetterItemReceived(pad->letter_items[i]));
	}
}
static void AP_TrackerDrawNode(int index)
{
	AP_TrackerNode *n = &ap_tracker.nodes[index]; int x = n->cx, y = n->cy, i, states[5]; char text[96];
	int plan = ap_content_plan_active() && n->kind != 3;
	int selected = index == ap_tracker.focus, boxes = plan ? 0 : AP_PadUncollectedBoxCount(n->destination);
	uint32_t body = AP_TrackerRGBA(10, 15, 18, 226);
	AP_TrackerRect(x, y, n->cw, n->ch, body); AP_TrackerBorder(x,y,n->cw,n->ch,TRACKER_MINT,selected ? 3 : 2);
	if (selected) AP_TrackerRect(x+5,y+5,n->cw-10,29,AP_TrackerRGBA(200,65,4,255));
	AP_TrackerText(n->title,x+12,y+9,23,TRACKER_GOLD,n->cw-24);
	{
		/* Racer lock (slot_data racer_locks): who the pad needs, and whether
		 * that racer has been received. */
		int lock = n->physical >= 0 ? ctr_cfg_racer_lock(n->physical) : -1;
		if (lock >= 0 && lock < AP_TRACKER_PROGRESS_RACERS) {
			int met = AP_CharacterUnlocked(lock);
			AP_TrackerText(n->pad,x+12,y+37,14,TRACKER_WHITE,n->cw-24);
			AP_TrackerText(AP_TRACKER_RACER_NAME[lock],x+31,y+53,14,met?TRACKER_WHITE:TRACKER_RED,250);
			if (met) AP_TrackerTick(x+15,y+54,2); else AP_TrackerLockIcon(x+12,y+49);
		} else if (n->kind == 3) {
			AP_TrackerText(n->pad,x+12,y+39,16,TRACKER_WHITE,n->cw-24);
			AP_TrackerText(n->rival,x+12,y+(n->pad[0] ? 57 : 39),16,TRACKER_WHITE,n->cw-24);
		} else AP_TrackerText(n->pad,x+12,y+39,14,TRACKER_WHITE,n->cw-24);
	}
	if (plan) { AP_TrackerDrawContentNode(n,x,y); return; }
	if (n->kind == 0) {
		AP_TrackerRaceStates(n->destination,states);
		for (i=0;i<5;i++) {
			int bx = x+12+i*70;
			AP_TrackerPrize(bx,y+66,i,states[i]);
		}
	} else {
		int state = AP_TrackerBitState(n->bit);
#ifdef CTR_CUSTOM_TRACKS
		if (AP_CustomPadOwnsDestination(&ctr_cfg, n->destination)) state = AP_TrackerCodeState(ctr_cfg.custom_track.trophy_location);
#endif
		if (n->kind == 1 && ctr_cfg_arena_pad_disabled(n->physical))
			AP_TrackerText("ARENA CLOSED",x+12,y+64,18,TRACKER_GRAY,300);
		else {
			AP_TrackerText(n->kind==3?"BOSS CHECK":n->kind==1?"CRYSTAL CHECK":"CUP CHECK",x+12,y+79,18,TRACKER_GOLD,300);
			AP_TrackerTick(x+315,y+80,state);
			if (n->kind == 3) {
				const ctr_content_pad *cup = ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD + ap_tracker.hub - 1);
				if (ap_tracker.hub > 0 && cup && cup->cup) {
					snprintf(text,sizeof text,"BOX IN %d, ANY ROUTE",AP_TrackerCupBoxesInLogic(cup));
					AP_TrackerText(text,x+12,y+102,16,TRACKER_WHITE,n->cw-24);
				}
			}
		}
	}
	if (n->kind != 3) {
		long wumpa = n->destination>=0 && n->destination<18 ? ctr_cfg.wumpa.tracks[n->destination] :
			n->destination == AP_CORTEX_DEST && ctr_cfg.cortex_track.valid ? ctr_cfg.cortex_track.wumpa : -1;
		int mode=ctr_cfg.lettersanity_mode;
		if (ctr_cfg.wumpa.mode == CTR_CFG_WUMPA_GLOBAL && n->kind == 0) wumpa = ctr_cfg.wumpa.global_code;
		snprintf(text,sizeof text,"BOX %d",boxes); AP_TrackerText(text,x+12,y+96,16,TRACKER_WHITE,110);
		AP_TrackerDrawWumpaMark(x,y,wumpa,ctr_cfg.wumpa.mode == CTR_CFG_WUMPA_GLOBAL);
		if (n->kind==0 && n->destination==AP_CORTEX_DEST && ctr_cfg.cortex_track.valid) for(i=0;i<3;i++) {
			/* Cortex Vortex letters: the tracker is drawn from the hub, so the
			 * in-race letter hooks do not recognise this track. Take the codes and
			 * the availability from the out-of-race accessors instead. */
			long code=ctr_cfg.cortex_track.letters[i];
			AP_TrackerDrawLetterCell(x+216+i*49,y+95,"CTR"[i],mode,
				code,AP_CortexLetterAvailableForTracker(i));
		}
		if (n->kind==0 && n->destination>=0 && n->destination<18) for(i=0;i<3;i++) {
			long code=AP_LetterLocation(n->destination,i);
			AP_TrackerDrawLetterCell(x+216+i*49,y+95,"CTR"[i],mode,
				code,AP_LetterAvailable(n->destination,i));
		}
	}
}
/* #375: the focused node's activities, built from the shared gate. */
static void AP_TrackerActivitiesBuild(void)
{
	AP_TrackerNode *n = &ap_tracker.nodes[ap_tracker.focus];
	if (n->kind == 3) AP_GarageActivities(ap_tracker.hub, &ap_tracker.acts);
	else if (n->kind == 4) ap_tracker.acts.count = 0;
	else AP_PadActivities(ap_tracker.hub, n->physical, n->destination, &ap_tracker.acts);
}

/* Square opens a read-only track page even when tracker launches are off.
 * Cup pages are per leg, so a cup-only track remains discoverable. */
static const ctr_content_pad *AP_TrackerChecksPad(const AP_TrackerNode *n)
{
	if (!ap_content_plan_active()) return NULL;
	if (n->kind != 3) return ap_content_plan_pad(n->physical);
	if (ap_tracker.hub > 0 && ap_content_plan_bosses()->cup[ap_tracker.hub - 1])
		return ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD + ap_tracker.hub - 1);
	return NULL;
}
static int AP_TrackerChecksPages(const AP_TrackerNode *n)
{
	const ctr_content_pad *pad = AP_TrackerChecksPad(n);
	return pad && pad->cup ? AP_CONTENT_CUP_LEGS : n->kind == 3 && !ap_tracker.hub ? 2 : 1;
}

static void AP_TrackerChecksLegTitle(const ctr_content_leg *leg, char *title, size_t size)
{
	const ctr_content_pad *track=leg->track_pad>=0 ? ap_content_plan_pad(leg->track_pad) : NULL;
	const char *name=leg->room_title;
	if (!name[0] && track) name=track->room_title[0] ? track->room_title : track->display_name;
	if (!name[0] && leg->cortex) name="CORTEX VORTEX";
	if (!name[0] && leg->retail_id>=0 && leg->retail_id<18)
		name=sdata->lngStrings[data.metaDataLEV[leg->retail_id].name_LNG];
	if (!name[0]) {
		const ctr_content_package *pkg=ap_content_plan_package(leg->package_index);
		name=pkg ? pkg->display_name : leg->track_id;
	}
	snprintf(title,size,"%s",name);
}

/* Only room locations are rows. In particular, a frozen boss code does not
 * imply that the encounter is enabled. Repeated routes share one tick. */
#define AP_TRACKER_REWARDS_MAX (20 + 50)
#define AP_TRACKER_REWARDS_VISIBLE 8
typedef struct { int64_t code; char name[192]; } AP_TrackerReward;
typedef struct { int count; AP_TrackerReward rows[AP_TRACKER_REWARDS_MAX]; } AP_TrackerRewards;
static void AP_TrackerRewardAdd(AP_TrackerRewards *out, int64_t code, const char *name)
{
	if (code <= 0 || !ap_net_location_exists(code)) return;
	for (int i=0;i<out->count;i++) if (out->rows[i].code==code) return;
	if (out->count >= AP_TRACKER_REWARDS_MAX) return;
	AP_TrackerReward *row=&out->rows[out->count++];
	row->code=code; snprintf(row->name,sizeof row->name,"%s",name);
}
static void AP_TrackerBoxRows(const ctr_content_pad *pad, AP_TrackerRewards *out)
{
	for (int i = 0; pad && i < pad->box_count; ++i) {
		char name[32];
		snprintf(name, sizeof name, "ITEM BOX %d", pad->box_spots ? pad->box_number[i] : i + 1);
		AP_TrackerRewardAdd(out, pad->box_locations[i], name);
	}
}

static void AP_TrackerRewardsBuild(const AP_TrackerNode *n, int page, AP_TrackerRewards *out)
{
	static const char *const rungs[]={"HELD 1ST","HELD 3RD","HELD 5TH","FINISH ON PODIUM","FINISH (ANY POSITION)"};
	static const char *const relics[]={"SAPPHIRE TIME TRIAL","GOLD TIME TRIAL","PLATINUM TIME TRIAL"};
	const ctr_content_pad *pad=AP_TrackerChecksPad(n);
	memset(out,0,sizeof *out);
	if (pad && pad->cup) {
		const ctr_content_leg *leg=&pad->legs[page];
		const ctr_content_pad *track=leg->track_pad>=0 ? ap_content_plan_pad(leg->track_pad) : NULL;
		AP_TrackerRewardAdd(out,pad->trophy_location,pad->gem_cup ? "GEM CUP WIN" : "CUP WIN");
		AP_TrackerRewardAdd(out,pad->sweep_location,"CUP: WIN ALL LEGS");
		for (int i=0;i<AP_CONTENT_CUP_LEGS;i++) {
			char name[192], title[160]; const ctr_content_leg *l=&pad->legs[i];
			AP_TrackerChecksLegTitle(l,title,sizeof title);
			snprintf(name,sizeof name,"LEG %d WIN: %s",i+1,title);
			AP_TrackerRewardAdd(out,l->victory,name);
		}
		/* A boss (garage) cup earns no podium rung, even on a track whose
		 * standalone Trophy Race has them: AP_StandalonePodiumTrack and
		 * ap_content_cup_track_checks both exclude it. */
		if (pad->physical < AP_CONTENT_GARAGE_CUP_PAD) for (int i=0;i<5;i++) {
			AP_TrackerRewardAdd(out,leg->rungs[i],rungs[i]);
			if (track) AP_TrackerRewardAdd(out,track->rung_locations[i],rungs[i]);
		}
		AP_TrackerRewardAdd(out,leg->lap,"COMPLETE ONE LAP");
		AP_TrackerBoxRows(track, out);
	} else if (pad) {
		AP_TrackerRewardAdd(out,pad->trophy_location,pad->crystal ? "CRYSTAL CHALLENGE" : "TROPHY RACE");
		AP_TrackerRewardAdd(out,pad->ctr_location,"CTR TOKEN CHALLENGE");
		for (int i=0;i<3;i++) AP_TrackerRewardAdd(out,pad->relic_locations[i],relics[i]);
		for (int i=0;i<5;i++) AP_TrackerRewardAdd(out,pad->rung_locations[i],rungs[i]);
		AP_TrackerRewardAdd(out,pad->perfect_location,"RELIC RACE PERFECT");
		AP_TrackerRewardAdd(out,pad->lap_location,"COMPLETE ONE LAP");
		for (int i = 0; i < pad->crystal_count; ++i) {
			char name[32];
			snprintf(name, sizeof name, "CRYSTAL %d", i + 1);
			AP_TrackerRewardAdd(out, pad->crystal_locations[i], name);
		}
		for (int i = 0; i < 3; ++i) {
			char name[32];
			snprintf(name, sizeof name, "LETTER %c", ap_content_letter_glyph(pad, i));
			AP_TrackerRewardAdd(out, pad->letter_locations[i], name);
		}
		AP_TrackerBoxRows(pad, out);
	} else if (n->kind==3 && ap_content_plan_active()) {
		int boss=ap_tracker.hub ? ap_tracker.hub-1 : 4+page;
		AP_TrackerRewardAdd(out,35011100+boss,boss<4 ? "BOSS RACE" : boss==4 ?
			"N. OXIDE'S CHALLENGE" : "N. OXIDE'S FINAL CHALLENGE");
		AP_TrackerRewardAdd(out,ap_content_plan_bosses()->lap[boss],"COMPLETE ONE LAP");
	}
}
/* Detail 0 is rewards, the last detail is the existing pickup summary. */
static int AP_TrackerChecksDetails(const AP_TrackerNode *n)
{
	AP_TrackerRewards rewards; AP_TrackerRewardsBuild(n,ap_tracker.checks_page,&rewards);
	return (rewards.count+AP_TRACKER_REWARDS_VISIBLE-1)/AP_TRACKER_REWARDS_VISIBLE+1;
}

enum { AP_TRACKER_PICKUP_ROWS = 4, AP_TRACKER_SHARED_ROWS = 2 };

static void AP_TrackerChecksBuild(const AP_TrackerNode *n, int page, AP_TrackerCheckCount rows[AP_TRACKER_PICKUP_ROWS + AP_TRACKER_SHARED_ROWS],
                                  char *title, size_t title_size, char *route, size_t route_size)
{
	const ctr_content_pad *pad = AP_TrackerChecksPad(n);
	const ctr_content_checks *fam = ap_content_plan_checks();
	const ctr_content_sanity *sanity = NULL;
	AP_TrackerCheckSource source = { AP_ContentCodeChecked, AP_TrackerChecksLogic };
	ap_pad_shared_check shared[AP_PAD_SHARED_CHECKS_MAX];
	int shared_count = 0;
	int64_t wumpa = 0;
	memset(rows, 0, (AP_TRACKER_PICKUP_ROWS + AP_TRACKER_SHARED_ROWS) * sizeof *rows);
	if (title) snprintf(title, title_size, "%s", n->title);
	if (route) snprintf(route, route_size, "THIS PAD'S RACE MODES");
	if (pad && pad->cup) {
		const ctr_content_leg *leg = &pad->legs[page];
		const ctr_content_pad *track = ap_content_plan_pad(leg->track_pad);
		sanity = ap_content_plan_sanity(leg->track_id);
		wumpa = leg->wumpa;
		if (!wumpa && track) wumpa = track->wumpa_location;
		shared_count = AP_ContentCupLegSharedChecks(pad, page, shared);
		if (title) AP_TrackerChecksLegTitle(leg,title,title_size);
		if (route) snprintf(route, route_size, "%s: RACE %d OF %d", n->title, page + 1, AP_CONTENT_CUP_LEGS);
	} else if (pad && !pad->crystal) {
		shared_count = AP_ContentPadSharedChecks(pad, AP_CONTENT_PLAIN_MODES, shared);
		sanity = ap_content_plan_sanity(pad->track_id);
		wumpa = pad->wumpa_modes ? (fam->wumpa == 1 ? fam->wumpa_global : pad->wumpa_location) : 0;
	} else if (n->kind == 3 && ap_content_plan_active()) {
		int boss = ap_tracker.hub ? ap_tracker.hub - 1 : 4 + page;
		sanity = ap_content_plan_sanity_boss(boss);
		wumpa = ap_content_plan_bosses()->wumpa[boss];
		if (route) snprintf(route, route_size, "%s%s%s%s%s BOSS RACE%s",
		                    n->pad, n->pad[0] ? " | " : "", n->rival, n->rival[0] ? " | " : "", n->title,
		                    !ap_tracker.hub && page ? " REMATCH" : "");
	} else if (!ap_content_plan_active() && n->kind == 0) {
		wumpa = n->destination >= 0 && n->destination < 18 ? ctr_cfg.wumpa.tracks[n->destination] :
			n->destination == AP_CORTEX_DEST && ctr_cfg.cortex_track.valid ? ctr_cfg.cortex_track.wumpa : 0;
		if (ctr_cfg.wumpa.mode == CTR_CFG_WUMPA_GLOBAL) wumpa = ctr_cfg.wumpa.global_code;
	}
	AP_TrackerCheckAdd(&rows[0], wumpa, source);
	AP_TrackerCheckSanity(&rows[1], sanity, source);
	for (int i = 0; i < shared_count; ++i)
		if (shared[i].family != AP_PAD_SHARED_WUMPA)
			AP_TrackerCheckAdd(&rows[AP_TRACKER_PICKUP_ROWS + (shared[i].family == AP_PAD_SHARED_HIT)],
			                   shared[i].code, source);
}

static AP_TrackerCheckCount AP_TrackerNodeChecks(const AP_TrackerNode *n)
{
	AP_TrackerCheckCount total = {0};
	AP_TrackerCheckSource source = { AP_ContentCodeChecked, AP_TrackerChecksLogic };
	int node = n->kind == 3 ?
	           AP_CONTENT_GARAGE_CUP_PAD + (ap_tracker.hub ? ap_tracker.hub - 1 : 4) : n->physical;
	int count;
	const int64_t *codes = ap_content_plan_tracker_locations(node, &count);
	for (int i = 0; i < count; ++i)
		AP_TrackerCheckAdd(&total, codes[i], source);
	return total;
}

/* A node with no pad record counts as open, so it keeps today's colour. */
static int AP_TrackerNodeOpen(const AP_TrackerNode *n)
{
	if (n->kind == 3) return ap_tracker.hub ? AP_BossGarageOpen(ap_tracker.hub - 1) : AP_OxideGarageOpen();
	const ctr_content_pad *pad = ap_content_plan_pad(n->physical);
	return !pad || AP_ContentPadOpen(pad);
}

static int AP_TrackerPendingInLogic(int64_t code)
{
	return code > 0 && !AP_ContentCodeChecked(code) && AP_TrackerChecksLogic(code) == 1;
}

static void AP_TrackerCupRoute(const ctr_content_pad *track, int64_t only, char *route, size_t size)
{
	if (!track || !track->occupied || track->cup || track->crystal)
		return;
	const ctr_content_sanity *sanity = ap_content_plan_sanity(track->track_id);
	int64_t shared[7 + sizeof sanity->locations / sizeof(int64_t)] = {
		track->lap_location, track->wumpa_location
	};
	for (int i = 0; i < 5; ++i)
		shared[i+2] = track->rung_locations[i];
	int pending = 0;
	for (int i = 0; i < 7; ++i)
		if ((!only || only == shared[i]) && AP_TrackerPendingInLogic(shared[i]))
			shared[pending++] = shared[i];
	if (sanity && !only) {
		for (int family = 0; family < 3; ++family) {
			for (int slot = 0; slot < 80; ++slot) {
				int64_t code = sanity->locations[family][slot];
				if (AP_TrackerPendingInLogic(code)) shared[pending++] = code;
			}
		}
	}
	if (!pending) return;
	int own_open = AP_ContentPadOpen(track);
	for (int physical = 0; physical <= 104; ++physical) {
		const ctr_content_pad *cup = ap_content_plan_pad(physical);
		/* A reachable cup win proves the full race sequence. A location's
		 * exported status can be true through several routes, so an open cup
		 * pad by itself is insufficient to name that cup. */
		if (!cup || !cup->cup || AP_TrackerChecksLogic(cup->trophy_location) != 1) continue;
		for (int leg = 0; leg < AP_CONTENT_CUP_LEGS; ++leg) {
			if (cup->legs[leg].track_pad != track->physical) continue;
			int count;
			const int64_t *codes = ap_content_plan_tracker_locations(physical, &count);
			for (int i = 0; i < pending; ++i) {
				if (ap_content_plan_check_boost(shared[i]) > cup->trophy_boost) continue;
				/* The cup win and a stat-gated pickup can be in logic
				 * for different racers. Membership alone cannot prove it. */
				if (ctr_cfg.stats_mode == AP_CAP_MODE_PER_CHARACTER &&
				    ap_content_plan_check_requires_stats(shared[i])) continue;
				for (int j = 0; j < count; ++j) {
					if (codes[j] != shared[i]) continue;
					const char *name = cup->room_title[0] ? cup->room_title : cup->display_name;
					snprintf(route, size, "%sVIA %.44s%s, LEG %d",
					         only ? "" : "SOME SHARED CHECKS ",
					         name, strlen(name) > 44 ? "..." : "", leg + 1);
					return;
				}
			}
		}
	}
	if (!only && !own_open)
		snprintf(route, size, "SHARED CHECK STATES INCLUDE ANY ROUTE");
}

static void AP_TrackerDrawCheckRow(const AP_TrackerReward *row, const ctr_content_pad *track, int y)
{
	int exists = ap_net_location_exists(row->code);
	int done = exists && AP_ContentCodeChecked(row->code);
	int logic = exists && !done ? AP_TrackerChecksLogic(row->code) : 2;
	uint32_t colour = done ? TRACKER_GRAY : logic == 1 ? TRACKER_GREEN :
	                  logic == 0 ? TRACKER_RED : TRACKER_UNKNOWN;
	AP_TrackerLocationMark(116,y+2,AP_TrackerProgressStatePure(exists, done), logic);
	AP_TrackerText(row->name,150,y,20,done ? TRACKER_GRAY : TRACKER_WHITE,725);
	AP_TrackerText(!exists ? "ABSENT" : done ? "DONE" : logic == 1 ? "IN LOGIC" :
	               logic == 0 ? "OUT" : "UNKNOWN",900,y,18,colour,260);
	char reason[160] = "";
	if (logic == 0) {
		AP_WinLogicEnv env = AP_LocationLogicEnv();
		AP_TrackerLogicReason(&ctr_win_logic, &env, (long)row->code, AP_TRACKER_RACER_NAME,
			track ? track->letter_items : NULL,
			reason, sizeof reason);
	} else if (logic == 1 && track) {
		AP_TrackerCupRoute(track, row->code, reason, sizeof reason);
	}
	if (reason[0]) AP_TrackerText(reason,150,y+21,17,TRACKER_WHITE,1008);
}

static void AP_TrackerActivityReason(const AP_TrackerNode *n, const ctr_content_pad *pad, int reason,
                                     char *out, size_t size);

static void AP_TrackerAppendLock(const AP_TrackerNode *n, const ctr_content_pad *pad,
                                 int reason, const char *prefix, char *out, size_t size)
{
	size_t used = strlen(out);
	int added = snprintf(out + used, size - used, "%s%s", used ? "\r" : "", prefix);
	if (added >= 0 && (size_t)added < size - used)
		AP_TrackerActivityReason(n, pad, reason, out + used + added, size - used - added);
}

/* Show pad progress on the read-only Checks page even with tracker starts off. */
static const char *AP_TrackerChecksGate(const AP_TrackerNode *n, const ctr_content_pad *pad,
                                      char *detail, size_t size)
{
	detail[0] = '\0';
	int hubKeys = AP_PadActivityHubKeys(ap_tracker.hub, n->physical);
	if (n->kind == 3) {
		int locked;
		if (!ap_tracker.hub)
			locked = AP_BossGateTrackerAdvert(4, ap_tracker.checks_page, detail, (int)size);
		else
		{
			locked = !AP_TrackerNodeOpen(n);
			if (locked) AP_TrackerActivityReason(n, pad, AP_PADACT_LOCK_BOSS, detail, size);
		}
		if (AP_GateCount(AP_IDX_KEY) < hubKeys)
		{
			AP_TrackerAppendLock(n, pad, AP_PADACT_LOCK_HUB, "", detail, size);
			locked = 1;
		}
		if (!strcmp("BOSS LOCKED", detail)) detail[0] = '\0';
		return locked ? "BOSS LOCKED" : NULL;
	}
	if (!pad || !pad->occupied) return NULL;
#ifdef CTR_CUSTOM_TRACKS
	if (!AP_ContentPadReady(n->physical))
		AP_TrackerAppendLock(n, pad, AP_PADACT_LOCK_CONTENT, "", detail, size);
#endif
	if (pad->has_rule && AP_ContentPadRuleOwned(pad) < pad->rule_count)
		AP_TrackerAppendLock(n, pad, AP_PADACT_LOCK_PAD, "", detail, size);
	int keys = AP_GateCount(AP_IDX_KEY);
	if (keys < pad->keys || keys < hubKeys)
		AP_TrackerAppendLock(n, pad, AP_PADACT_LOCK_HUB, "", detail, size);
	if (!AP_ContentPadRacerMet(pad))
		AP_TrackerAppendLock(n, pad, AP_PADACT_LOCK_RACER, "", detail, size);

	int entryShort = detail[0] != '\0';
	int itemsShort = pad->has_stage2 && AP_ContentStage2Owned(pad) < pad->stage2_count;
	int firstShort = !ap_content_first_race_won(pad, AP_ContentCodeChecked);
	if (itemsShort)
		AP_TrackerAppendLock(n, pad, AP_PADACT_LOCK_STAGE2, entryShort ? "STAGE 2   " : "", detail, size);
	if (firstShort)
		AP_TrackerAppendLock(n, pad, AP_PADACT_LOCK_TROPHY, "", detail, size);
	if (entryShort) return "PAD LOCKED";
	if (itemsShort) return "STAGE 2 LOCKED";
	return firstShort ? "LATER MODES LOCKED" : NULL;
}

static void AP_TrackerRouteText(int node, int leg, char *out, size_t size);

#ifdef CTR_AP_LAP_UPLOAD
/* Keep the selected check stable through the confirmation. The location code
 * belongs to this room only and must never be reused after a plan reload. */
enum { REPORT_CLOSED, REPORT_PICK, REPORT_REASON, REPORT_CONFIRM, REPORT_QUEUED, REPORT_FAILED };
typedef struct {
	int code, family, number;
} AP_ReportPick;
static struct {
	int stage, index, count, reason;
	unsigned revision;
	AP_ReportPick picks[50 + 3 + 3 * 80];
	char title[160];
} tracker_report;

static void AP_TrackerReportAdd(int64_t code, int family, int number)
{
	if (code <= 0 || code > INT32_MAX || !ap_net_location_exists(code)) return;
	if (tracker_report.count >= (int)(sizeof tracker_report.picks / sizeof tracker_report.picks[0])) return;
	tracker_report.picks[tracker_report.count++] = (AP_ReportPick){(int)code, family, number};
}

static void AP_TrackerReportOpen(const AP_TrackerNode *n)
{
	const ctr_content_pad *track = AP_TrackerChecksPad(n);
	const ctr_content_sanity *sanity = NULL;
	int page = ap_tracker.checks_page;
	memset(&tracker_report, 0, sizeof tracker_report);
	tracker_report.revision = ctr_cfg_parse_revision();
	snprintf(tracker_report.title, sizeof tracker_report.title, "%s", n->title);
	if (track && track->cup) {
		const ctr_content_leg *leg = &track->legs[page];
		AP_TrackerChecksLegTitle(leg, tracker_report.title, sizeof tracker_report.title);
		sanity = ap_content_plan_sanity(leg->track_id);
		track = leg->track_pad >= 0 ? ap_content_plan_pad(leg->track_pad) : NULL;
	} else if (track && !track->crystal) {
		sanity = ap_content_plan_sanity(track->track_id);
	} else if (!track && n->kind == 3 && ap_content_plan_active()) {
		sanity = ap_content_plan_sanity_boss(ap_tracker.hub ? ap_tracker.hub - 1 : 4 + page);
	}
	if (track && !track->crystal) {
		for (int i = 0; i < track->box_count && i < 50; ++i)
			AP_TrackerReportAdd(track->box_locations[i], 0, track->box_spots ? track->box_number[i] : i + 1);
		for (int i = 0; i < 3; ++i)
			AP_TrackerReportAdd(track->letter_locations[i], 1, ap_content_letter_glyph(track, i));
	}
	if (sanity) for (int family = 0; family < 3; ++family)
		for (int i = 0; i < 80; ++i)
			AP_TrackerReportAdd(sanity->locations[family][i], 2 + family, i + 1);
	tracker_report.stage = REPORT_PICK;
	tracker_report.reason = 1;
}

static void AP_TrackerReportInput(int tap)
{
	int stage = tracker_report.stage, count = tracker_report.count;
	if (tracker_report.revision != ctr_cfg_parse_revision()) {
		tracker_report.stage = REPORT_CLOSED;
		return;
	}
	if (tap & (BTN_TRIANGLE | BTN_START)) {
		tracker_report.stage = (stage == REPORT_REASON || stage == REPORT_CONFIRM) ? stage - 1 : REPORT_CLOSED;
		return;
	}
	if (!count || stage >= REPORT_QUEUED) return;
	int confirm = tap & (BTN_CROSS | BTN_CIRCLE);
	if (stage == REPORT_PICK) {
		int step = tap & (BTN_UP | BTN_LEFT | BTN_L1) ? -1 : 1;
		if (tap & (BTN_LEFT | BTN_RIGHT)) {
			int family = tracker_report.picks[tracker_report.index].family;
			for (int i = 0; i < count; ++i) {
				tracker_report.index = (tracker_report.index + step + count) % count;
				if (tracker_report.picks[tracker_report.index].family != family) break;
			}
		} else if (tap & (BTN_UP | BTN_DOWN | BTN_L1 | BTN_R1)) {
			if (count > 10 && (tap & (BTN_L1 | BTN_R1))) step *= 10;
			tracker_report.index = (tracker_report.index + step + count) % count;
		} else if (confirm) tracker_report.stage = REPORT_REASON;
	} else if (stage == REPORT_REASON) {
		if (tap & (BTN_UP | BTN_DOWN))
			tracker_report.reason = 1 + (tracker_report.reason + (tap & BTN_UP ? 1 : 0)) % 3;
		else if (confirm) tracker_report.stage = REPORT_CONFIRM;
	} else if (stage == REPORT_CONFIRM && (tap & BTN_SQUARE)) {
		int code = tracker_report.picks[tracker_report.index].code;
		tracker_report.stage = ap_net_location_exists(code) && AP_LogicManual(code, tracker_report.reason)
			? REPORT_QUEUED : REPORT_FAILED;
	}
}

static void AP_TrackerReportDraw(void)
{
	static const char *const families[] = {"AP ITEM BOX", "LETTER", "WEAPON CRATE", "WUMPA CRATE", "WUMPA FRUIT"};
	static const char *const reasons[] = {"I CAN'T REACH IT", "EASIER THAN SHOWN", "OTHER LOGIC MISMATCH"};
	int stage = tracker_report.stage;
	char line[128];
	const char *hint = "^ BACK";
	AP_TrackerRect(90,140,1100,530,AP_TrackerRGBA(10,15,18,255));
	AP_TrackerBorder(90,140,1100,530,TRACKER_MINT,3);
	AP_TrackerText("REPORT INCORRECT LOGIC",120,164,28,TRACKER_GOLD,1040);
	AP_TrackerText(tracker_report.title,120,211,22,TRACKER_WHITE,1040);
	if (!tracker_report.count) {
		AP_TrackerText("NO PICKUP CHECKS ON THIS PAGE",120,284,22,TRACKER_WHITE,1040);
	} else if (stage == REPORT_PICK) {
		int first = tracker_report.index / 8 * 8;
		snprintf(line, sizeof line, "CHOOSE A PICKUP   %d / %d", tracker_report.index + 1, tracker_report.count);
		AP_TrackerText(line,120,250,18,TRACKER_MINT,1040);
		for (int i = first; i < first + 8 && i < tracker_report.count; ++i) {
			AP_ReportPick p = tracker_report.picks[i];
			int y = 290 + (i - first) * 39, selected = i == tracker_report.index;
			int logic = AP_TrackerChecksLogic(p.code);
			if (selected) AP_TrackerRect(110,y-6,1060,36,AP_TrackerRGBA(37,71,68,255));
			snprintf(line,sizeof line,p.family == 1 ? "%s %c" : "%s %d",families[p.family],p.number);
			AP_TrackerText(line,120,y,21,selected ? TRACKER_GOLD : TRACKER_WHITE,650);
			AP_TrackerText(AP_ContentCodeChecked(p.code) ? "COLLECTED" : logic == 1 ? "IN LOGIC" :
				logic == 0 ? "OUT OF LOGIC" : "UNKNOWN",810,y,19,TRACKER_WHITE,345);
		}
		hint = tracker_report.count > 10
			? "UP/DOWN PICKUP   LEFT/RIGHT TYPE   L1/R1 JUMP 10   * SELECT   ^ BACK"
			: "UP/DOWN PICKUP   LEFT/RIGHT TYPE   * SELECT   ^ BACK";
	} else {
		AP_ReportPick p = tracker_report.picks[tracker_report.index];
		snprintf(line,sizeof line,p.family == 1 ? "%s %c" : "%s %d",families[p.family],p.number);
		AP_TrackerText(line,120,258,23,TRACKER_MINT,1040);
		if (stage == REPORT_REASON) {
			AP_TrackerText("WHAT SEEMS WRONG?",120,320,22,TRACKER_WHITE,1040);
			for (int i = 0; i < 3; ++i) {
				int y = 379 + i * 55, selected = i + 1 == tracker_report.reason;
				if (selected) AP_TrackerRect(110,y-8,1060,42,AP_TrackerRGBA(37,71,68,255));
				AP_TrackerText(reasons[i],120,y,22,selected ? TRACKER_GOLD : TRACKER_WHITE,1040);
			}
			hint = "UP/DOWN REASON   * REVIEW   ^ BACK";
		} else if (stage == REPORT_CONFIRM) {
			AP_TrackerText(reasons[tracker_report.reason-1],120,303,21,TRACKER_GOLD,1040);
			AP_TrackerText("SEND ONE PRIVATE REPORT TO AP-PIE FOR REVIEW?",120,364,21,TRACKER_WHITE,1040);
			AP_TrackerText("INCLUDES THIS PICKUP, REASON, CURRENT RULES, RACER AND UPGRADES.",120,410,18,TRACKER_WHITE,1040);
			AP_TrackerText("A RANDOM INSTALLATION ID LINKS YOUR LOGIC REPORTS ACROSS SESSIONS.",120,447,18,TRACKER_WHITE,1040);
			AP_TrackerText("RESET LOGIC ID IN OPTIONS / AUTHORING. REVIEW LASTS UP TO 30 DAYS.",120,484,18,TRACKER_WHITE,1040);
			AP_TrackerText("NO NAME OR SEED. AUTOMATIC SHARING STAYS AS SET.",120,542,19,TRACKER_MINT,1040);
			hint = "[ SEND ONCE   ^ BACK";
		} else {
			AP_TrackerText(stage == REPORT_QUEUED ? "REPORT QUEUED FOR AP-PIE" : "REPORT UNAVAILABLE. NOTHING QUEUED.",
				120,360,22,stage == REPORT_QUEUED ? TRACKER_MINT : TRACKER_GOLD,1040);
		}
	}
	AP_TrackerText(NativeMenu_Labels(hint),120,619,18,TRACKER_WHITE,1040);
}
#endif

static void AP_TrackerDrawChecks(void)
{
#ifdef CTR_AP_LAP_UPLOAD
	if (tracker_report.stage) {
		AP_TrackerReportDraw();
		return;
	}
#endif
	static const char *const names[] = {
		"REACH 10 WUMPA", "WEAPON CRATES", "WUMPA CRATES", "WUMPA FRUIT", "ITEMSANITY USE", "HIT CHARACTER"
	};
	AP_TrackerNode *n = &ap_tracker.nodes[ap_tracker.focus];
	AP_TrackerCheckCount rows[AP_TRACKER_PICKUP_ROWS + AP_TRACKER_SHARED_ROWS];
	char title[160], route[256], text[352], gate[320]; int i;
	AP_TrackerChecksBuild(n, ap_tracker.checks_page, rows, title, sizeof title, route, sizeof route);
	const ctr_content_pad *pad = AP_TrackerChecksPad(n);
	if (pad && pad->cup)
		AP_TrackerRouteText(pad->physical, ap_tracker.checks_page + 1, route, sizeof route);
	else
		AP_TrackerCupRoute(pad, 0, route, sizeof route);
	const char *gateLabel = AP_TrackerChecksGate(n, pad, gate, sizeof gate);
	char *extra = strchr(gate, '\r');
	if (extra) *extra++ = '\0';
	int height = extra ? 594 : 510;
	AP_TrackerRect(90,140,1100,height,AP_TrackerRGBA(10,15,18,255));
	AP_TrackerBorder(90,140,1100,height,TRACKER_MINT,3);
	AP_TrackerText(title,114,160,28,TRACKER_GOLD,1052);
	AP_TrackerText(route,114,201,18,TRACKER_WHITE,1052);
	if (gateLabel) {
		snprintf(text, sizeof text, "%s%s%s", gateLabel, gate[0] ? "   " : "", gate);
		AP_TrackerText(text,114,222,17,TRACKER_GOLD,1052);
	}
	AP_TrackerRewards rewards; AP_TrackerRewardsBuild(n,ap_tracker.checks_page,&rewards);
	int reward_pages=(rewards.count+AP_TRACKER_REWARDS_VISIBLE-1)/AP_TRACKER_REWARDS_VISIBLE;
	ap_tracker.checks_detail%=reward_pages+1;
	if (ap_tracker.checks_detail<reward_pages) {
		AP_TrackerCheckCount total={0};
		AP_TrackerCheckSource source={AP_ContentCodeChecked,AP_TrackerChecksLogic};
		for (i=0;i<rewards.count;i++) AP_TrackerCheckAdd(&total,rewards.rows[i].code,source);
		snprintf(text,sizeof text,"CHECKS %d/%d DONE   IN %d   OUT %d   UNKNOWN %d",
		         total.done,total.total,total.in_logic,total.out_logic,total.unknown);
		AP_TrackerText(text,114,244,18,TRACKER_WHITE,1052);
		for (i=ap_tracker.checks_detail*AP_TRACKER_REWARDS_VISIBLE;
		     i<rewards.count && i<(ap_tracker.checks_detail+1)*AP_TRACKER_REWARDS_VISIBLE;i++)
			AP_TrackerDrawCheckRow(&rewards.rows[i], pad, 272+(i%AP_TRACKER_REWARDS_VISIBLE)*40);
		if (pad && pad->cup)
			AP_TrackerText("CHECK STATES INCLUDE ANY ROUTE",114,595,16,TRACKER_WHITE,1052);
	} else {
	AP_TrackerText("CHECK FAMILY",114,251,18,TRACKER_WHITE,310);
	AP_TrackerText("DONE / TOTAL",434,251,18,TRACKER_WHITE,170);
	AP_TrackerText("IN LOGIC",654,251,18,TRACKER_WHITE,140);
	AP_TrackerText("OUT",834,251,18,TRACKER_WHITE,110);
	AP_TrackerText("UNKNOWN",994,251,18,TRACKER_WHITE,150);
	int y=294;
	for (i=0;i<AP_TRACKER_PICKUP_ROWS + AP_TRACKER_SHARED_ROWS;i++) {
		AP_TrackerCheckCount *r=&rows[i];
		if (i >= AP_TRACKER_PICKUP_ROWS && !r->total) continue;
		uint32_t rgb = AP_PadLookRGB(r->total && r->done==r->total ? AP_PAD_LOOK_DONE : AP_PAD_LOOK_OPEN);
		uint32_t green=AP_TrackerRGBA(AP_PadLookR(rgb),AP_PadLookG(rgb),AP_PadLookB(rgb),255);
		rgb=AP_PadLookRGB(AP_PAD_LOOK_STAGE2_WAITING);
		uint32_t red=AP_TrackerRGBA(AP_PadLookR(rgb),AP_PadLookG(rgb),AP_PadLookB(rgb),255);
		const char *name=i==0 && rows[0].total && ap_content_plan_checks()->wumpa==1 ? "10 WUMPA GLOBAL" : names[i];
		AP_TrackerText(name,114,y,21,r->total?TRACKER_WHITE:TRACKER_GRAY,310);
		if (!r->total) AP_TrackerText("NO CHECK HERE",434,y,19,TRACKER_GRAY,700);
		else {
			if (i < AP_TRACKER_PICKUP_ROWS) {
				snprintf(text,sizeof text,"%d / %d",r->done,r->total);
				AP_TrackerText(text,434,y,21,green,170);
			}
			snprintf(text,sizeof text,"%d",r->in_logic); AP_TrackerText(text,654,y,21,green,140);
			snprintf(text,sizeof text,"%d",r->out_logic); AP_TrackerText(text,834,y,21,red,110);
			snprintf(text,sizeof text,"%d",r->unknown); AP_TrackerText(text,994,y,21,TRACKER_GRAY,150);
		}
		y+=40;
	}
	AP_TrackerText("WUMPA CRATES + FRUIT: WUMPASANITY   WEAPON CRATES: ITEMBOXSANITY",114,548,15,TRACKER_WHITE,1052);
	AP_TrackerText(rows[4].total && rows[5].total ? "WEAPON USES IN ITEMS | HIT CHECKS IN RACERS" :
		rows[4].total ? "SEE ITEMS FOR INDIVIDUAL WEAPON USES" :
		rows[5].total ? "SEE RACERS FOR INDIVIDUAL HIT CHECKS" :
		"COUNTS ARE SHARED ACROSS RACE, CUP AND BOSS ROUTES",114,575,15,TRACKER_WHITE,1052);
	}
	for (i = 0; extra; ++i) {
		char *next = strchr(extra, '\r');
		if (next) *next++ = '\0';
		AP_TrackerText(extra,114 + (i % 2) * 532,616 + (i / 2) * 21,17,TRACKER_GOLD,510);
		extra = next;
	}
	snprintf(text,sizeof text,"L1/R1 TRACK %d/%d   UP/DOWN CHECKS %d/%d   ^ BACK",ap_tracker.checks_page+1,AP_TrackerChecksPages(n),ap_tracker.checks_detail+1,reward_pages+1);
#ifdef CTR_AP_LAP_UPLOAD
	if (ap_content_plan_active() && n->kind != 4 && (!pad || !pad->crystal))
		snprintf(text + strlen(text), sizeof text - strlen(text), "   [ REPORT LOGIC");
#endif
	AP_TrackerText(NativeMenu_Labels(text),114,140 + height - 33,18,TRACKER_WHITE,1052);
}

static int AP_TrackerShopPages(void)
{
	return AP_WumpaShopUsable(&ctr_wumpa_shop)
		? (ctr_wumpa_shop.slots + AP_TRACKER_REWARDS_VISIBLE - 1) / AP_TRACKER_REWARDS_VISIBLE : 0;
}

static void AP_TrackerDrawShop(void)
{
	char line[128];
	int pages = AP_TrackerShopPages();
	int hub = AP_WumpaShopHubOfLevel(GEM_STONE_VALLEY + ap_tracker.hub);
	int first = ap_tracker.checks_detail * AP_TRACKER_REWARDS_VISIBLE;
	AP_TrackerRect(90,140,1100,510,AP_TrackerRGBA(10,15,18,255));
	AP_TrackerBorder(90,140,1100,510,TRACKER_MINT,3);
	AP_TrackerText("WUMPA SHOP",114,160,28,TRACKER_GOLD,1052);
	AP_TrackerText(sdata->lngStrings[data.metaDataLEV[GEM_STONE_VALLEY+ap_tracker.hub].name_LNG],
	               114,201,18,TRACKER_WHITE,1052);
	for (int i = first; i < ctr_wumpa_shop.slots && i < first + AP_TRACKER_REWARDS_VISIBLE; ++i) {
		AP_TrackerReward row = {0};
		row.code = ctr_wumpa_shop.slot[hub][i].code;
		snprintf(row.name,sizeof row.name,"SLOT %d",i+1);
		AP_TrackerDrawCheckRow(&row, NULL, 250+(i-first)*40);
	}
	snprintf(line,sizeof line,"UP/DOWN SLOTS %d/%d   ^ BACK",ap_tracker.checks_detail+1,pages);
	AP_TrackerText(NativeMenu_Labels(line),114,610,18,TRACKER_WHITE,1052);
}
static void AP_TrackerActivityReason(const AP_TrackerNode *n, const ctr_content_pad *pad, int reason,
                                     char *out, size_t size)
{
	out[0] = '\0';
	if (reason == AP_PADACT_LOCK_HUB) {
		int keys = AP_PadActivityHubKeys(ap_tracker.hub, n->physical);
		if (pad && n->kind != 3 && pad->keys > keys) keys = pad->keys;
		AP_TrackerRequirementProgress(1u << 14, AP_GateCount(AP_IDX_KEY), keys, 0, out, size);
	} else if (reason == AP_PADACT_LOCK_PAD && pad && pad->has_rule) {
		AP_TrackerRequirementProgress(pad->rule_mask, AP_ContentPadRuleOwned(pad),
			pad->rule_count, pad->rule_distinct, out, size);
	} else if (reason == AP_PADACT_LOCK_RACER && pad && pad->racer_lock >= 0 &&
	           pad->racer_lock < AP_TRACKER_PROGRESS_RACERS) {
		snprintf(out, size, "NEEDS RACER %s", AP_TRACKER_RACER_NAME[pad->racer_lock]);
	} else if (reason == AP_PADACT_LOCK_STAGE2 && pad && pad->has_stage2) {
		AP_TrackerRequirementProgress(pad->stage2_mask, AP_ContentStage2Owned(pad),
			pad->stage2_count, 0, out, size);
	} else if ((reason == AP_PADACT_LOCK_TROPHY || reason == AP_PADACT_LOCK_CTRCHAL) &&
	           pad && pad->mode_count > 0) {
		const char *first = "WIN TROPHY RACE FIRST";
		if (pad->modes[0] == AP_CONTENT_MODE_CTR)
			first = ap_content_pad_ctr_first(pad) ? "PLACE FIRST IN CTR CHALLENGE" : "WIN CTR CHALLENGE FIRST";
		else if (pad->modes[0] == AP_CONTENT_MODE_RELIC)
			first = "EARN A RELIC FIRST";
		snprintf(out, size, "%s", first);
	} else if (reason == AP_PADACT_LOCK_BOSS) {
		AP_BossGateTrackerAdvert(ap_tracker.hub ? ap_tracker.hub - 1 : 4, -1, out, (int)size);
	}
	if (!out[0]) snprintf(out, size, "%s", AP_PadActivityReasonName(reason));
}

static int AP_TrackerActivityDetails(const AP_TrackerNode *n, const ctr_content_pad *pad, int mask,
                                     char *out, size_t size)
{
	size_t used = 0;
	out[0] = '\0';
	for (int reason = 1; reason < AP_PADACT_REASONS && used + 2 < size; ++reason) {
		if (!(mask & AP_PADACT_BIT(reason))) continue;
		if (used) out[used++] = '\r';
		AP_TrackerActivityReason(n, pad, reason, out + used, size - used);
		used += strlen(out + used);
	}
	int lines = used > 0;
	for (size_t i = 0; i < used; ++i)
		lines += out[i] == '\r';
	return lines;
}

static void AP_TrackerDrawActivities(void)
{
	AP_TrackerNode *n = &ap_tracker.nodes[ap_tracker.focus];
	const ctr_content_pad *pad = AP_TrackerChecksPad(n);
	char details[AP_PADACT_MAX_ROWS][512];
	int row_height[AP_PADACT_MAX_ROWS];
	int count = ap_tracker.acts.count;
	int extra = n->pad[0] && n->rival[0] ? 22 : 0;
	int w = 1050, h = 116 + extra;
	for (int i = 0; i < count; ++i) {
		int lines = AP_TrackerActivityDetails(n, pad, ap_tracker.acts.mask[i], details[i], sizeof details[i]);
		row_height[i] = lines > 1 ? lines * 23 + 11 : 44;
		h += row_height[i];
	}
	if (!count) h += 44;
	int x = (TRACKER_W - w) / 2, y = (TRACKER_H - h) / 2;
	AP_TrackerRect(x, y, w, h, AP_TrackerRGBA(10, 15, 18, 240));
	AP_TrackerBorder(x, y, w, h, TRACKER_MINT, 3);
	AP_TrackerText(n->title, x + 16, y + 12, 23, TRACKER_GOLD, w - 32);
	AP_TrackerText(n->pad, x + 16, y + 42, 18, TRACKER_WHITE, w - 32);
	AP_TrackerText(n->rival, x + 16, y + 42 + extra, 18, TRACKER_WHITE, w - 32);
	if (!count) AP_TrackerText("NOTHING TO START HERE", x + 16, y + 74 + extra, 18, TRACKER_GRAY, w - 32);
	int ry = y + 72 + extra;
	for (int i = 0; i < count; ++i) {
		int open = ap_tracker.acts.reason[i] == AP_PADACT_OPEN;
		if (i == ap_tracker.acts_cursor) AP_TrackerRect(x + 8, ry - 5, w - 16, row_height[i] - 2, AP_TrackerRGBA(120, 48, 12, 255));
		AP_TrackerText(AP_PadActivityName(ap_tracker.acts.activity[i]), x + 20, ry + 4, 23, TRACKER_WHITE, 295);
		if (open) AP_TrackerText(ap_tracker.acts.left[i] ? "START" : "REPLAY", x + 355, ry + 4, 21,
			ap_tracker.acts.left[i] ? TRACKER_GREEN : TRACKER_GOLD, w - 375);
		else {
			AP_TrackerLockIcon(x + 329, ry + 4);
			int dy = 0;
			char *line = details[i];
			while (line) {
				char *next = strchr(line, '\r');
				if (next) *next++ = '\0';
				AP_TrackerText(line, x + 355, ry + dy + 4, 19, TRACKER_WHITE, w - 375);
				dy += 23;
				line = next;
			}
		}
		ry += row_height[i];
	}
	int cursor = ap_tracker.acts_cursor;
	const char *controls = "^ BACK";
	if (cursor >= 0 && cursor < ap_tracker.acts.count && ap_tracker.acts.reason[cursor] == AP_PADACT_OPEN)
		controls = ap_tracker.acts.left[cursor] ? "* START   ^ BACK" : "* REPLAY   ^ BACK";
	AP_TrackerText(NativeMenu_Labels(controls), x + 16, y + h - 26, 14, TRACKER_WHITE, w - 32);
}
enum { AP_TRACKER_GOAL_FONT = 16, AP_TRACKER_GOAL_WIDTH = 440 };

static int AP_TrackerGoalWidth(const char *text, int len, void *ctx)
{
	(void)ctx;
	return AP_TrackerTextWidth(text, len, AP_TRACKER_GOAL_FONT);
}

static void AP_TrackerDrawGoals(void)
{
	AP_GoalLines goals;
	int count = AP_GoalAdvertLines(goals);
	for (int i = 0; i < count; ++i) {
		char *line = goals[i];
		int start, shown;
		AP_TextMarquee(AP_TrackerGoalWidth, NULL, line, (int)strlen(line),
		               AP_TRACKER_GOAL_WIDTH, sdata->frameCounter, &start, &shown);
		line[start + shown] = '\0';
		int width = AP_TrackerGoalWidth(line + start, shown, NULL);
		int y = 668 - (count - 1 - i) * 19;
		AP_TrackerText(line + start, (TRACKER_W - width) / 2, y,
		               AP_TRACKER_GOAL_FONT, TRACKER_GOLD, AP_TRACKER_GOAL_WIDTH);
	}
}

static void AP_TrackerDrawLegend(void)
{
	int plan = ap_content_plan_active();
	int partial = plan && g_config.trackerPartialColour;
	struct { const char *text; uint32_t colour; } entries[] = {
		{partial ? "GREEN ALL IN LOGIC" : plan ? "GREEN IN LOGIC" : "GREEN OPEN", TRACKER_GREEN},
		{partial ? "ORANGE SOME IN" : NULL, TRACKER_ORANGE},
		{plan ? "RED OUT" : "RED LOCKED", TRACKER_RED},
		{"GREY DONE", TRACKER_GRAY},
		{plan ? "BLUE UNKNOWN" : "GOLD BOSS BEATEN", plan ? TRACKER_UNKNOWN : TRACKER_GOLD},
		{"LETTER LOCK NEEDS ITEM", TRACKER_WHITE},
	};
	const int count = sizeof entries / sizeof entries[0];
	const int gap = 14;
	const int available = ap_net_is_connected() ? 1216 : 1070;
	int height = 15, widths[count], x = 32;
	for (;; --height) {
		int width = 0;
		for (int i = 0; i < count; ++i) {
			const char *label = entries[i].text;
			widths[i] = label ? AP_TrackerTextWidth(label, (int)strlen(label), height) + gap : 0;
			width += widths[i];
		}
		if (width <= available || height == 10) break;
	}
	for (int i = 0; i < count; ++i) {
		if (entries[i].text)
			AP_TrackerText(entries[i].text, x, 718, height, entries[i].colour, widths[i] - gap + 2);
		x += widths[i];
	}
}

/* Routes describe where to drive. Reachability still belongs to the existing
 * location logic, which can be true through a different leg or racer. */
static void AP_TrackerRouteText(int node, int leg, char *out, size_t size)
{
	const ctr_content_pad *pad = ap_content_plan_pad(node);
	int garage = node >= AP_CONTENT_GARAGE_CUP_PAD;
	int hub = pad ? pad->hub : node == AP_CONTENT_GARAGE_CUP_PAD + 4 ? GEM_STONE_VALLEY :
	          GEM_STONE_VALLEY + 1 + node - AP_CONTENT_GARAGE_CUP_PAD;
	if (hub < GEM_STONE_VALLEY || hub >= GEM_STONE_VALLEY + AP_TRACKER_TAB_HUBS) return;
	const char *place = sdata->lngStrings[data.metaDataLEV[hub].name_LNG];
	const char *name = garage ? "BOSS GARAGE" : AP_TrackerPadName(node);
	char cup[192] = "";
	if (pad && pad->cup) {
		const char *title = pad->room_title[0] ? pad->room_title : pad->display_name;
		if (leg) snprintf(cup, sizeof cup, "  /  %s  /  LEG %d OF %d", title, leg, AP_CONTENT_CUP_LEGS);
		else snprintf(cup, sizeof cup, "  /  %s", title);
	}
	snprintf(out, size, "%s  /  %s%s%s", place, name, garage ? "" : " PAD", cup);
}

#define AP_TRACKER_LIST_ROWS 6
static int AP_TrackerListPages(int count)
{
	return count > 0 ? (count + AP_TRACKER_LIST_ROWS - 1) / AP_TRACKER_LIST_ROWS : 1;
}

static void AP_TrackerDrawRoutes(int hints)
{
	int count;
	const int64_t *codes = NULL;
	if (hints) count = ap_net_hint_count();
	else codes = ap_content_plan_wumpa_checks(&count);
	AP_TrackerFrame(hints ? "RECEIVED HINTS" : "REACH 10 WUMPA");
	int pages = AP_TrackerListPages(count);
	if (ap_tracker.list_page >= pages) ap_tracker.list_page = 0;
	int first = ap_tracker.list_page * AP_TRACKER_LIST_ROWS;
	char line[384];
	if (count <= 0) {
		const char *empty = !hints ? "NO PER-TRACK CHECKS" :
			!ap_net_is_connected() ? "OFFLINE" : count == AP_HINTS_WAITING ? "WAITING FOR SERVER" :
			count == AP_HINTS_UNAVAILABLE ? "SERVER HINTS UNAVAILABLE" : "NO SAVED HINTS YET";
		AP_TrackerText(empty, 54, 160, 23, TRACKER_WHITE, 1140);
	} else {
		snprintf(line, sizeof line, "%d %s    PAGE %d OF %d", count, hints ? "SAVED HINTS" : "CHECKS",
		         ap_tracker.list_page + 1, pages);
		AP_TrackerText(line, 54, 114, 18, TRACKER_MINT, 570);
		AP_TrackerText("ROUTES MAY STILL BE LOCKED", 735, 114, 17, TRACKER_UNKNOWN, 480);
	}
	for (int i = first; i < first + AP_TRACKER_LIST_ROWS && i < count; ++i) {
		int y = 154 + (i - first) * 90;
		int64_t code;
		int done;
		if (hints) {
			APNetHint row;
			if (!ap_net_hint(i, &row)) continue;
			done = row.found;
			code = row.local_check ? row.location : 0;
			snprintf(line, sizeof line, "%s  FOR  %s", row.item, row.local_item ? "YOU" : row.recipient);
			AP_TrackerText(line, 195, y, 22, done ? TRACKER_GRAY : TRACKER_GOLD, 1000);
			snprintf(line, sizeof line, "%s  /  %s", row.local_check ? "YOUR WORLD" : row.finder, row.check);
			AP_TrackerText(line, 195, y + 26, 19, TRACKER_WHITE, 1000);
		} else {
			code = codes[i];
			done = AP_ContentCodeChecked(code);
			AP_TrackerText(ap_content_plan_check_title(code), 195, y, 22, done ? TRACKER_GRAY : TRACKER_WHITE, 1000);
		}
		AP_TrackerText(done ? "FOUND" : "PENDING", 54, y, 18, done ? TRACKER_GRAY : TRACKER_MINT, 123);
		if (!code) continue;
		int routes;
		const ctr_tracker_route *path = ap_content_plan_routes(code, &routes);
		if (!routes) continue;
		int n = (ap_tracker.route_index % routes + routes) % routes;
		int routeY = y + (hints ? 51 : 31);
		if (routes > 1) {
			snprintf(line, sizeof line, "%d / %d", n + 1, routes);
			AP_TrackerText(line, 54, routeY, 18, TRACKER_GOLD, 123);
		}
		line[0] = 0;
		AP_TrackerRouteText(path[n].node, path[n].leg, line, sizeof line);
		AP_TrackerText(line, 195, routeY, 18, TRACKER_MINT, 1000);
	}
	AP_TrackerText(NativeMenu_Labels("L1/R1 TABS   UP/DOWN PAGE   LEFT/RIGHT OTHER ROUTES   ^ BACK"),
	               32, 744, 16, TRACKER_WHITE, 1210);
}

static void AP_TrackerDrawListTab(void)
{
	if (ap_tracker.tab == AP_TRACKER_TAB_HINTS || ap_tracker.tab == AP_TRACKER_TAB_WUMPA) {
		AP_TrackerDrawRoutes(ap_tracker.tab == AP_TRACKER_TAB_HINTS);
		return;
	}
	if (ap_tracker.tab == AP_TRACKER_TAB_RACERS) AP_TrackerDrawRacers();
	else AP_TrackerDrawItems();
	AP_TrackerText(AP_TrackerWumpaCount() ? NativeMenu_Labels("L1/R1 TABS INCLUDING 10 WUMPA AND HINTS   MOUSE < > TABS   ^ BACK")
		: NativeMenu_Labels("L1/R1 TABS INCLUDING HINTS   MOUSE < > TABS   ^ BACK"), 32, 744, 16, TRACKER_WHITE, 1210);
}

static void AP_TrackerDraw(void)
{
	AP_TrackerHubAsset *h = &ap_tracker.hubs[ap_tracker.hub]; int i; char line[256];
	if (ap_tracker.tab >= AP_TRACKER_TAB_HUBS) {
		AP_TrackerDrawListTab();
		return;
	}
	AP_TrackerFrame(sdata->lngStrings[data.metaDataLEV[GEM_STONE_VALLEY+ap_tracker.hub].name_LNG]);
	AP_TrackerBlit(h->pixels,h->width,h->height,ap_tracker.map_x+4,ap_tracker.map_y+6,ap_tracker.map_w,ap_tracker.map_h,AP_TrackerRGBA(0,0,0,255));
	AP_TrackerBlit(h->pixels,h->width,h->height,ap_tracker.map_x,ap_tracker.map_y,ap_tracker.map_w,ap_tracker.map_h,TRACKER_WHITE);
	for(i=0;i<ap_tracker.count;i++) {
		AP_TrackerNode *n=&ap_tracker.nodes[i]; int edge=n->cx<640?n->cx+n->cw:n->cx;
		int state = AP_TrackerNodeState(AP_TrackerNodeOpen(n), AP_TrackerNodeChecks(n), g_config.trackerPartialColour);
		uint32_t color = AP_TrackerCheckColour(state);
		if (!ap_content_plan_active()) {
			int look=n->physical>=0?AP_PadLook(n->physical,n->destination):AP_PAD_LOOK_NONE;
			if(n->kind==3) look=AP_PadLookFromState(AP_TrackerBossNodeState(AP_TrackerBitState(n->bit),
				ap_tracker.hub?AP_BossGarageOpen(ap_tracker.hub-1):AP_OxideGarageOpen()),0);
			uint32_t rgb=AP_PadLookRGB(AP_TrackerNodeColour(look));
			color=AP_TrackerRGBA(AP_PadLookR(rgb),AP_PadLookG(rgb),AP_PadLookB(rgb),255);
		}
		AP_TrackerLine(n->x,n->y,edge,n->cy+24,TRACKER_MINT,2);
		AP_TrackerCircle(n->x,n->y,12,AP_TrackerRGBA(0,0,0,255),0);
		AP_TrackerCircle(n->x,n->y,8,color,0);
		if (state == AP_TRACKER_NODE_PARTIAL)
			AP_TrackerLine(n->x-4,n->y,n->x+4,n->y,AP_TrackerRGBA(20,20,20,255),2);
		if(i==ap_tracker.focus) { AP_TrackerCircle(n->x,n->y,21,TRACKER_MINT,3); AP_TrackerCircle(n->x,n->y,26,TRACKER_MINT,2); }
	}
	/* Exits stay at their physical map positions. */
	{
		s16 *item=D232.hubItemsXY_ptrArray[ap_tracker.hub];
		for(;item[0]!=-1;item+=4) if(item[3]<0) {
			int x,y; AP_TrackerProject(AP_TRACKER_MARK_EXIT,item[0],item[1],&x,&y);
			AP_TrackerArrow(x,y,0x1000-item[2],9,TRACKER_WHITE);
		}
	}
	if(sdata->gGT->levelID==GEM_STONE_VALLEY+ap_tracker.hub && sdata->gGT->drivers[0] && sdata->gGT->drivers[0]->instSelf) {
		int x,y; MATRIX *m=&sdata->gGT->drivers[0]->instSelf->matrix;
		AP_TrackerProject(AP_TRACKER_MARK_WORLD,m->t[0],m->t[2],&x,&y);
		AP_TrackerArrow(x,y,sdata->gGT->drivers[0]->rotCurr.y+0x800,10,TRACKER_GOLD);
	}
	for(i=0;i<ap_tracker.count;i++) AP_TrackerDrawNode(i);
	if (ap_tracker.checks_open && ap_tracker.count) {
		AP_TrackerDrawChecks();
		return;
	}
	AP_TrackerDrawGoals();
	if(AP_WumpaShopHubTrackerLine(GEM_STONE_VALLEY+ap_tracker.hub,line,(int)sizeof line)) {
		size_t len = strlen(line);
		snprintf(line + len, sizeof line - len, "   R2 SLOTS");
		AP_TrackerText(NativeMenu_Labels(line),32,687,16,TRACKER_GOLD,1210);
	}
	if(ap_tracker.pinned && ap_tracker.count) {
		AP_TrackerNode *n=&ap_tracker.nodes[ap_tracker.focus]; int bits[AP_PAD_DISPLAY_BITS_MAX], remaining=n->physical>=0?AP_PadUncollectedGlowBits(n->destination,bits,AP_PAD_DISPLAY_BITS_MAX):0;
		const ctr_content_pad *plan=ap_content_plan_active()&&n->physical>=0?ap_content_plan_pad(n->physical):NULL;
		int boxes=plan?(plan->cup?ap_content_cup_box_pending(plan,ap_content_plan_pad,AP_ContentCodeChecked):ap_content_box_pending(plan,AP_ContentCodeChecked)):AP_PadUncollectedBoxCount(n->destination), letters=0, k;
		if(plan) { for(k=0;k<3;k++) letters+=plan->letter_locations[k]>0 && !AP_ContentCodeChecked(plan->letter_locations[k]); }
		if(plan) remaining-=boxes+letters; /* the plan's list holds both */
		if (plan && (ap_content_plan_sanity_pad(n->physical,0,NULL,320) || ap_content_plan_sanity_pad(n->physical,1,NULL,320) || ap_content_plan_sanity_pad(n->physical,2,NULL,320)))
			snprintf(line,sizeof line,"LEFT: %d RACE, %d BOX, %d LETTER | %d WEAPON CRATES, %d WUMPA CRATES, %d FRUIT",remaining,boxes,letters,
			         AP_SanityPadPending(n->physical,0),AP_SanityPadPending(n->physical,1),AP_SanityPadPending(n->physical,2));
		else snprintf(line,sizeof line,"%s: %d RACE CHECKS, %d BOXES, %d LETTERS LEFT",n->title,remaining,boxes,letters);
		int shared = AP_ContentPadSharedChecks(plan, AP_CONTENT_PLAIN_MODES, NULL);
		if (shared) {
			size_t len = strlen(line);
			snprintf(line + len, sizeof line - len, " | %d SHARED", shared);
		}
		AP_TrackerText(line,32,718,14,TRACKER_WHITE,1060);
	} else {
		AP_TrackerDrawLegend();
	}
	if (!ap_net_is_connected()) AP_TrackerText("OFFLINE",1120,718,15,TRACKER_UNKNOWN,120);
	{
		/* #375: Cross opens the activity list when the seed allows starts. */
		int launch = AP_TrackerLaunchEnabled();
		AP_TrackerText(launch ? NativeMenu_Labels("L1/R1 TABS   D-PAD FOCUS   * ACTIVITIES   [ CHECKS   ^ BACK") : NativeMenu_Labels("L1/R1 TABS   D-PAD FOCUS   * INSPECT   [ CHECKS   ^ BACK"),
			32,744,16,TRACKER_WHITE,1210);
	}
	if (ap_tracker.acts_open && ap_tracker.count) AP_TrackerDrawActivities();
	if (ap_tracker.shop_open) AP_TrackerDrawShop();
}

static void AP_TrackerRender(void)
{
	ap_tracker_draw.count = ap_tracker_draw.changed = ap_tracker_draw.overflow = 0;
	AP_TrackerDraw();
	if (!ap_tracker_draw.overflow && (ap_tracker_draw.changed || ap_tracker_draw.count != ap_tracker_draw.previous))
		AP_TrackerRepaint();
	ap_tracker_draw.previous = ap_tracker_draw.overflow ? -1 : ap_tracker_draw.count;
}

int AP_TrackerOpen(void) { return ap_tracker.open; }
/* The hub pause menu's TRACKER row. The request is consumed by the next
 * AP_TrackerMenuFrame, which opens the tracker only in the same pause context
 * the Square shortcut uses. */
static int ap_tracker_request;
void AP_TrackerRequestOpen(void) { ap_tracker_request=1; }
int AP_TrackerAvailable(void)
{
	struct GameTracker *gt=sdata->gGT;
	return gt && ctr_cfg_active() && (gt->gameMode1&ADVENTURE_ARENA) && LOAD_IsOpen_AdvHub();
}
static void AP_TrackerClose(void)
{
#ifdef CTR_AP_LAP_UPLOAD
	tracker_report.stage = REPORT_CLOSED;
#endif
	ap_tracker.open=0; ap_tracker.pinned=0; ap_tracker.acts_open=0; ap_tracker.checks_open=0; ap_tracker.shop_open=0;
	if(g_window && (SDL_GetWindowFlags(g_window)&SDL_WINDOW_FULLSCREEN)) SDL_HideCursor();
}
int AP_TrackerMenuFrame(void)
{
	struct GameTracker *gt=sdata->gGT; int tap=sdata->buttonTapPerPlayer[0], i;
	int context=gt && ctr_cfg_active() && (gt->gameMode1&ADVENTURE_ARENA) &&
		(gt->gameMode1&PAUSE_1) && LOAD_IsOpen_AdvHub() && sdata->ptrActiveMenu &&
		sdata->ptrActiveMenu->funcPtr==MainFreeze_MenuPtrDefault && !sdata->ptrDesiredMenu;
	float mx,my; unsigned buttons;
	if(!context) { ap_tracker_request=0; if(ap_tracker.open) AP_TrackerClose(); return 0; }
	/* MainFrame reads this aggregate after the overlay. An owned Start must
	 * not also unpause the retail menu after going back one tracker level. */
	if(ap_tracker.open) sdata->AnyPlayerTap &= ~BTN_START;
	buttons=SDL_GetMouseState(&mx,&my);
	if(!ap_tracker.open) {
		/* Square in the hub pause menu, or its TRACKER row. */
		int requested=ap_tracker_request; ap_tracker_request=0;
		if(!(tap&BTN_SQUARE) && !requested) return 0;
		if(!AP_TrackerLoadAssets()) { AP_TrackerShutdown(); return 0; }
		AH_Pause_Destroy(); ap_tracker.open=1; ap_tracker.hub=gt->levelID-GEM_STONE_VALLEY;
		sdata->AnyPlayerTap &= ~BTN_START; /* The successful opening frame owns it too. */
		if(ap_tracker.hub<0 || ap_tracker.hub>=5) ap_tracker.hub=0;
		ap_tracker.tab=ap_tracker.hub;
		ap_tracker.pinned=0; ap_tracker.acts_open=0; ap_tracker.checks_open=0; AP_TrackerBuildNodes(1);
		SDL_ShowCursor(); AP_LogLine("[AP TRACKER] enlarged hub map opened\n");
	} else if(ap_tracker.shop_open) {
		int pages = AP_TrackerShopPages();
		if (!pages || tap&(BTN_TRIANGLE|BTN_START|BTN_R2)) ap_tracker.shop_open=0;
		else if (tap&(BTN_UP|BTN_DOWN))
			ap_tracker.checks_detail=(ap_tracker.checks_detail+((tap&BTN_UP)?pages-1:1))%pages;
	} else if(ap_tracker.checks_open) {
		/* The detail page owns Back and shoulder buttons, including Start. */
		int pages=AP_TrackerChecksPages(&ap_tracker.nodes[ap_tracker.focus]);
		ap_tracker.checks_page%=pages;
#ifdef CTR_AP_LAP_UPLOAD
		if (tracker_report.stage) AP_TrackerReportInput(tap);
		else if (tap & BTN_SQUARE && !(tap & (BTN_TRIANGLE | BTN_START)) && ap_tracker.count && ap_content_plan_active()) {
			AP_TrackerNode *n = &ap_tracker.nodes[ap_tracker.focus];
			const ctr_content_pad *pad = AP_TrackerChecksPad(n);
			if (n->kind != 4 && (!pad || !pad->crystal)) AP_TrackerReportOpen(n);
		} else
#endif
		if(tap&(BTN_TRIANGLE|BTN_START)) ap_tracker.checks_open=0;
		else if(tap&(BTN_L1|BTN_R1)) {
			ap_tracker.checks_page=(ap_tracker.checks_page+((tap&BTN_L1)?pages-1:1))%pages;
			ap_tracker.checks_detail=0;
		} else if(tap&(BTN_UP|BTN_DOWN)) {
			int details=AP_TrackerChecksDetails(&ap_tracker.nodes[ap_tracker.focus]);
			ap_tracker.checks_detail=(ap_tracker.checks_detail+((tap&BTN_UP)?details-1:1))%details;
		}
	} else if(ap_tracker.acts_open) {
		/* #375 activity list: it owns input until it closes or starts. */
		AP_TrackerNode *n=&ap_tracker.nodes[ap_tracker.focus];
		AP_TrackerActivitiesBuild(); /* live: a received item updates the rows */
		if(ap_tracker.acts_cursor>=ap_tracker.acts.count) ap_tracker.acts_cursor=0;
		if(tap&(BTN_TRIANGLE|BTN_START) || !AP_TrackerLaunchEnabled() || ap_tracker.count<=0) ap_tracker.acts_open=0;
		else if(tap&(BTN_UP|BTN_DOWN) && ap_tracker.acts.count)
			ap_tracker.acts_cursor=(ap_tracker.acts_cursor+((tap&BTN_UP)?ap_tracker.acts.count-1:1))%ap_tracker.acts.count;
		else if((tap&(BTN_CROSS|BTN_CIRCLE)) && ap_tracker.acts.count && ap_tracker.acts.reason[ap_tracker.acts_cursor]==AP_PADACT_OPEN) {
			int row=ap_tracker.acts_cursor;
			if(AP_TrackerLaunchBegin(ap_tracker.hub,n->kind==3?-1:n->physical,n->kind==3?-1:n->destination,
			                         ap_tracker.acts.activity[row],ap_tracker.acts.launchMode[row])) {
				AP_TrackerClose(); return 1;
			}
		}
	} else {
		if(tap&(BTN_TRIANGLE|BTN_START)) { AP_TrackerClose(); return 1; }
		int racersOn=AP_TrackerRacersOn(), wumpaOn=AP_TrackerWumpaCount(), step=0;
		ap_tracker.tab=AP_TrackerTabSettlePure(ap_tracker.tab,ap_tracker.hub,racersOn,wumpaOn);
		if(tap&(BTN_L1|BTN_R1)) step=(tap&BTN_L1)?-1:1;
		if(!step && (buttons&SDL_BUTTON_LMASK) && !(ap_tracker.mouse_buttons&SDL_BUTTON_LMASK)) {
			int vx,vy,vw,vh;
			if(NativeRenderer_DisplayRectToWindow(0,0,activeDispEnv.disp.w,activeDispEnv.disp.h,&vx,&vy,&vw,&vh) && vw>0 && vh>0) {
				int x=(int)((mx-vx)*TRACKER_W/vw), y=(int)((my-vy)*TRACKER_H/vh);
				if(y>=30 && y<96 && x>=180 && x<280) step=-1;
				else if(y>=30 && y<96 && x>=1020 && x<1120) step=1;
			}
		}
		if(step) {
			ap_tracker.tab=AP_TrackerTabStepPure(ap_tracker.tab,step,racersOn,wumpaOn);
			ap_tracker.list_page = ap_tracker.route_index = 0;
			if(ap_tracker.tab<AP_TRACKER_TAB_HUBS) ap_tracker.hub=ap_tracker.tab;
			ap_tracker.pinned=0; ap_tracker.acts_open=0; AP_TrackerBuildNodes(1);
		}
		if(ap_tracker.tab>=AP_TRACKER_TAB_HUBS) {
			if (ap_tracker.tab == AP_TRACKER_TAB_HINTS || ap_tracker.tab == AP_TRACKER_TAB_WUMPA) {
				int pages = AP_TrackerListPages(ap_tracker.tab == AP_TRACKER_TAB_HINTS ? ap_net_hint_count() : wumpaOn);
				if (tap & (BTN_UP | BTN_DOWN)) {
					ap_tracker.list_page = (ap_tracker.list_page + ((tap & BTN_UP) ? pages - 1 : 1)) % pages;
					ap_tracker.route_index = 0;
				} else if (tap & (BTN_LEFT | BTN_RIGHT)) {
					ap_tracker.route_index += (tap & BTN_LEFT) ? -1 : 1;
				}
			}
		} else {
			if ((tap&BTN_R2) && AP_TrackerShopPages()) {
				ap_tracker.shop_open=1;
				ap_tracker.checks_detail=0;
			} else if((tap&BTN_SQUARE) && ap_tracker.count) {
				ap_tracker.checks_open=1; ap_tracker.checks_page=0; ap_tracker.checks_detail=0;
			} else {
			if(tap&(BTN_UP|BTN_DOWN|BTN_LEFT|BTN_RIGHT)) {
				int dx=0, dy=0;
				if(tap&BTN_UP) dy=-1;
				else if(tap&BTN_DOWN) dy=1;
				else dx=(tap&BTN_LEFT)?-1:1;
				AP_TrackerCardMove(ap_tracker.cards, ap_tracker.count, dx, dy,
				                   &ap_tracker.focus, &ap_tracker.pinned);
			}
			if((tap&(BTN_CROSS|BTN_CIRCLE)) && AP_TrackerLaunchEnabled() && ap_tracker.count) {
				/* #375: open the focused node's activities; the summary line
				 * below the map shows its counts meanwhile. */
				ap_tracker.pinned=1; ap_tracker.acts_open=1; AP_TrackerActivitiesBuild();
				ap_tracker.acts_cursor=AP_PadActivityCursor(&ap_tracker.acts);
			}
			else if(tap&(BTN_CROSS|BTN_CIRCLE)) ap_tracker.pinned=!ap_tracker.pinned;
			if(mx!=ap_tracker.mouse_x || my!=ap_tracker.mouse_y || (buttons&SDL_BUTTON_LMASK)) {
				int vx,vy,vw,vh;
				if(NativeRenderer_DisplayRectToWindow(0,0,activeDispEnv.disp.w,activeDispEnv.disp.h,&vx,&vy,&vw,&vh) && vw>0 && vh>0) {
					int x=(int)((mx-vx)*TRACKER_W/vw), y=(int)((my-vy)*TRACKER_H/vh);
					for(i=0;i<ap_tracker.count;i++) {
						AP_TrackerNode *n=&ap_tracker.nodes[i]; int dx=x-n->x,dy=y-n->y;
						if(dx*dx+dy*dy<=28*28 || (x>=n->cx && x<n->cx+n->cw && y>=n->cy && y<n->cy+n->ch)) {
							ap_tracker.focus=i;
							if((buttons&SDL_BUTTON_LMASK) && !(ap_tracker.mouse_buttons&SDL_BUTTON_LMASK)) ap_tracker.pinned=!ap_tracker.pinned;
							break;
						}
					}
				}
			}
			}
		}
	}
	ap_tracker.mouse_x=mx; ap_tracker.mouse_y=my; ap_tracker.mouse_buttons=buttons;
	AP_TrackerBuildNodes(0);
	/* A room refresh can replace the focused cup while rebuilding nodes. */
	if (ap_tracker.checks_open && ap_tracker.count) {
		ap_tracker.checks_page%=AP_TrackerChecksPages(&ap_tracker.nodes[ap_tracker.focus]);
		ap_tracker.checks_detail%=AP_TrackerChecksDetails(&ap_tracker.nodes[ap_tracker.focus]);
	}
	AP_TrackerRender(); return 1;
}
void AP_TrackerPresent(void)
{
	if(ap_tracker.open && (!sdata->gGT || !(sdata->gGT->gameMode1&PAUSE_1) || !ctr_cfg_active())) AP_TrackerClose();
	if(ap_tracker.open && ap_tracker.canvas) NativeRenderer_PresentOverlayRGBA((const unsigned char *)ap_tracker.canvas,TRACKER_W,TRACKER_H,ap_tracker_revision);
}
void AP_TrackerShutdown(void)
{
	int h,f,c; AP_TrackerClose();
	ap_tracker_draw.previous = -1;
	for(h=0;h<5;h++) free(ap_tracker.hubs[h].pixels);
	for(f=0;f<2;f++) for(c=0;c<96;c++) free(ap_tracker.glyphs[f][c].pixels);
	free(ap_tracker.canvas); memset(&ap_tracker,0,sizeof ap_tracker);
}
