// The locations behind a content-plan pad: what its glow, colour and approach
// hints list. Included by ap_hooks_pads.c and by the Expanded host, which bring
// AP_ContentPadOpen, AP_ContentModeOpen, AP_ContentCodeChecked, AP_LocationInLogic,
// AP_PadRedrawGen, AP_SpoilerPadPreviewShown and AP_OxideOffersFinalChallenge.

// Content-plan pad enumeration. openOnly hides the checks of a mode still locked
// behind stage 2 (decision 26, review finding 11); the pad's glow asks for that,
// while the pad state and the tracker count every open location, locked or not.
static int AP_GlowPush(int *outBits, int64_t *outCodes, int count, int bit, int64_t code)
{
	outBits[count] = bit;
	if (outCodes) outCodes[count] = code;
	return count + 1;
}

// outCodes, when not NULL, gets the location code of each listed bit at the
// same index, so Pad Approach Hints (#124) can reuse the glow's locations.
static int AP_ContentPadGlowBits(int destLevelID, int *outBits, int64_t *outCodes, int cap, int openOnly)
{
		const ctr_content_pad *pad = ap_content_plan_pad(destLevelID);
        int count=0,n;
        if(!pad || !pad->occupied || !outBits || cap<=0)return 0;
        if(pad->cup) {
            // Cups (#133 PR 5): the Win, the sweep and each leg track's Cup
            // Leg Victory once, then each track's first lap, Wumpa check and
            // boxes once. A leg breaks a box only while the track's own pad
            // is open, so the glow keeps a shut pad's boxes hidden.
            int64_t codes[6]; int slots[6], k, c=ap_content_cup_codes(pad,codes,slots);
            ap_content_cup_track_check rows[AP_CONTENT_CUP_TRACK_CHECKS];
            for(k=0;k<c && count<cap;++k)
                if(!ap_net_location_checked((long)codes[k]))
                    count=AP_GlowPush(outBits,outCodes,count,
                                      slots[k]<0 ? AP_CONTENT_BIT_TROPHY+pad->physical
                                                 : AP_CONTENT_BIT_CUP+pad->physical*AP_CONTENT_CUP_STRIDE+slots[k],
                                      codes[k]);
            if (count == cap) return count;
            c=ap_content_cup_track_checks(pad,ap_content_plan_pad,rows);
            for(k=0;k<c && count<cap;++k) {
                if(ap_net_location_checked((long)rows[k].code))continue;
                if(openOnly && rows[k].box_pad>=0 && !AP_ContentPadOpen(ap_content_plan_pad(rows[k].box_pad)))continue;
                count=AP_GlowPush(outBits,outCodes,count,rows[k].bit,rows[k].code);
            }
            return count;
        }
        if(pad->crystal) {
            if(!ap_net_location_checked((long)pad->trophy_location))
                count=AP_GlowPush(outBits,outCodes,count,AP_CONTENT_BIT_TROPHY+pad->physical,pad->trophy_location);
        }
        // Track modes (#133 PR 3): every unchecked check of every mode that is
        // open now, in the pad's mode order, as the glow ruling of 2026-09-30
        // asks. A mode still locked behind stage 2 stays hidden, like a legacy
        // pad (decision 26, review finding 11).
        unsigned visibleModes = 0;
        for(n=0;!pad->crystal && n<pad->mode_count && count<cap;++n) {
            int64_t codes[3]={0,0,0};
            int k,c;
            if(openOnly && !AP_ContentModeOpen(pad,pad->modes[n]))continue;
            visibleModes |= 1u << n;
            c=ap_content_mode_codes(pad,pad->modes[n],codes);
            for(k=0;k<c && count<cap;++k) {
                if(codes[k]<=0 || ap_net_location_checked((long)codes[k]))continue;
                count=AP_GlowPush(outBits,outCodes,count,
                                  pad->modes[n]==AP_CONTENT_MODE_TROPHY ? AP_CONTENT_BIT_TROPHY+pad->physical :
                                  pad->modes[n]==AP_CONTENT_MODE_CTR ? AP_CONTENT_BIT_CTR+pad->physical :
                                  AP_CONTENT_BIT_RELIC+pad->physical*3+k,
                                  codes[k]);
            }
            // ctr_first (J11): the CTR Challenge also pays the Trophy Race
            // check, so it glows under the CTR mode, right after the CTR.
            {
                const int64_t paired=ap_content_mode_paired_trophy(pad,pad->modes[n]);
                if(paired>0 && count<cap && !ap_net_location_checked((long)paired))
                    count=AP_GlowPush(outBits,outCodes,count,AP_CONTENT_BIT_TROPHY+pad->physical,paired);
            }
        }
        // Per-track families (#133 PR 3b): podium rungs, the track's Wumpa
        // check (once, whichever modes reach it) and the letter checks; the
        // Relic Race Perfect (#133 PR 3c).
        {
            unsigned seen=0;
            for(n=0;!pad->crystal && n<pad->mode_count && count<cap;++n) {
                int64_t codes[AP_CONTENT_FAMILY_SLOTS];
                int slots[AP_CONTENT_FAMILY_SLOTS];
                int k,c;
                if (!(visibleModes & (1u << n))) continue;
                c=ap_content_mode_family_codes(pad,pad->modes[n],codes,slots);
                for(k=0;k<c && count<cap;++k) {
                    if((seen & (1u<<slots[k])) || ap_net_location_checked((long)codes[k]))continue;
                    seen|=1u<<slots[k];
                    count=AP_GlowPush(outBits,outCodes,count,
                                      AP_CONTENT_BIT_FAMILY+pad->physical*AP_CONTENT_FAMILY_STRIDE+slots[k],codes[k]);
                }
            }
        }
        // Item Box checks (#133 PR 4e): every unchecked box of the pad.
        for(n=0;!pad->crystal && n<pad->box_count && n<50 && count<cap;++n)
            if(pad->box_locations[n]>0 && !ap_net_location_checked((long)pad->box_locations[n]))
                count=AP_GlowPush(outBits,outCodes,count,AP_CONTENT_BIT_BOX+pad->physical*AP_CONTENT_BOX_STRIDE+n,
                                  pad->box_locations[n]);
        for(n=0;n<pad->crystal_count && count<cap;++n)
            if(!ap_net_location_checked((long)pad->crystal_locations[n]))
                count=AP_GlowPush(outBits,outCodes,count,60000+pad->physical*20+n,pad->crystal_locations[n]);
        return count;
}

// Only cache the visible list. Entry gates, hint sends, total counts and
// the logic classifier still run independently. Keep the matching codes
// beside each bit for the map and beam. Never store a truncated list.
static int AP_VisiblePadGlow(int physical, int *bits, int64_t *codes, int cap)
{
	struct AP_GlowList {
		unsigned revision;
		int count, bits[AP_PAD_DISPLAY_BITS_MAX];
		int64_t codes[AP_PAD_DISPLAY_BITS_MAX];
	};
	static struct AP_GlowList lists[AP_UNLOCK_PAD_COUNT];
	const int slot = AP_UnlockPadSlot(physical);
	if (slot < 0 || !bits || cap != AP_PAD_DISPLAY_BITS_MAX)
		return AP_ContentPadGlowBits(physical, bits, codes, cap, 1);
	struct AP_GlowList *list = &lists[slot];
	const unsigned revision = AP_PadRedrawGen();
	if (list->revision != revision)
	{
		list->count = AP_ContentPadGlowBits(physical, list->bits, list->codes, cap, 1);
		list->revision = revision;
	}
	memcpy(bits, list->bits, list->count * sizeof *bits);
	if (codes) memcpy(codes, list->codes, list->count * sizeof *codes);
	return list->count;
}

// The reward group of a content-plan bit, or -1 for any other bit.
static int AP_ContentGlowGroup(int globalBit)
{
    int contentPad,contentMode,contentTier;
    if(globalBit>=60000 && globalBit<62100)return 2; // a crystal of an arena
    // Content-plan pads: Trophy rides the race slot, the relic tiers the
    // relic slot, CTR and a Crystal Challenge the token slot.
    if(ap_content_bit_decode(globalBit,&contentPad,&contentMode,&contentTier)) {
        const ctr_content_pad *p=ap_content_plan_pad(contentPad);
        if(p && p->crystal)return 2;
        return contentMode==AP_CONTENT_MODE_RELIC ? 1 : contentMode==AP_CONTENT_MODE_CTR ? 2 : 0;
    }
    // Rungs and Wumpa ride the race slot, letters the token slot, as on
    // retail pads (ruling 2026-09-30); the perfect rides the relic slot.
    if(ap_content_family_bit_decode(globalBit,&contentPad,&contentTier))
        return ap_content_family_reward_group(contentTier);
    // Item Box checks (#133 PR 4e) ride the race slot, and so do a cup's
    // sweep, Cup Leg Victory (#133 PR 5) and first lap checks.
    if(ap_content_box_bit_decode(globalBit,&contentPad,&contentTier))
        return 0;
    if(ap_content_cup_bit_decode(globalBit,&contentPad,&contentTier))
        return 0;
    if(ap_content_cup_lap_bit_decode(globalBit,&contentPad,&contentTier))
        return 0;
    if(ap_content_cup_wumpa_bit_decode(globalBit,&contentPad,&contentTier))
        return 0;
    if(ap_content_cup_rung_bit_decode(globalBit,&contentPad,&contentTier))
        return 0;
    return -1;
}

// Leave room for the glow list and a full pickup row for every cup leg.
#define AP_APPROACH_HINT_CODES_MAX (AP_PAD_DISPLAY_BITS_MAX + AP_CONTENT_CUP_LEGS * \
    sizeof(((ctr_content_sanity *)0)->locations) / sizeof(int64_t))

// Whether an item brings the pad previews.
static int AP_PadPreviewIsItem(void)
{
	const ctr_content_reveal *reveal = ap_content_plan_reveal();
	return reveal->present ? reveal->pads == AP_REVEAL_AFTER_UNLOCK : ctr_cfg.spoiler_items;
}

static int AP_ApproachHintsReady(void)
{
	return ctr_cfg_active() && ctr_cfg.pad_approach_hints && ap_net_pad_hints_ready() &&
	       !AP_HintFilter_PadWaits(ctr_cfg.pad_hints_wait_for_spoiler, AP_PadPreviewIsItem(),
	                               AP_SpoilerPadPreviewShown());
}

static int AP_ApproachAppendPickups(int64_t *out, const ctr_content_sanity *row)
{
	size_t family, ordinal;
	int count = 0;
	if (!row) return 0;
	for (family = 0; family < sizeof row->locations / sizeof row->locations[0]; ++family)
		for (ordinal = 0; ordinal < sizeof row->locations[family] / sizeof row->locations[family][0]; ++ordinal)
			if (row->locations[family][ordinal] > 0)
				out[count++] = row->locations[family][ordinal];
	return count;
}

static void AP_ApproachSendHints(int source, int64_t *codes, int count)
{
	int i, eligible = 0;
	for (i = 0; i < count; ++i)
	{
		unsigned flags = 0;
		int known;
		if (codes[i] <= 0 || AP_ContentCodeChecked(codes[i])) continue;
#ifdef CTR_EXPANDED_AP
		if (APHidden_Check(source, codes[i])) continue; // a hint would name the hidden track
#endif
		known = ap_net_scout_known(codes[i], NULL, NULL, &flags);
		// An unknown or filtered scout stays eligible for a later frame.
		if (AP_HintFilter_Progression(ctr_cfg.pad_hints_progression_only, known, flags) != AP_HINT_KEEP) continue;
		if (AP_LocationInLogic(codes[i])) codes[eligible++] = codes[i];
	}
	if (eligible > 0) ap_net_pad_approach_hint(source, codes, eligible);
}

// Called while the pad name is drawn. Pickups supplement its glow codes.
void AP_PadApproachHints(int levelID)
{
	int bits[AP_PAD_DISPLAY_BITS_MAX];
	int64_t codes[AP_APPROACH_HINT_CODES_MAX];
	const ctr_content_pad *pad;
	int n, i, contentReady = 1;
	if (!AP_ApproachHintsReady()) return;
	pad = ap_content_plan_active() ? ap_content_plan_pad(levelID) : NULL;
#ifdef CTR_CUSTOM_TRACKS
	contentReady = AP_ContentPadReady(levelID);
#endif
	if (!AP_PadHint_Eligible(ctr_cfg.pad_approach_hints, 1, ap_content_plan_active(), pad && pad->occupied,
	                         contentReady, pad && AP_ContentPadOpen(pad)))
		return;
	n = AP_ContentPadGlowBits(levelID, bits, codes, AP_PAD_DISPLAY_BITS_MAX, 1);
	if (pad->cup)
	{
		// A leg can earn pickups while the same track's standalone pad is shut.
		for (i = 0; i < AP_CONTENT_CUP_LEGS; ++i)
			n += AP_ApproachAppendPickups(codes + n, ap_content_plan_sanity(pad->legs[i].track_id));
	}
	else if (!pad->crystal &&
	         (AP_ContentModeOpen(pad, AP_CONTENT_MODE_TROPHY) ||
	          AP_ContentModeOpen(pad, AP_CONTENT_MODE_CTR)))
	{
		// A pickup can be globally in logic through a cup or boss race even
		// while the standalone pad offers only its Relic Race.
		for (i = 0; i < 3; ++i)
			n += ap_content_plan_sanity_pad(levelID, i, codes + n, AP_APPROACH_HINT_CODES_MAX - n);
	}
	AP_ApproachSendHints(levelID, codes, n);
}

// Called from the open garage's title draw. Oxide uses the same encounter
// selector as race entry. The four ordinary garages may hold a boss cup.
void AP_BossGarageApproachHints(int hubID)
{
	int64_t codes[AP_APPROACH_HINT_CODES_MAX];
	const ctr_content_bosses *bosses;
	int garage, boss, n = 0;
	if (hubID < 0 || hubID > 4 || !AP_ApproachHintsReady() || !ap_content_plan_active()) return;
	bosses = ap_content_plan_bosses();
	if (!bosses->present) return;
	garage = hubID ? hubID - 1 : 4;
	boss = hubID ? garage : 4 + AP_OxideOffersFinalChallenge();
	codes[n++] = AP_BOSS_WON_LOCATION_CODE(boss);
	// As in AP_NotifyGoal, an optional first challenge also pays on a final win.
	if (boss == 5 && bosses->oxide_goal == 2 && bosses->oxide_1_optional)
		codes[n++] = AP_BOSS_WON_LOCATION_CODE(4);
	if (garage < 4 && bosses->cup[garage])
	{
		const ctr_content_pad *cup = ap_content_plan_pad(AP_CONTENT_GARAGE_CUP_PAD + garage);
		int i;
		if (!cup) return;
		for (i = 0; i < AP_CONTENT_CUP_LEGS; ++i)
		{
			const ctr_content_leg *leg = &cup->legs[i];
			codes[n++] = leg->lap;
			codes[n++] = leg->wumpa;
			n += AP_ApproachAppendPickups(codes + n, ap_content_plan_sanity(leg->track_id));
		}
	}
	else
	{
		codes[n++] = bosses->lap[boss];
		codes[n++] = bosses->wumpa[boss];
		n += AP_ApproachAppendPickups(codes + n, ap_content_plan_sanity_boss(boss));
	}
	AP_ApproachSendHints(AP_CONTENT_GARAGE_CUP_PAD + garage, codes, n);
}
