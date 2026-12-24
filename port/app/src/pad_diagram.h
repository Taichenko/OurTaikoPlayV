// The console with its buttons and sticks in the colour of what they strike, as the official PS Vita game shows
// its ways to play.
#ifndef OTPV_PAD_DIAGRAM_H
#define OTPV_PAD_DIAGRAM_H

#include <stdint.h>

#include "gfx.h"
#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

// In design pixels; the names of L and R stand over its corners, within this.
#define PAD_DIAGRAM_W 848.0f
#define PAD_DIAGRAM_H 428.0f
// The console's own screen, for the caller to write on.
#define PAD_DIAGRAM_SCREEN_Y 212.0f
#define PAD_DIAGRAM_SCREEN_W 392.0f
#define PAD_DIAGRAM_DON OTPV_RGB(0xFF, 0x5A, 0x22)
#define PAD_DIAGRAM_KA OTPV_RGB(0x55, 0xC4, 0xD6)

// Has the picture read ahead; each frame until it is there.
void pad_diagram_prepare(void);
// `keys` are OtpvSettings.keys. A button that strikes nothing is grey; a stick no side of which does has no arrows.
void pad_diagram_draw(float x, float y, float scale, float alpha, const int keys[KEYS]);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PAD_DIAGRAM_H
