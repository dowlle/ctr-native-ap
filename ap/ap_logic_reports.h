#ifndef AP_LOGIC_REPORTS_H
#define AP_LOGIC_REPORTS_H
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
struct APLogicEvidence {
    char track[97], revision[65];
    int family, ordinal, logic, required, boost, active, speed, accel, turn;
    int racer, mode, difficulty, mask, rules, seat;
};
int AP_LogicEvidence(int location, struct APLogicEvidence *out);
void AP_LogicPickup(int location);
int AP_LogicManual(int location, int reason);
extern bool apShareLogic, apResetLogic;
void AP_LogicChange(void);
const char *AP_LogicStatus(void);
#ifdef __cplusplus
}
#endif
#endif
