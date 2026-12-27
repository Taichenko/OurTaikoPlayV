// Song select's wheel: SongSelectManager's boards, focus and folders, and SongSelectScene's motion
// of them. Times are milliseconds on the scene's own clock, lengths 1920x1080 design pixels.
#ifndef OTPV_WHEEL_H
#define OTPV_WHEEL_H

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { WHEEL_SONG, WHEEL_FOLDER, WHEEL_BACK, WHEEL_RANDOM, WHEEL_SEARCH } WheelKind;

typedef struct {
  int kind;
  int song;     // WHEEL_SONG: index into the library
  int folder;   // the folder of a folder board, the one a back board closes (-1: the root's), the
                // source a search board searches (-1: all), or the one a song or random board lists in
  int ordinal;  // back and random boards repeat through a folder
  int genre;    // the board's colour and the backdrop
  // Its slide, select_on / select_off and fade; a start below 0 is not running.
  double position, move_from, move_to, move_start, move_ms;
  double cross, cross_from, cross_to;
  double open_start, close_start, hold;
  double fade_start, fade_from, fade_to;
  int born;     // Wheel.change when it came on
  // This frame (wheel_update, the boards of `near` only): the clip's frame (-1 closed), how far
  // open, the middle and alpha.
  double frame, open, x, y, alpha;
} WheelBoard;

// Every song with folders, their back boards and random boards.
#define WHEEL_MAX_SONGS 5400
#define WHEEL_MAX (WHEEL_MAX_SONGS + OTPV_MAX_FOLDERS + 2 * (WHEEL_MAX_SONGS / 7 + 2))
// The boards this many rows from the focus are worked out each frame. The screen has eight, a skip
// moves seven; a board further off only has its place worked out when the wheel is next laid out.
#define WHEEL_NEAR 24
#define WHEEL_DEPTH 10

typedef struct {
  const OtpvSongEntry* songs;
  const OtpvFolder* folders;
  int folder_count;
  int first_folder;                   // those before it are not offered: a room's songs are the servers'

  WheelBoard boards[WHEEL_MAX];
  int count, focused;
  int open[WHEEL_DEPTH], open_count;  // the open folders from the outermost in
  int open_index[OTPV_MAX_FOLDERS];   // where the focus was when each last closed
  int reopen;                         // the innermost folder left open, -1 for none
  int totals[OTPV_MAX_FOLDERS];       // the songs in each and in the folders inside it
  int searching;                      // the folders are a search's results
  int change;                         // counts the folders opened and closed

  int near_rows[2 * WHEEL_NEAR + 1], near_count;  // in the wheel's order
  double updated_at;
  double closing_until;               // a board may be closing anywhere on the wheel until then

  // WheelMomentum, in rows; the finger moving up is ahead.
  struct {
    int layout;               // the swipe lays the boards out
    double started_at;
    int dragging, holding;
    double offset, velocity, carry, travel, ticked_at;
    struct { double time, travel; } samples[32];
    int sample_count;
  } swipe;
  double reserve_from, reserve_to, reserve_at;  // the room the focused board keeps for itself

  int choosing;         // the course panel is up: the focused board is hidden
  double chosen_at;
  int genre, previous_genre;
  int shown;            // song select has a backdrop up: another wheel's fades in over it
  double genre_at, scrolled_at;
} Wheel;

// Entry: the next song select starts with every folder closed. `folders` list their songs, a source
// before the folders inside it.
void wheel_reset(Wheel* w, const OtpvSongEntry* songs, const OtpvFolder* folders, int folder_count);
// Other folders over the same songs, everything closed: a search's results, or the library again.
void wheel_show(Wheel* w, const OtpvFolder* folders, int folder_count, int searching);
// SongSelectManager.BuildSearchWheel: a single source is open on its first board.
void wheel_load_search(Wheel* w, double now);
// The focus onto the search board of `folder` (-1: the root's), as after a search.
void wheel_focus_search(Wheel* w, int folder, double now);
// More songs and folders came after the ones there are: the wheel stays where it is.
void wheel_extend(Wheel* w, const OtpvSongEntry* songs, const OtpvFolder* folders, int folder_count, double now);
// A room's round (SongSelectManager.Multi): boards of songs and nothing else, the first in focus; -1 is one that names none,
// a random board. Each `ordinal` is its place. The folders come back with the next wheel_load.
void wheel_show_songs(Wheel* w, const int* songs, int count, double now);
void wheel_reveal(Wheel* w, int song, double now);  // the focused board becomes that song's
// A new song select: coming back from `song` (-1 for none) in a folder reopens that folder on it.
void wheel_load(Wheel* w, int song, double now);

const WheelBoard* wheel_focus(const Wheel* w);
int wheel_scrolling(const Wheel* w, double now);  // still sliding from the last move
void wheel_navigate(Wheel* w, int delta, double now);
// SongSelectManager.SkipBoards that way (-1 or 1). Upstream takes them round a smaller wheel too, where 7 of 8
// boards end one behind the start, and 7 of 7 on it; here never more than what lies on that side of the focus.
#define WHEEL_SKIP 7
void wheel_skip(Wheel* w, int direction, double now);
void wheel_open_folder(Wheel* w, double now);     // the focused one
void wheel_close_folder(Wheel* w, double now);    // the one the focus is in
int wheel_go_to_song(Wheel* w, int song, double now);  // a random board's draw

void wheel_enter_courses(Wheel* w, double now);
void wheel_exit_courses(Wheel* w, double now);

// The songs in a folder and in the folders inside it.
int wheel_folder_songs(const Wheel* w, int folder);
int wheel_in_folder(const Wheel* w, int folder, int outer);
// The folder the player is in, -1 at the root.
int wheel_current_folder(const Wheel* w);
// The focused board is a song's and has finished opening.
int wheel_song_opened(const Wheel* w, double now);

void wheel_update(Wheel* w, double now);

// SongSelectScene.Swipe: a touch goes down, drags by `rows`, and lets go.
// wheel_press returns whether it stopped a wheel that was gliding (then it is no tap).
int wheel_press(Wheel* w);
void wheel_drag_begin(Wheel* w, double now);
void wheel_drag(Wheel* w, double rows, double now);
void wheel_release(Wheel* w, double now);
int wheel_swiping(const Wheel* w);
// Each frame before wheel_update: returns how many rows the focus walked.
int wheel_swipe(Wheel* w, double now);
// The swipe stops where it is, and the wheel settles on the focused board.
void wheel_swipe_stop(Wheel* w, double now);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_WHEEL_H
