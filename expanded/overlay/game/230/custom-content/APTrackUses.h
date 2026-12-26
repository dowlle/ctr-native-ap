#pragma once
#include <ap_expanded_venue.h>
#include <platform/custom-tracks/native_track_library.h>
#include <stdbool.h>

// Whether the library lets this track run all of a room's AP_XVENUE_ races on it.
static inline bool APTrackUses_Allowed(const struct NativeTrackMetadata *track, unsigned uses)
{
	return (!(uses & AP_XVENUE_RACE) || NativeTrackLibrary_AllowsDetectedMode(track, NATIVE_TRACK_DETECTED_ARCADE)) &&
	       (!(uses & AP_XVENUE_LETTERS) || NativeTrackLibrary_AllowsDetectedMode(track, NATIVE_TRACK_DETECTED_CTR)) &&
	       (!(uses & AP_XVENUE_RELIC) || NativeTrackLibrary_AllowsDetectedMode(track, NATIVE_TRACK_DETECTED_RELIC));
}
