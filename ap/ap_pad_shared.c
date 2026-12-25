// The shared checks (Hit Character, Itemsanity, the global Wumpa check) that
// still have a route behind a pad. Included by ap_hooks_pads.c and by the
// Expanded host, which bring AP_ContentCodeChecked, AP_HitEffectivePlayer,
// AP_HitEncounterPendingMask, AP_HitCustomPending and
// AP_ItemsanityPendingUseChecks.

static int AP_SharedWeaponChecks(int hitDest, int player, int itemsanity, ap_pad_shared_check *out)
{
	long itemCodes[AP_ITEMSANITY_WEAPON_COUNT * 2];
	unsigned hits = AP_HitEncounterPendingMask(hitDest, player);
	int count = itemsanity ? AP_ItemsanityPendingUseChecks(out ? itemCodes : NULL) : 0;
	if (out)
		for (int i = 0; i < count; ++i)
			out[i] = (ap_pad_shared_check){itemCodes[i], AP_PAD_SHARED_ITEMSANITY};
	if (hits)
	{
		const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
		for (int i = 0; i < CTR_CFG_HIT_CHARACTER_COUNT; ++i)
			if (hits & (1u << i))
			{
				if (out)
					out[count] = (ap_pad_shared_check){hit->locations[i], AP_PAD_SHARED_HIT};
				++count;
			}
	}
	for (int i = 0; i < ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count; ++i)
		if (AP_HitCustomPending(player, i))
		{
			if (out)
				out[count] = (ap_pad_shared_check){ctr_cfg.custom_racer_item[i], AP_PAD_SHARED_HIT};
			++count;
		}
	return count;
}

// One leg for the Checks page, or any of the legs for the pad and its activity.
// Every eligible leg uses the cup's same field and shared location codes.
int AP_ContentCupLegSharedChecks(const ctr_content_pad *pad, int leg, ap_pad_shared_check *out)
{
	if (!pad || !pad->cup || pad->physical >= AP_CONTENT_GARAGE_CUP_PAD || leg >= AP_CONTENT_CUP_LEGS)
		return 0;
	int first = leg < 0 ? 0 : leg;
	int end = leg < 0 ? AP_CONTENT_CUP_LEGS : leg + 1;
	for (int i = first; i < end; ++i)
		if (pad->legs[i].shared_weapon_route)
			return AP_SharedWeaponChecks(AP_ContentCupPadHitDestination(pad), AP_HitEffectivePlayer(pad->physical),
			                             ap_content_plan_checks()->itemsanity_cup_routes, out);
	return 0;
}

// Shared checks that still have a route in the supplied race modes, or in
// any leg of a cup. This follows the accepted plan, including crate-free tracks.
int AP_ContentPadSharedChecks(const ctr_content_pad *pad, unsigned modes, ap_pad_shared_check *out)
{
	const ctr_content_checks *fam = ap_content_plan_checks();
	const ctr_content_package *package;
	int count = 0;
	if (!pad || !pad->occupied || pad->crystal)
		return 0;
	if (pad->cup)
		return AP_ContentCupLegSharedChecks(pad, -1, out);
	modes &= ap_content_pad_plain_modes(pad);
	if (!modes)
		return 0;
	if (fam->wumpa == 1 && (pad->wumpa_modes & modes) &&
	    fam->wumpa_global > 0 && !AP_ContentCodeChecked(fam->wumpa_global))
	{
		if (out)
			out[count] = (ap_pad_shared_check){fam->wumpa_global, AP_PAD_SHARED_WUMPA};
		++count;
	}
	package = ap_content_plan_package(pad->package_index);
	// WF1b: a filled LEV with a free filled crate still routes them.
	if (package && package->weapon_crates == 0 && !pad->fill_weapon_route)
		return count;
	return count + AP_SharedWeaponChecks(ap_content_pad_host(pad), AP_HitEffectivePlayer(pad->physical),
	                                     1, out ? out + count : NULL);
}
