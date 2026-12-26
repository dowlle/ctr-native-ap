// The Final Challenge against five rivals, included as text by game/PickupBots.c
// and by the Expanded host. The host has first:
//   s_apBossAdapter, s_apBossAdapterDriver
//   AP_ChaosFinalNow(), AP_ChaosFinalLineup()
static void PickupBots_UpdateBoss(struct Driver *boss);

// The chaos Final Challenge: whose turn it is, and set when this update used the
// turn: the rival fired, skipped the segment or left its use to the next rival.
// One schedule, one cooldown, five rivals taking turns.
static int s_apChaosCursor;
static int s_apChaosFired;

// The kart whose lap and checkpoints pace a chaos schedule: the final racer,
// or the first drawn rival when a stand-in for the player's own racer holds
// that seat (it is no boss).
static struct Driver *PickupBots_ChaosPace(void)
{
	struct GameTracker *gGT = sdata->gGT;
	int lineup[AP_ROSTER_CHAOS_RIVALS], seated[AP_ROSTER_CHAOS_RIVALS], i;
	struct Driver *d;

	if (!AP_ChaosFinalLineup(lineup))
		return gGT->drivers[1];
	for (i = 0; i < AP_ROSTER_CHAOS_RIVALS; i++)
		seated[i] = (int)data.characterIDs[1 + i];
	d = gGT->drivers[1 + AP_RosterChaosPaceSeat(lineup, seated)];
	return d != NULL ? d : gGT->drivers[1];
}

// The chaos Final Challenge: the schedule runs once for the whole field, and
// its next attack is fired by the next rival who can. The adapter keeps its
// timers for one driver, so while a rival's mask, invisibility or super engine
// runs, another of those three waits. Every other weapon fires on its turn.
static void PickupBots_UpdateChaos(void)
{
	struct GameTracker *gGT = sdata->gGT;
	unsigned char canFire[AP_ROSTER_CHAOS_RIVALS];
	struct Driver *rival[AP_ROSTER_CHAOS_RIVALS];
	struct Driver *armed;
	int lineup[AP_ROSTER_CHAOS_RIVALS];
	int i, owner;

	if (!AP_ChaosFinalLineup(lineup))
		return;
	for (i = 0; i < AP_ROSTER_CHAOS_RIVALS; i++)
	{
		struct Driver *d = gGT->drivers[1 + i];
		rival[i] = d;
		// A stand-in for the player's own racer is no boss and never fires.
		canFire[i] = d != NULL && !AP_RosterChaosStandIn(lineup, i, (int)data.characterIDs[1 + i]) &&
		             (d->actionsFlagSet & ACTION_BOT) != 0 &&
		             (d->botData.botFlags & BOT_FLAG_DAMAGE_ACTIVE) == 0 &&
		             (d->actionsFlagSet & ACTION_RACE_FINISHED) == 0 && d->instTntRecv == NULL &&
		             d->clockReceive == 0 && d->botData.aiPhysics.speedLinear >= 0x1f41;
	}
	owner = AP_RosterChaosOwner(s_apChaosCursor, canFire, AP_ROSTER_CHAOS_RIVALS);
	armed = s_apBossAdapterDriver;
	if (armed != NULL && !AP_BossAdapterBusy(s_apBossAdapter.maskOn, armed->invisibleTimer != 0,
	                                         armed->superEngineTimer != 0, armed->invincibleTimer != 0))
	{
		// Keeps the segment's use: only the driver binding is released.
		s_apBossAdapterDriver = NULL;
		s_apBossAdapter.armed = 0;
	}
	if (owner < 0)
		return;
	s_apChaosFired = 0;
	PickupBots_UpdateBoss(rival[owner]);
	if (s_apChaosFired)
		s_apChaosCursor = (owner + 1) % AP_ROSTER_CHAOS_RIVALS;
}
