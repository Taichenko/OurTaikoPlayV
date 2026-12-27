// PauseMenuView.cs: the drawer over the left of the play screen, with practice's setup rows and song
// options in practice. It knows its rows and the focus; what they do is the caller's (game.c).
#ifndef OTPV_PAUSE_MENU_H
#define OTPV_PAUSE_MENU_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// In the order they stand in.
typedef enum {
  PAUSE_MEASURE, PAUSE_SPEED, PAUSE_ROUTE,
  PAUSE_RESUME, PAUSE_RESTART, PAUSE_MODE,
  PAUSE_OPT_AUTO, PAUSE_OPT_SPEED, PAUSE_OPT_DISPLAY, PAUSE_OPT_INVERSE, PAUSE_OPT_RANDOM, PAUSE_OPT_NEIRO,
  PAUSE_PICTURE,
  PAUSE_BACK,
  PAUSE_ROWS
} PauseRow;

#define PAUSE_WIDTH 498.0f    // the drawer's
#define PAUSE_OPEN_SEC 0.18f  // OpenDuration
#define PAUSE_FADE_SEC 0.5f   // FadeDuration

typedef struct {
  // What the caller sets: the rows there are, and what they say.
  int practice, has_route, has_picture;
  int mode_offered;            // else the switch stands greyed
  const char* back;            // another place it leads back to than 选曲, or NULL
  const char* song;
  char value[PAUSE_ROWS][24];  // of the rows with arrows
  char detail[96];             // the line under Start
  char place[96];              // of practice: where the lane stands, which a finger drags (scrub.h)
  int route;                   // 0 to 2

  int open;                    // on the screen, until it has closed
  int closing;
  float close_sec;             // how long the shade takes to lift; the drawer is as fast as ever
  float time;                  // since it began to open or to close
  float alpha, slide;          // now
  float alpha_from, slide_from;
  int focus;                   // PauseRow
  int adjusting;               // ka changes the focused row
  float scroll, scroll_to;
  int following;               // the list follows the focus, until a drag moves it
  float ring[2];               // the focus ring's top and height in the list, which run after the row's
  int ring_placed;
  float bump_sec;              // since the ring bumped at an end of the list
  int bump;
  float clock;                 // the ring's pulse
  int pressed;                 // the finger came down on an arrow, which has acted already
  int held;                    // that arrow, while the finger stays on it: -1 or 1
  float held_sec, repeat_at;
} PauseMenu;

typedef enum {
  PAUSE_NOTHING,
  PAUSE_MOVED,     // the focus did: ka
  PAUSE_CHOSEN,    // `row` was: don
  PAUSE_STEP,      // `row`'s value is to change by `step`: ka if it does
  PAUSE_ADJUST,    // don, and the caller notes the values
  PAUSE_KEEP,      // don, they stay
  PAUSE_REVERT     // ka, and the caller puts them back
} PauseAct;
typedef struct {
  PauseAct act;
  PauseRow row;
  int step;
} PauseEvent;

void pause_menu_open(PauseMenu* m);
// Back to where it opens.
void pause_menu_focus_first(PauseMenu* m);
void pause_menu_close(PauseMenu* m, float seconds);
// Each frame. 1 in the one in which it has closed.
int pause_menu_update(PauseMenu* m, float dt_sec);
PauseEvent pause_menu_input(PauseMenu* m, uint32_t pressed);
// A finger in design pixels: where it comes down, by how much it drags the list, where it taps. The first
// touch on a row gives it the focus, the next acts; a value's arrow acts as it is pressed.
PauseEvent pause_menu_press(PauseMenu* m, int x, int y);
void pause_menu_drag(PauseMenu* m, int dy);
void pause_menu_release(PauseMenu* m);
PauseEvent pause_menu_tap(PauseMenu* m, int x, int y);
// A held arrow's next step.
PauseEvent pause_menu_repeat(PauseMenu* m, float dt_sec);
void pause_menu_draw(const PauseMenu* m);
float pause_menu_hints_end(const PauseMenu* m);  // on the drawer, of the line along its foot

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PAUSE_MENU_H
