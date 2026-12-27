// What the console's buttons do on the screen at hand: a picture of each with a word beside it, in place of
// the drum that upstream's ControlGuide and CourseGuideView strike.
#ifndef OTPV_HINTS_H
#define OTPV_HINTS_H

#include "game.h"
#include "hint_cells.h"

typedef struct {
  HintIcon icon, also;  // `also` does the same, or the opposite: a stick, and L and R
  const char* text;
  float room;  // as wide as the text at least, where another may take its place
} Hint;
#define HINTS_MAX 6

// Which buttons do something now, as update_entry and select_input (game.c) have them. Returns how many.
int hints_entry(const OtpvGame* g, Hint out[HINTS_MAX]);
int hints_wheel(const OtpvGame* g, Hint out[HINTS_MAX]);
int hints_courses(const OtpvGame* g, Hint out[HINTS_MAX]);  // the course panel, and PlayOptions' over it

// The strip along the bottom of the screen, with them on it. It is there without any as well.
void hints_bar(const Hint* hints, int n, float bar, float alpha);  // `alpha`: what is on it
int hints_bar_covers(int y);  // of the design's 1080
// The same in a line about (cx, cy), without the plate.
int hint_ready(const char* text);  // plate_label_ready of one of their words
void hints_ahead(void);            // of all that song select has
float hints_width(const Hint* hints, int n);
void hints_line(const Hint* hints, int n, float cx, float cy, uint32_t ink, float alpha);
float hint_icon_width(HintIcon icon);
void hint_icon(HintIcon icon, float cx, float cy, float alpha);
// One line about (cx, cy) that begins with a button.
void hint_text(HintIcon icon, float cx, float cy, float size, uint32_t color, int outline, const char* s);

#endif  // OTPV_HINTS_H
