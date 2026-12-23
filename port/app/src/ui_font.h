// The face each text is drawn in (UiFontSet.Pick, TextScripts.Classify), for a Simplified Chinese UI.
#ifndef OTPV_UI_FONT_H
#define OTPV_UI_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Loads faces.bin (make_fonts.py): what each character is and which faces have it.
int ui_font_load_table(const char* path);
// The GFX_FONT_* face for the whole of `utf8`.
int ui_font_pick(const char* utf8);
int ui_font_has(int face, uint32_t c);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_UI_FONT_H
