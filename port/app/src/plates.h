// Upstream's plates and the focus that goes between them (PlateUi.cs): what the rooms, remote two-player play and the
// world mode are pressed with. In 1920x1080 design pixels like draw.h, everything placed by its centre.
//
// A screen says every frame what can be pressed, and draws the same afterwards:
//   update:  plates_begin(&ui); plates_text_button(&ui, "leave", ...); ... plates_settle(&ui, "room/lobby", "start");
//            const PlateAct act = plates_input(&ui, pressed);  or plates_tap(&ui, x, y)
//            if (act == PLATE_PRESSED && !strcmp(plates_focused(&ui), "leave")) ...
//   render:  what is under them, then plates_draw(&ui)
#ifndef OTPV_PLATES_H
#define OTPV_PLATES_H

#include "gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

// PlateUi.cs:27-30
#define PLATE_INK OTPV_RGB(26, 20, 41)
#define PLATE_ORANGE OTPV_RGB(255, 158, 51)
#define PLATE_TEAL OTPV_RGB(77, 209, 189)
#define PLATE_VIOLET OTPV_RGB(189, 153, 245)
#define PLATE_SLATE OTPV_RGB(184, 199, 224)
#define PLATE_ROSE OTPV_RGB(255, 133, 128)
#define PLATE_PAPER OTPV_RGB(255, 250, 237)
#define PLATE_DIM OTPV_RGB(140, 140, 153)
#define PLATE_GOLD OTPV_RGB(255, 230, 128)
#define PLATE_HIGHLIGHT OTPV_RGBA(255, 230, 115, 230)

#define PLATES_MAX 32
#define PLATE_KEY_BYTES 80  // "kick:" and an account's id
typedef struct {
  char key[PLATE_KEY_BYTES];
  float x, y, w, h;
  uint32_t color;
  int enabled;  // one that is not is drawn dim, and neither the focus nor a finger finds it
  int part;     // of something larger, which draws it: plates_draw leaves it out
  float size;
  char text[128];
} Plate;

typedef struct {
  Plate plates[PLATES_MAX];
  int count;
  int focus;  // of `plates`; -1 without any that can be pressed
  int hides_focus;  // while the keys do something else and only fingers count (MarksFocus)
  int moved;        // by the player, since `context` began
  int by_place;     // the four keys go to what stands there, and stop at the edge; else as plates_move has it
  float column;     // by_place: where up and down keep to
  int keeps_column;
  uint32_t held;    // plates_hold: the key that goes on while it is down, 0 for none
  float next_in;    // likewise: when it steps again
  char focus_key[PLATE_KEY_BYTES], context[PLATE_KEY_BYTES];
} Plates;

void plates_begin(Plates* ui);
// Returns where it is in `plates`, -1 when there are too many. Whoever places one without a text draws it, with
// plates_draw_one, and what is on it.
int plates_button(Plates* ui, const char* key, float w, float h, float x, float y, uint32_t color, int enabled);
int plates_text_button(Plates* ui, const char* key, float w, float h, float x, float y, uint32_t color, const char* text, float size, int enabled);
// After the last: the focus stays where the player has moved it to within this `context` (what the screen shows and in
// which state); until then it is on `preferred`.
void plates_settle(Plates* ui, const char* context, const char* preferred);
const char* plates_focused(const Plates* ui);  // its key, "" without one
int plates_find(const Plates* ui, const char* key);  // -1: there is none

int plates_move(Plates* ui, int delta);         // in the order they were placed, round the ends; 0 when it cannot
int plates_move_row(Plates* ui, int direction);  // to the nearest row above (-1) or below (1), and the nearest in it
int plates_move_beside(Plates* ui, int direction);  // to the next one to the left (-1) or right (1) in the same row
int plates_focus(Plates* ui, const char* key);

// PLATE_MOVED sounds as a ka, PLATE_PRESSED and PLATE_BACK as upstream's screens have them: a don, a ka.
typedef enum { PLATE_NOTHING, PLATE_MOVED, PLATE_PRESSED, PLATE_BACK } PlateAct;
PlateAct plates_input(Plates* ui, uint32_t pressed);  // OTPV_BTN_*
// A held arrow goes on stepping as it does on ghost mode's lists: `pressed`, with the step that is due.
uint32_t plates_hold(Plates* ui, uint32_t pressed, uint32_t held, float dt_sec);
PlateAct plates_tap(Plates* ui, int x, int y);        // focuses and presses what is there

void plates_draw(const Plates* ui);  // those that are no `part`
void plates_draw_one(const Plates* ui, int plate);

// ---- what stands on a screen besides them ----
void plate_panel(float x, float y, float w, float h, uint32_t tint);  // the dark sheet, WHITE as it is
void plate_plate(float x, float y, float w, float h, uint32_t color);
void plate_inset(float x, float y, float w, float h, uint32_t color);
void plate_icon(const char* rel, float x, float y, float w, float h);
// One line, drawn smaller when it is wider than `max_w` (0: any width). `dark`: in ink, else white with black around it.
// `align`: -1 from x on, 0 about x, 1 up to x.
void plate_label(const char* text, float size, float x, float y, float max_w, int dark, int align);
void plate_label_in(const char* text, float size, float x, float y, float max_w, uint32_t color, int outline, int align);
// Whether such a text can be shown whole; until then its characters are being made. For one that nobody could know of
// before, so that its plate comes with it.
int plate_label_ready(const char* text, float size, float max_w, int outline);
int plates_ready(const Plates* ui);  // of all their own texts
int plate_avatar_ready(const char* name, float size);  // the letter's
int plate_level_ready(int level, float height);        // plate_course's
// The account picture in the file `picture` as a disc; before it is there, and without one, the colour of the player's
// place in the room and the first letter of the name.
void plate_avatar(int slot, const char* name, const char* picture, float size, float x, float y);
const char* plate_name(const char* name);  // "玩家" for an empty one
uint32_t plate_slot_color(int slot);
// `course` 0-4, Easy to Ura, with its stars (0: none are told); -1, none chosen yet, is a grey plate.
void plate_course(int course, int level, float height, float x, float y);

// One of a menu's boards, 520 x 340 (PlateUi.Board): placed, and drawn with an icon, a title and two lines.
int plates_board(Plates* ui, const char* key, float x, float y, uint32_t color, int enabled);
int plates_board_ready(const char* title, const char* info0, const char* info1);
void plates_draw_board(const Plates* ui, const char* key, const char* icon, const char* title, const char* info0, const char* info1);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PLATES_H
