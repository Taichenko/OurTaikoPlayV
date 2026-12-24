// A stick as four buttons: pushed over to one side it is a press of that side, once.
#ifndef OTPV_STICK_H
#define OTPV_STICK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { int side; } Stick;  // the one it is over to, 1 to 4; 0 for none

// `x` and `y` as sceCtrl has them, 0 to 255 with 0 at the left and the top. The OTPV_BTN_LS_* held now, or for
// the right stick OTPV_BTN_RS_*: one of them or none.
uint32_t stick_held(Stick* s, int right, int x, int y);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_STICK_H
