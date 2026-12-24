// Written by port/tools/pad_diagram.py, with pad/pad.png: the console of pad_diagram.c, in screen pixels.
#ifndef OTPV_PAD_PARTS_H
#define OTPV_PAD_PARTS_H

#define PAD_W 424
#define PAD_H 214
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
  [PAD_PART_LEFT] = {0, 215, 37, 26, 19, 63},
  [PAD_PART_RIGHT] = {38, 215, 37, 26, 60, 63},
  [PAD_PART_UP] = {76, 215, 26, 37, 45, 37},
  [PAD_PART_DOWN] = {103, 215, 26, 37, 45, 78},
  [PAD_PART_CIRCLE] = {130, 215, 30, 30, 375, 61},
  [PAD_PART_CROSS] = {161, 215, 30, 30, 351, 85},
  [PAD_PART_SQUARE] = {192, 215, 30, 30, 327, 61},
  [PAD_PART_TRIANGLE] = {223, 215, 30, 30, 351, 37},
  [PAD_PART_L] = {254, 215, 70, 42, 28, 3},
  [PAD_PART_R] = {325, 215, 70, 42, 326, 3},
  [PAD_PART_LEFT_STICK_LEFT] = {396, 215, 16, 20, 41, 135},
  [PAD_PART_LEFT_STICK_RIGHT] = {0, 258, 16, 20, 91, 135},
  [PAD_PART_LEFT_STICK_UP] = {17, 258, 20, 16, 64, 112},
  [PAD_PART_LEFT_STICK_DOWN] = {38, 258, 20, 16, 64, 162},
  [PAD_PART_RIGHT_STICK_LEFT] = {59, 258, 16, 20, 317, 135},
  [PAD_PART_RIGHT_STICK_RIGHT] = {76, 258, 16, 20, 367, 135},
  [PAD_PART_RIGHT_STICK_UP] = {93, 258, 20, 16, 340, 112},
  [PAD_PART_RIGHT_STICK_DOWN] = {114, 258, 20, 16, 340, 162},
  [PAD_PART_SELECT] = {135, 258, 16, 16, 335, 173},
  [PAD_PART_START] = {152, 258, 16, 16, 357, 173},
};

#endif  // OTPV_PAD_PARTS_H
