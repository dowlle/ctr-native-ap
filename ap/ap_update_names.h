#ifndef AP_UPDATE_NAMES_H
#define AP_UPDATE_NAMES_H
/* Which release line this program updates from. The native client's names are
 * fixed here. An Expanded build must get its own from the build system: with
 * an empty repository the updater never starts, so it can never offer the
 * native client. The archive names are part of the signed manifest, so a
 * release of one program does not verify for the other. */
#ifdef CTR_EXPANDED_AP
#ifndef AP_UPDATE_REPOSITORY
#define AP_UPDATE_REPOSITORY ""
#endif
#ifndef AP_UPDATE_ARCHIVE
#define AP_UPDATE_ARCHIVE "ctr-archipelago-expanded-"
#endif
#define AP_UPDATE_EXECUTABLE "crash_team_racing_expanded"
#define AP_UPDATE_AGENT "ctr-archipelago-expanded-updater"
/* Text catalogs, presets and tools that belong to the executable's version. */
#define AP_UPDATE_RESOURCES {"resources/text/", "resources/presets/", "assets/tools/"}
#else
#define AP_UPDATE_REPOSITORY "dowlle/ctr-native-ap"
#define AP_UPDATE_ARCHIVE "ctr-archipelago-"
#define AP_UPDATE_EXECUTABLE "ctr_native_ap"
#define AP_UPDATE_AGENT "ctr-native-ap-updater"
#endif
#endif
