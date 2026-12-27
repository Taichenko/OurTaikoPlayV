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
void text_draw_spaced_in(int face, float x, float cy, float px, float spacing, uint32_t color, int outline, const char* utf8);
// Centred at (cx, cy) by its capitals (VerticalAlignmentOptions.Capline), `spacing` more between characters.
float text_spaced_width(float px, float spacing, const char* utf8);
void text_draw_spaced(float cx, float cy, float px, float spacing, uint32_t color, int outline, const char* utf8);
// How the texts after it stand: 0 as they seem to, 1 on their way somewhere, 2 growing or shrinking too.
// It saves the characters made for the very place a text first shows at, where it does not stay.
void text_moving(int how);
// From now on a thread makes the characters it is given time for: those of text_ahead, and the ones for the
// very place of a text that can be shown a little less sharp until then.
void text_start_thread(void);
// Whether widths can be told without waiting for the memory card, which the thread reads them from first of all.
int text_ready(int face);
// Texts drawn meanwhile are not: their characters are asked of the thread, as are text_ahead's, after all that the
// screen itself waits for. Without the thread they are drawn.
void text_only_asked(int on);
// With the thread: once a frame has spent `most` microseconds on making characters itself, further texts wait
// until the thread has made theirs, numbers after as much again.
void text_hurry(int most);
int text_missing(void);  // how many texts were drawn less than whole since this was last asked
const char* text_missed(void);  // which, with their sizes, before that is asked; on the console for OTPV_BENCH alone
// Has the characters of a text made that will be shown at this size: 1 once they are there. Without the
// thread it does nothing.
int text_ahead(float px, int outline, const char* utf8);
int text_ahead_in(int face, float px, int outline, const char* utf8);
// Single characters in colours of their own (the lyrics'). A look is the letter's colour with another
// `width` pixels about it, 0 for none, both with their alpha; it stays known.
int text_look(uint32_t inside, uint32_t edge, float width);
void text_looks_forget(void);  // none is in use any more
typedef struct {
  int face, look, moving;  // `moving`: not made for the very place
  uint32_t c;
  float px, x, base;       // pixels to the em, the origin on the screen
  float alpha, stretch;    // 1: as wide as it is
  float slant, lean;       // an italic's, to the right for each pixel up, and how far it is moved back left
  float from, to;          // only what is between them on the screen, when `to` is the larger
} TextPut;
void text_put(const TextPut* t);
void text_put_end(void);   // after the last, and before anything else is drawn
int text_put_ahead(const TextPut* t);
float text_advance(int face, uint32_t c);  // in ems
void text_free(void);

#endif  // OTPV_TEXT_H
