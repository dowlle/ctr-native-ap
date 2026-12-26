// Expanded race result handlers, with only the room lookup replaced.
#include <shared/ctr_test.h>
#include <race_field_limits.h>
#include <ap_expanded_route.h>
#include <ap_expanded_venue.h>

enum { TRACK = 6, CUP = 100, FINISH = 35015005 };
static ctr_content_pad track = {
    .occupied = 1, .retail_id = TRACK, .physical = TRACK, .mode_count = 1,
    .rung_locations = {35015104, 35015105, 35015106, 35015107, FINISH},
    .trophy_location = 35011001, .ctr_location = 35012001,
};
static ctr_content_pad cup = {.occupied = 1, .physical = CUP, .cup = 1, .legs = {{.track_pad = TRACK}}};
static ctr_content_checks checks;
static int counts[15];
static int checked(int64_t code) { (void)code; return 0; }
static const ap_xroute_io io = {.counts = counts, .checked = checked};

int ap_content_plan_active(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return 1; }
uint64_t ap_content_plan_room_identity(void) { return 2; }
const ctr_content_pad *ap_content_plan_pad(int id) { return id == TRACK ? &track : id == CUP ? &cup : NULL; }
const ctr_content_checks *ap_content_plan_checks(void) { return &checks; }
const ctr_content_package *ap_content_plan_package(int index) { (void)index; abort(); }
const ctr_content_bosses *ap_content_plan_bosses(void) { abort(); }
int ap_xvenue_pad_source(const ctr_content_pad *pad, int mode) { (void)pad; (void)mode; abort(); }
const int16_t (*ap_xvenue_letter_anchors(const ctr_content_pad *pad))[4] { (void)pad; abort(); }

static ap_xroute_session Start(int physical, int mode)
{
	ap_xroute_session session = {.active = 1};
	session.current = (ap_xroute){
	    .kind = physical == CUP ? AP_XROUTE_CUP_LEG : AP_XROUTE_STANDALONE,
	    .physical = physical, .garage = -1, .mode = mode, .host_level = TRACK,
	    .room_identity = ap_content_plan_room_identity(), .plan_epoch = ap_content_plan_epoch(),
	};
	return session;
}

static void CheckFinish(int physical, int mode, int size)
{
	ap_xroute_session session = Start(physical, mode);
	const ap_xroute route = session.current;
	ap_xroute_award award;
	CTR_TEST_CHECK_EQ(ap_xroute_rungs(&session, &io, &route, size + 1, 1, &award), AP_XROUTE_E_ARG,
	                  "a place beyond the event's declared size is refused");
	CTR_TEST_CHECK_EQ(award.count, 0, "an impossible finish awards nothing");
	for (int place = RACE_FIELD_CONFIG_DEFAULT_RACERS; place <= size; ++place)
	{
		CTR_TEST_CHECK_EQ(ap_xroute_rungs(&session, &io, &route, place, 0, &award), AP_XROUTE_OK, "a live back marker is valid");
		CTR_TEST_CHECK_EQ(award.count, 0, "holding a low rank does not pay Finish");
		CTR_TEST_CHECK_EQ(ap_xroute_rungs(&session, &io, &route, place, 1, &award), AP_XROUTE_OK, "the race accepts a low finish");
		CTR_TEST_CHECK(award.count == 1 && award.codes[0] == FINISH, "only Finish is earned");
	}
}

static void CheckCTR(int size)
{
	ap_xroute_session session = Start(TRACK, AP_CONTENT_MODE_CTR);
	const ap_xroute route = session.current;
	ap_xroute_award award;
	ap_xroute_result facts = {.rank = size, .letter_mask = 7};
	CTR_TEST_CHECK_EQ(ap_xroute_finish_challenge(&session, &io, &route, route.mode, TRACK, &facts, &award), AP_XROUTE_E_ARG,
	                  "a rank outside the field is rejected without consuming the attempt");
	facts.rank = size - 1;
	CTR_TEST_CHECK_EQ(ap_xroute_finish_challenge(&session, &io, &route, route.mode, TRACK, &facts, &award), AP_XROUTE_OK,
	                  "a last-place CTR result ends the attempt");
	CTR_TEST_CHECK(!session.active && !award.count, "even all three letters earn no token on a loss");
}

int main(void)
{
	CTR_TEST_SECTION("the event owns its grid even when the track owns its checks");
	for (int size = RACE_FIELD_CONFIG_DEFAULT_RACERS; size <= RACE_FIELD_CONFIG_MAX_RACERS; ++size)
	{
		track.karts = size == RACE_FIELD_CONFIG_DEFAULT_RACERS ? 0 : size;
		track.ctr_first = 0;
		track.modes[0] = AP_CONTENT_MODE_TROPHY;
		CheckFinish(TRACK, AP_CONTENT_MODE_TROPHY, size);
		track.modes[0] = AP_CONTENT_MODE_CTR;
		track.ctr_first = 1;
		CheckFinish(TRACK, AP_CONTENT_MODE_CTR, size);
		CheckCTR(size);
		cup.karts = track.karts;
		track.karts = cup.karts ? 0 : RACE_FIELD_CONFIG_MAX_RACERS;
		CheckFinish(CUP, -1, size);
	}
	return CtrTest_Summary();
}
