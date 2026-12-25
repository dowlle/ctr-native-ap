// Included by ArchipelagoSession.c. A custom track without authored box spots
// stands its item boxes on some of its weapon crates (ap_box_seat_logic.h). The
// crate stays away until its box is broken.
#include <ap_cup_box_policy.h>
#include <ap_box_seat_logic.h>
#include <ap_box_spot_logic.h>

struct SeatCrate { s16 at[4]; struct Instance *inst; };
static struct
{
	uint32_t attempt;
	int physical, count;
	struct SeatCrate seats[AP_BOX_SPOT_MAX_NUMBER];
} s_seats;

// Boss routes have no physical pad. Resolve the individual race once for
// this attempt by its track identity. Never cache plan pointers.
static int BoxBossPad(const ap_xroute *route)
{
	static uint64_t session, epoch;
	static uint32_t attempt;
	static int physical;
	if (session != route->session_id || epoch != route->plan_epoch || attempt != route->attempt)
	{
		session = route->session_id;
		epoch = route->plan_epoch;
		attempt = route->attempt;
		physical = -1;
		for (int i = 0; i <= AP_HUB_CUP_PAD_LAST; ++i)
		{
			const ctr_content_pad *pad = ap_content_plan_pad(i);
			if (pad && pad->occupied && !pad->crystal && !pad->cup &&
			    !strcmp(pad->track_id, route->track_id))
			{
				physical = i;
				break;
			}
		}
	}
	return physical;
}

// The pad whose boxes stand on the route's track, or NULL.
static const ctr_content_pad *BoxTrackPad(const ap_xroute *route)
{
	int physical = route->physical;
	if (route->kind == AP_XROUTE_BOSS) { physical = BoxBossPad(route); }
	else if (route->kind == AP_XROUTE_CUP_LEG)
	{
		const ctr_content_pad *cup = ap_content_plan_pad(physical);
		physical = cup && cup->cup && (unsigned)route->leg < AP_CONTENT_CUP_LEGS ? cup->legs[route->leg].track_pad : -1;
	}
	const ctr_content_pad *pad = physical < 0 ? NULL : ap_content_plan_pad(physical);
	return pad && pad->occupied && !pad->cup && !pad->crystal ? pad : NULL;
}

static bool SeatPoolItem(const struct Instance *inst)
{
	const struct JitPool *pool = &GAME_TRACKER->JitPools.instance;
	return AP_BoxSeat_PoolItem((uintptr_t)inst, (uintptr_t)pool->ptrPoolData, pool->maxItems, pool->itemSize);
}

// The weapon crates the room counted, in its order. Returns -1 without them.
static int SeatCrates(const ctr_content_pad *pad, struct SeatCrate *crates, int max)
{
	const ctr_content_package *package = ap_content_plan_package(pad->package_index);
	const bool relic = (GAME_TRACKER->gameMode1 & RELIC_RACE) != 0;
	if (!package) { return -1; }
	if (relic && package->has_relic_files)
	{
		// The Relic files can hold other crates: the boxes stand where the main files have them.
		const int level = ArchipelagoVenue_Level(ap_xvenue_source(pad->package_index, 0));
		const struct NativeTrackMetadata *track = level < 0 ? NULL : NativeTrackRegistry_Get(NativeTrackLibrary_Current(), level);
		short (*rows)[4] = track ? malloc(max * sizeof *rows) : NULL;
		const long found = rows ? ap_xvenue_weapon_crates(ap_xvenue_source(pad->package_index, 0), track->levPath, track->vrmPath, rows, max) : -1;
		for (int i = 0; i < found && i < max; ++i) { memcpy(crates[i].at, rows[i], sizeof crates[i].at); }
		free(rows);
		return found > max ? -1 : (int)found;
	}
	if (!package->weapon_crates && package->fill_weapon_count)
	{
		for (int i = 0; i < package->fill_weapon_count; ++i)
		{
			const ctr_content_fill_weapon *row = &package->fill_weapons[i];
			crates[i] = (struct SeatCrate){{row->pos[0], row->pos[1], row->pos[2], row->rot[1]}, AP_TrackFillWeaponOrdinal(GAME_TRACKER, i)};
		}
		return package->fill_weapon_count;
	}
	const struct Level *level = GAME_TRACKER->level1;
	int found = 0;
	for (u32 i = 0; level && level->ptrInstDefs && i < level->numInstances; ++i)
	{
		const struct InstDef *def = &level->ptrInstDefs[i];
		if (!def->model || def->model->id != PU_RANDOM_CRATE) { continue; }
		if (found == max) { return -1; }
		struct Instance *inst = SeatPoolItem(def->ptrInstance) && def->ptrInstance->instDef == def ? def->ptrInstance : NULL;
		crates[found++] = (struct SeatCrate){{def->pos.x, def->pos.y, def->pos.z, def->rot.y}, inst};
	}
	return found;
}

// The same spread as the room's: every disagreement stands no box at all.
static int SeatSpread(const ctr_content_pad *pad, const struct SeatCrate *crates, int count)
{
	const int limit = pad->box_reviewed_crates ? pad->box_reviewed_crates : count;
	int excluded = 0;
	for (int i = 0; i < pad->box_excluded_count; ++i)
	{
		const int ordinal = pad->box_excluded[i] - 1;
		if (ordinal < 0 || ordinal >= count ||
		    (!pad->box_excluded_ordinals_only && memcmp(crates[ordinal].at, pad->box_excluded_pos[i], sizeof pad->box_excluded_pos[i]))) { return 0; }
		excluded += ordinal < limit;
	}
	if (count != pad->box_crates || limit > count || pad->box_count > AP_BoxSeat_Count(limit - excluded)) { return 0; }
	for (int i = 0; i < pad->box_count; ++i)
	{
		const long ordinal = AP_BoxSeat_Original((long)i * (limit - excluded) / pad->box_count, pad->box_excluded, excluded);
		s_seats.seats[i] = crates[ordinal];
		if (pad->box_seat_spots & (1u << i))
		{
			s_seats.seats[i] = (struct SeatCrate){{pad->box_pos[i][0], pad->box_pos[i][1], pad->box_pos[i][2], pad->box_rot_y[i]}, NULL};
		}
	}
	return pad->box_count;
}

// On every start and restart, once all crates stand.
void ArchipelagoSession_SeatBoxes(void)
{
	enum { MAX_CRATES = 4096 };
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	memset(&s_seats, 0, sizeof s_seats);
	if (!s_ap.attached || !route->attempt || route->host_level != GAME_TRACKER->levelID || route->host_level < NATIVE_TRACK_CUSTOM_ID_BASE) { return; }
	const ctr_content_pad *pad = BoxTrackPad(route);
	if (!pad || pad->box_count < 1 || pad->box_count > AP_BOX_SPOT_MAX_NUMBER) { return; }
	s_seats.attempt = route->attempt;
	s_seats.physical = pad->physical;
	if (pad->box_spots)
	{
		// An older room's spot can be exactly the place of a crate it adds.
		for (int i = 0; i < pad->box_count; ++i)
		{
			const s16 *at = pad->box_pos[i];
			s_seats.seats[i] = (struct SeatCrate){{at[0], at[1], at[2], pad->box_rot_y[i]}, HostFillWeaponAt(at, pad->box_rot_y[i])};
			// Boss logic counts every crate of the venue.
			if (s_seats.seats[i].inst && route->kind == AP_XROUTE_BOSS) { return; }
		}
		s_seats.count = pad->box_count;
		return;
	}
	if (route->kind == AP_XROUTE_BOSS) { return; }
	struct SeatCrate *crates = calloc(MAX_CRATES, sizeof *crates);
	const int count = crates ? SeatCrates(pad, crates, MAX_CRATES) : -1;
	s_seats.count = count > 0 ? SeatSpread(pad, crates, count) : 0;
	free(crates);
	if (!s_seats.count) { AP_LogLine("[AP BOX] this track's weapon crates differ from the room; no item box stands\n"); }
}

static bool BoxSeatsReady(const ap_xroute *route, const ctr_content_pad *pad)
{
	if (s_seats.attempt == route->attempt && s_seats.physical == pad->physical) { return s_seats.count == pad->box_count; }
	return pad->box_spots != 0;
}

static void BoxPlace(const ctr_content_pad *pad, int index, struct APBoxSpot *spot)
{
	const bool seated = s_seats.count && s_seats.physical == pad->physical;
	const short *at = seated ? s_seats.seats[index].at : pad->box_pos[index];
	spot->x = at[0];
	spot->y = at[1];
	spot->z = at[2];
	spot->yaw = seated ? at[3] : pad->box_rot_y[index];
	spot->crate = seated ? s_seats.seats[index].inst : NULL;
}
