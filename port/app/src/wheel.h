// Song select's wheel: SongSelectManager's boards, focus and folders, and SongSelectScene's motion
// of them. Times are milliseconds on the scene's own clock, lengths 1920x1080 design pixels.
#ifndef OTPV_WHEEL_H
#define OTPV_WHEEL_H

#include "songlib.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { WHEEL_SONG, WHEEL_FOLDER, WHEEL_BACK, WHEEL_RANDOM } WheelKind;

typedef struct {
  int kind;
  int song;     // WHEEL_SONG: index into the library
  int folder;   // the folder of a folder board, the one a back board closes (-1: the root's), or
                // the one a song or random board lists in
  int ordinal;  // back and random boards repeat through a folder
  int genre;    // the board's colour and the backdrop
  // Its slide, select_on / select_off and fade; a start below 0 is not running.
  double position, move_from, move_to, move_start, move_ms;
  double cross, cross_from, cross_to;
  double open_start, close_start, hold;
  double fade_start, fade_from, fade_to;
  // This frame (wheel_update): the clip's frame (-1 closed), how far open, the middle and alpha.
  double frame, open, x, y, alpha;
} WheelBoard;

// Every song with folders, their back boards and random boards.
#define WHEEL_MAX (OTPV_MAX_SONGS + OTPV_MAX_FOLDERS + 2 * (OTPV_MAX_SONGS / 7 + 2))
#define WHEEL_DEPTH 10

typedef struct {
  const OtpvSongEntry* songs;
  int song_count;
  const OtpvFolder* folders;
  int folder_count;

  WheelBoard boards[WHEEL_MAX];
  int count, focused;
  int open[WHEEL_DEPTH], open_count;  // the open folders from the outermost in
  int open_index[OTPV_MAX_FOLDERS];   // where the focus was when each last closed
  int reopen;                         // the innermost folder left open, -1 for none

  int choosing;         // the course panel is up: the focused board is hidden
  double chosen_at;
  int genre, previous_genre;
  double genre_at, scrolled_at;
} Wheel;

// Entry: the next song select starts with every folder closed.
void wheel_reset(Wheel* w, const OtpvSongEntry* songs, int song_count, const OtpvFolder* folders,
                 int folder_count);
// A new song select: coming back from `song` (-1 for none) in a folder reopens that folder on it.
void wheel_load(Wheel* w, int song, double now);

const WheelBoard* wheel_focus(const Wheel* w);
int wheel_scrolling(const Wheel* w, double now);  // still sliding from the last move
void wheel_navigate(Wheel* w, int delta, double now);
void wheel_open_folder(Wheel* w, double now);     // the focused one
void wheel_close_folder(Wheel* w, double now);    // the one the focus is in
int wheel_go_to_song(Wheel* w, int song, double now);  // a random board's draw

void wheel_enter_courses(Wheel* w, double now);
void wheel_exit_courses(Wheel* w, double now);

// The songs in a folder and in the folders inside it.
int wheel_folder_songs(const Wheel* w, int folder);
int wheel_in_folder(const Wheel* w, int folder, int outer);
// The folder the player is in, the source folder at the root.
int wheel_current_folder(const Wheel* w);
// The focused board is a song's and has finished opening.
int wheel_song_opened(const Wheel* w, double now);

void wheel_update(Wheel* w, double now);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_WHEEL_H
