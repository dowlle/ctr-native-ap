// Included by ArchipelagoSession.c. Which time a hosted Relic Race asks for:
// the hardest tier of this track the room still wants, as in 0.3.0
// (AP_RelicTargetInit and AP_RelicTargetAdvance in ap_hooks_ceremony.c).

bool ArchipelagoSession_RelicTimes(int level, int times[3])
{
	if (!(GAME_TRACKER->gameMode1 & RELIC_RACE)) { return false; }
	for (int tier = 0; tier < 3; ++tier)
	{
		times[tier] = ArchipelagoSession_RelicTarget(level, tier);
		if (times[tier] <= 0) { return false; }
	}
	return true;
}

// A tier the seed left out has no code and is never asked for.
static bool RelicTierWanted(const ctr_content_pad *pad, int tier)
{
	const int64_t code = pad->relic_locations[tier];
	return code > 0 && ap_net_location_exists(code) && !HostChecked(code);
}

int ArchipelagoSession_RelicGoal(int level, int elapsed)
{
	int times[3];
	if (!ArchipelagoSession_RelicTimes(level, times)) { return -1; }
	// The finish sends its checks at once, which must not move the target.
	if (s_ap.challengeFinished && s_ap.relicGrade >= 0) { return s_ap.relicGrade; }

	const ctr_content_pad *pad = ap_content_plan_pad(s_ap.attempt.physical);
	const bool held = s_ap.relicGoal.attempt == s_ap.attempt.attempt;
	if (s_ap.challengeFinished && held) { return s_ap.relicGoal.tier; }
	// Start from the top on a new attempt, until its clock runs, and when the
	// clock went back. Platinum is the reference once nothing is left.
	if (!held || elapsed <= 0 || elapsed < s_ap.relicGoal.elapsed)
	{
		int tier = 2;
		while (tier >= 0 && !RelicTierWanted(pad, tier)) { --tier; }
		s_ap.relicGoal.tier = tier >= 0 ? tier : 2;
	}
	s_ap.relicGoal.attempt = s_ap.attempt.attempt;
	s_ap.relicGoal.elapsed = elapsed;
	// Only ever down, and only to a tier that is still wanted. A penalty crate
	// can pass two times at once. A check that arrives from the server during
	// the race also gives way to the next one.
	int *goal = &s_ap.relicGoal.tier;
	for (int tier = *goal - 1; tier >= 0 && (elapsed > times[*goal] || !RelicTierWanted(pad, *goal)); --tier)
	{
		if (RelicTierWanted(pad, tier)) { *goal = tier; }
	}
	return *goal;
}
