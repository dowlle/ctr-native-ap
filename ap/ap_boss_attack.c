// The boss adapter: how a boss fires, keeps and ends the advanced weapons.
// Included as text by game/PickupBots.c and by the Expanded host, after the
// state it works on:
//   s_apBossAdapter, s_apBossAdapterDriver, s_apChaosFired
//   PickupBots_GetInitialBossMeta(), PickupBots_ChaosPace()
//   AP_ChaosFinalNow(), AP_BossFinalComposedNow(), PICKUPBOTS_ITEM_NONE

// ── J03 boss adapter: the advanced families (decision 6, Wayfinder D2) ──────
// Bots never run VehPhysProc, so the timers it keeps for a human (mask flag,
// invisibility, super engine) are kept here for the one driver the adapter
// armed. The decisions are ap/ap_boss_adapter.h.

// The schedule row the boss is on and the last real row, from the live table.
static void PickupBots_AdapterSegment(struct MetaDataBOSS *bossMeta, int *segment, int *lastSegment)
{
	struct MetaDataBOSS *base = PickupBots_GetInitialBossMeta();
	int i;

	*segment = 0;
	*lastSegment = 0;
	if (base == NULL)
		return;
	for (i = 0; i < 16 && base[i].throwFlag != 0; i++)
		*lastSegment = i;
	if (bossMeta >= base && bossMeta - base < 16)
		*segment = (int)(bossMeta - base);
}

// Is a mask (Aku or Uka) attached to the driver and alive?
static int PickupBots_AdapterMaskAlive(struct Driver *d)
{
	struct Thread *t;

	if (d->instSelf == NULL || d->instSelf->thread == NULL)
		return 0;
	for (t = d->instSelf->thread->childThread; t != NULL; t = t->siblingThread)
		if (((u32)(t->modelIndex - STATIC_AKUAKU) < 2) && (t->flags & THREAD_FLAG_DEAD) == 0)
			return 1;
	return 0;
}

static struct MaskHeadWeapon *PickupBots_AdapterMaskObject(struct Driver *d)
{
	struct Thread *t;

	if (d->instSelf == NULL || d->instSelf->thread == NULL)
		return NULL;
	for (t = d->instSelf->thread->childThread; t != NULL; t = t->siblingThread)
		if (((u32)(t->modelIndex - STATIC_AKUAKU) < 2) && (t->flags & THREAD_FLAG_DEAD) == 0)
			return (struct MaskHeadWeapon *)t->object;
	return NULL;
}

static void PickupBots_AdapterEndInvisibility(struct Driver *d)
{
	if (d->invisibleTimer == 0)
		return;
	d->invisibleTimer = 0;
	d->instSelf->flags = d->instFlagsBackup;
	d->instSelf->alphaScale = 0;
	OtherFX_Play(0x62, 1);
}

// End every self-state of the armed driver: finish, race over, race exit.
// A held shield is popped here too: its own thread only pops it once its
// driver finishes, and the race can end while the boss is still driving
// (review round 1). A reload frees it with the level.
static void PickupBots_AdapterEndAll(struct Driver *d)
{
	struct MaskHeadWeapon *mask;

	if (d->instBubbleHold != NULL && d->instBubbleHold->thread != NULL)
	{
		struct Shield *shield = (struct Shield *)d->instBubbleHold->thread->object;
		if (shield != NULL)
			shield->flags |= 1; // the retail pop VehPickState uses
		d->instBubbleHold = NULL;
	}

	PickupBots_AdapterEndInvisibility(d);
	d->superEngineTimer = 0;
	s_apBossAdapter.superMs = 0;
	if (s_apBossAdapter.maskOn)
	{
		mask = PickupBots_AdapterMaskObject(d);
		if (mask != NULL)
			mask->duration = 0; // RB_MaskWeapon_ThTick fades it away
		d->actionsFlagSet &= ~ACTION_MASK_WEAPON;
		s_apBossAdapter.maskOn = 0;
	}
	d->invincibleTimer = 0;
}

// Fire one advanced segment (called with the boss's cooldown already reset).
static void PickupBots_FireAdvanced(struct Driver *boss, struct Driver *player, struct MetaDataBOSS *bossMeta)
{
	struct GameTracker *gGT = sdata->gGT;
	AP_BossAdapterFacts f;
	int decision;
	u8 oldWumpa;

	PickupBots_AdapterSegment(bossMeta, &f.segment, &f.lastSegment);
	f.weapon = bossMeta->weaponType;
	// A segment's one use belongs to the schedule: in a chaos race its lap is
	// the pacing kart's, not the lap of whichever rival has the turn.
	f.lap = AP_ChaosFinalNow() ? PickupBots_ChaosPace()->lapIndex : boss->lapIndex;
	f.numLaps = (s8)gGT->numLaps;
	AP_BossAdapterEnter(&s_apBossAdapter, f.lap, f.segment);
	if (s_apBossAdapter.used)
		return;
	// Only one driver is armed per race. In a chaos race that holds for the
	// weapons that need the timers: the attack waits for them to run out.
	if (s_apBossAdapterDriver != NULL && s_apBossAdapterDriver != boss &&
	    (!AP_ChaosFinalNow() || AP_BossAdapterNeedsTimers(bossMeta->weaponType)))
		return;
	f.bossRank = boss->driverRank;
	f.playerRank = player->driverRank;
	f.playerClocked = player->clockReceive != 0;
	f.warpOrbInPlay = (gGT->gameMode1 & WARPBALL_HELD) != 0;
	f.shieldHeld = boss->instBubbleHold != NULL;
	f.maskActive = s_apBossAdapter.maskOn && PickupBots_AdapterMaskAlive(boss);
	f.invisible = boss->invisibleTimer != 0;
	f.superEngine = boss->superEngineTimer != 0;
	f.superAllowed = AP_BossFinalComposedNow();
	decision = AP_BossAdapterDecide(&s_apBossAdapter, &f);
	AP_BossAdapterCommit(&s_apBossAdapter, &f, decision);
	s_apChaosFired = 1;
	if (decision != AP_BA_FIRE)
		return;
	if (!AP_ChaosFinalNow() || AP_BossAdapterNeedsTimers(f.weapon))
		s_apBossAdapterDriver = boss;

	// The juice bit picks the retail juiced duration (invisibility only).
	oldWumpa = boss->numWumpas;
	boss->numWumpas = ((bossMeta->juiceFlag & BOSS_WEAPON_JUICED) != 0) ? 10 : 0;
	boss->heldItemID = (u8)f.weapon;

	switch (f.weapon)
	{
	case AP_BA_MASK:
	{
		// Retail MaskUseWeapon picks Aku or Uka from the racer's side and is
		// silent for a bot; its activation sound is the telegraph here.
		int goodGuy = VehPickupItem_MaskBoolGoodGuy(boss);
		OtherFX_Play((STATIC_UKAUKA - goodGuy) + 0x1A, 1);
		VehPickupItem_ShootNow(boss, f.weapon, 0);
		if (PickupBots_AdapterMaskAlive(boss))
			boss->actionsFlagSet |= ACTION_MASK_WEAPON;
		else
			s_apBossAdapter.maskOn = 0; // pool full: no mask, nothing to keep
		break;
	}
	default:
		// turbo, shield, clock, warp orb, invisibility, super engine: the retail
		// item with its own retail cue (fire, bubble, clock, orb, fade sound);
		// decision 6 asks no extra warning for the clock.
		VehPickupItem_ShootNow(boss, f.weapon, 0);
		break;
	}

	boss->heldItemID = PICKUPBOTS_ITEM_NONE;
	boss->numWumpas = oldWumpa;
}

// Every unpaused race frame: keep and expire the armed driver's self-states.
static void PickupBots_AdapterTick(void)
{
	struct GameTracker *gGT = sdata->gGT;
	struct Driver *d = s_apBossAdapterDriver;
	int ms, rule, timer;
	int live = 0, i;

	// A chaos rival's shield has no armed driver behind it. Its thread pops it
	// at that rival's finish, and the race can end first.
	if ((gGT->gameMode1 & END_OF_RACE) != 0 && AP_ChaosFinalNow())
	{
		for (i = 1; i <= AP_ROSTER_CHAOS_RIVALS; i++)
		{
			struct Driver *rival = gGT->drivers[i];
			if (rival != NULL && rival->instBubbleHold != NULL && rival->instBubbleHold->thread != NULL)
			{
				((struct Shield *)rival->instBubbleHold->thread->object)->flags |= 1;
				rival->instBubbleHold = NULL;
			}
		}
	}

	if (!s_apBossAdapter.armed || d == NULL)
		return;
	for (i = 0; i < 8; i++)
		if (gGT->drivers[i] == d)
			live = 1;
	if (!live || d->instSelf == NULL)
	{
		// The driver left the race (exit or reload): nothing to restore.
		AP_BossAdapterReset(&s_apBossAdapter);
		s_apBossAdapterDriver = NULL;
		return;
	}
	ms = gGT->elapsedTimeMS;
	rule = AP_BossAdapterEndRule((d->actionsFlagSet & ACTION_RACE_FINISHED) != 0,
	                             (gGT->gameMode1 & END_OF_RACE) != 0,
	                             (d->botData.botFlags & BOT_FLAG_DAMAGE_ACTIVE) != 0);
	if (rule == AP_BA_END_ALL)
	{
		PickupBots_AdapterEndAll(d);
		return;
	}
	if (rule == AP_BA_END_INVISIBILITY)
		PickupBots_AdapterEndInvisibility(d);

	// Invisibility: retail countdown and restore (VehPhysProc for a human).
	if (d->invisibleTimer != 0)
	{
		timer = d->invisibleTimer;
		if (AP_BossAdapterCountdown(&timer, ms))
		{
			d->invisibleTimer = 1;
			PickupBots_AdapterEndInvisibility(d);
		}
		else
			d->invisibleTimer = timer;
	}

	// Super engine: retail 0.12 s reserves top-up while the timer runs.
	if (d->superEngineTimer != 0)
	{
		timer = d->superEngineTimer;
		AP_BossAdapterCountdown(&timer, ms);
		d->superEngineTimer = (s16)timer;
		if (d->superEngineTimer != 0 && d->botData.aiPhysics.speedLinear > 0)
			VehFire_Increment(d, 120, (TURBO_PAD | SUPER_ENGINE), 0x80);
	}

	// Mask: invincible (PickupBots_AdapterProtect), damages on contact
	// (ACTION_MASK_WEAPON, VehPhysCrash_Attack) and faster (single turbo
	// reserves while it lasts). The mask thread owns the retail duration.
	if (s_apBossAdapter.maskOn)
	{
		if (PickupBots_AdapterMaskAlive(d))
		{
			d->actionsFlagSet |= ACTION_MASK_WEAPON;
			if (d->reserves < 0x40)
				VehFire_Increment(d, 0x78, 1, 0x80);
		}
		else
		{
			d->actionsFlagSet &= ~ACTION_MASK_WEAPON;
			s_apBossAdapter.maskOn = 0;
		}
	}

	// Shield pop invincibility (retail VehPickState sets 0x2a0 ms).
	if (d->invincibleTimer != 0)
	{
		timer = d->invincibleTimer;
		AP_BossAdapterCountdown(&timer, ms);
		d->invincibleTimer = timer;
	}
}

// RB_Hazard_HurtDriver, bot branch: retail VehPickState protection for the
// armed driver only. Returns 1 when the hit is absorbed (no damage, no Hit
// check, no DeathLink).
int PickupBots_AdapterProtect(struct Driver *victim)
{
	// A chaos rival's shield needs no timer, so it may sit on any rival. It
	// pops as usual, with no pop invincibility: that timer is the armed
	// driver's alone.
	if (victim != NULL && victim != s_apBossAdapterDriver && (victim->actionsFlagSet & ACTION_BOT) != 0 &&
	    victim->instBubbleHold != NULL && victim->kartState != KS_MASK_GRABBED && AP_ChaosFinalNow())
	{
		struct Shield *shieldObj = victim->instBubbleHold->thread->object;
		shieldObj->flags |= 1;
		victim->instBubbleHold = NULL;
		Voiceline_RequestPlay(2, data.characterIDs[victim->driverID], 0x10);
		return 1;
	}
	if (!s_apBossAdapter.armed || victim == NULL || victim != s_apBossAdapterDriver)
		return 0;
	if (victim->kartState == KS_MASK_GRABBED)
		return 0;
	if ((s_apBossAdapter.maskOn && (victim->actionsFlagSet & ACTION_MASK_WEAPON) != 0) || victim->invincibleTimer != 0)
	{
		Voiceline_RequestPlay(2, data.characterIDs[victim->driverID], 0x10);
		return 1;
	}
	if (victim->instBubbleHold != NULL)
	{
		struct Shield *shieldObj = victim->instBubbleHold->thread->object;
		shieldObj->flags |= 1;
		victim->invincibleTimer = 0x2a0;
		victim->instBubbleHold = NULL;
		Voiceline_RequestPlay(2, data.characterIDs[victim->driverID], 0x10);
		return 1;
	}
	return 0;
}
