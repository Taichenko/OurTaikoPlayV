// Written by port/tools/pad_diagram.py, with pad/pad.png: the console of pad_diagram.c, in screen pixels.
#ifndef OTPV_PAD_PARTS_H
#define OTPV_PAD_PARTS_H

#define PAD_W 448
#define PAD_H 207
// The parts in the order of OTPV_BTN_*: a part's number is its button's bit.
enum {
  PAD_PART_LEFT,
  PAD_PART_RIGHT,
  PAD_PART_UP,
  PAD_PART_DOWN,
  PAD_PART_CIRCLE,
  PAD_PART_CROSS,
  PAD_PART_SQUARE,
  PAD_PART_TRIANGLE,
  PAD_PART_L,
  PAD_PART_R,
  PAD_PART_START,
  PAD_PART_SELECT,
  PAD_PART_LEFT_STICK_LEFT,
  PAD_PART_LEFT_STICK_RIGHT,
  PAD_PART_LEFT_STICK_UP,
  PAD_PART_LEFT_STICK_DOWN,
  PAD_PART_RIGHT_STICK_LEFT,
  PAD_PART_RIGHT_STICK_RIGHT,
  PAD_PART_RIGHT_STICK_UP,
  PAD_PART_RIGHT_STICK_DOWN,
  PAD_PARTS
};

// Where it is on the sheet and how large, and where on the console.
static const struct { short sx, sy, w, h, x, y; } PAD_PLACES[PAD_PARTS] = {
  [PAD_PART_LEFT] = {0, 208, 23, 18, 25, 64},
  [PAD_PART_RIGHT] = {24, 208, 23, 18, 53, 64},
  [PAD_PART_UP] = {48, 208, 18, 23, 42, 47},
  [PAD_PART_DOWN] = {67, 208, 18, 23, 42, 75},
  [PAD_PART_CIRCLE] = {86, 208, 22, 22, 404, 62},
  [PAD_PART_CROSS] = {109, 208, 22, 22, 386, 80},
  [PAD_PART_SQUARE] = {132, 208, 22, 22, 368, 62},
  [PAD_PART_TRIANGLE] = {155, 208, 22, 22, 386, 44},
  [PAD_PART_L] = {178, 208, 72, 36, 17, 2},
  [PAD_PART_R] = {251, 208, 72, 36, 359, 2},
  [PAD_PART_LEFT_STICK_LEFT] = {324, 208, 11, 15, 34, 120},
  [PAD_PART_LEFT_STICK_RIGHT] = {336, 208, 11, 15, 70, 120},
  [PAD_PART_LEFT_STICK_UP] = {348, 208, 15, 10, 50, 104},
  [PAD_PART_LEFT_STICK_DOWN] = {364, 208, 15, 11, 50, 140},
  [PAD_PART_RIGHT_STICK_LEFT] = {380, 208, 11, 15, 367, 120},
  [PAD_PART_RIGHT_STICK_RIGHT] = {392, 208, 11, 15, 403, 120},
  [PAD_PART_RIGHT_STICK_UP] = {404, 208, 15, 10, 383, 104},
  [PAD_PART_RIGHT_STICK_DOWN] = {420, 208, 15, 11, 383, 140},
  [PAD_PART_SELECT] = {0, 245, 19, 11, 369, 159},
  [PAD_PART_START] = {20, 245, 20, 11, 392, 159},
};

#endif  // OTPV_PAD_PARTS_H
