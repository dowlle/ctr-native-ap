#ifndef AP_LAP_UPLOAD_H
#define AP_LAP_UPLOAD_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
extern bool apShareAI, apShareRelics;
void AP_ContributionInit(void);
void AP_ContributionReview(bool relic);
void AP_ContributionChange(bool *option, const char *alias);
void AP_ContributionTick(int idle);
const char *AP_ContributionStatus(int relic);
// The credit confirmed for automatic laps, compared with the player's name now.
// Pass "" when that name is unknown. The confirmed name itself is never returned.
enum APLapCredit { AP_LAP_CREDIT_OFF, AP_LAP_CREDIT_ANONYMOUS, AP_LAP_CREDIT_NAMED, AP_LAP_CREDIT_OLD };
enum APLapCredit AP_ContributionCredit(const char *alias);
const char *AP_ContributionLapStatus(const char *alias);
void AP_ContributeLap(const unsigned char *data, size_t size);
void AP_ContributeRelic(const char *data, size_t size);
void AP_LapUpload_Pick(void);
void AP_LapUpload_PickWithPrivacy(bool hideName);
void AP_LapUpload_AbandonSelection(void);
bool AP_LapUpload_Frame(void);
const char *AP_LapUpload_Status(void);

enum NativeLapUploadKeyStatus
{
	NATIVE_LAP_KEY_ERROR,
	NATIVE_LAP_KEY_MISSING,
	NATIVE_LAP_KEY_READY,
};
enum NativeLapUploadKeyStatus NativeLapUpload_Key(const char *candidate, char out[65]);
enum NativeLapUploadKeyStatus NativeLapUpload_LegacyKey(char out[65]);

#ifdef __cplusplus
}
#endif
#endif
