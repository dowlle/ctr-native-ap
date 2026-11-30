#ifndef AP_LAP_UPLOAD_H
#define AP_LAP_UPLOAD_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void AP_LapUpload_Pick(void);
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

#ifdef __cplusplus
}
#endif
#endif
