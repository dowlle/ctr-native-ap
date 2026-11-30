#ifndef AP_LAP_UPLOAD_H
#define AP_LAP_UPLOAD_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void AP_LapUpload_Pick(void);
bool AP_LapUpload_Frame(void);
const char *AP_LapUpload_Status(void);
const char *NativeConfig_LapUploadKey(void);
bool NativeConfig_SetLapUploadKey(const char key[65]);

#ifdef __cplusplus
}
#endif
#endif
