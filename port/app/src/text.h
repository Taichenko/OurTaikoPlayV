// The UI's texts, drawn as upstream's TextMesh Pro does with the UI faces: character by character, each
// in its colour with, for light text, black for SkinUi.OutlineWidth of an em around it.
#ifndef OTPV_TEXT_H
#define OTPV_TEXT_H

#include <stdint.h>

// Between frames, before the first text of the next one.
void text_frame(void);
// `px` pixels to the em. The face is the text's own (ui_font_pick).
float text_width(float px, const char* utf8);
// From x on, the middle of the line (halfway between the face's ascent and descent) at cy.
void text_draw(float x, float cy, float px, uint32_t color, int outline, const char* utf8);
// The same for a text that is part of another, in that one's face.
float text_width_in(int face, float px, const char* utf8);
void text_draw_in(int face, float x, float cy, float px, uint32_t color, int outline, const char* utf8);
// Centred at (cx, cy) by its capitals (VerticalAlignmentOptions.Capline), `spacing` more between characters.
float text_spaced_width(float px, float spacing, const char* utf8);
void text_draw_spaced(float cx, float cy, float px, float spacing, uint32_t color, int outline, const char* utf8);
// How the texts after it stand: 0 as they seem to, 1 on their way somewhere, 2 growing or shrinking too.
// It saves the characters made for the very place a text first shows at, where it does not stay.
void text_moving(int how);
void text_free(void);

#endif  // OTPV_TEXT_H
