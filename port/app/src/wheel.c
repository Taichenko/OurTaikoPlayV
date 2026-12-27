#include "wheel.h"

#include <math.h>
#include <string.h>

#include "select_clips.h"

// SongSelectScene's timings (ms) and SongSelectView's layout.
#define MOVE_MS 120.0
#define OPEN_HOLD_MS 250.0
#define OPEN_GROW_MS 233.0
#define CLOSE_MS (13.0 / 0.06)
#define FOLDER_CLOSE_MS (8.0 / 0.06)
#define COURSE_EXIT_MS 500.0
#define COURSE_ENTER_MS 800.0
#define BOARD_FADE_MS 166.0
#define CENTRE_X 960.0
#define CENTRE_Y 540.0
#define ROW_PITCH 135.0
#define ROW_CURVE 40.0
#define EXPAND_GAP 120.0
// CSongDict.tReinsertBackButtons
#define BACK_EVERY 7

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static double cubic_out(double t) { return 1 - pow(1 - clamp01(t), 3); }

// ---------------------------------------------------------------- folders

int wheel_in_folder(const Wheel* w, int folder, int outer) {
  for (; folder >= 0; folder = w->folders[folder].parent)
    if (folder == outer) return 1;
  return 0;
}

int wheel_folder_songs(const Wheel* w, int folder) { return w->totals[folder]; }

int wheel_current_folder(const Wheel* w) { return w->open_count ? w->open[w->open_count - 1] : -1; }

static int is_open(const Wheel* w, int folder) {
  for (int i = 0; i < w->open_count; ++i)
    if (w->open[i] == folder) return 1;
  return 0;
}

// The folder a board lists in, -1 at the root.
static int holder(const Wheel* w, const WheelBoard* b) {
  return b->kind == WHEEL_FOLDER ? w->folders[b->folder].parent : b->folder;
}

static int find_board(const Wheel* w, int kind, int folder, int song) {
  for (int i = 0; i < w->count; ++i) {
    const WheelBoard* b = &w->boards[i];
    if (b->kind == kind && b->folder == folder && (kind != WHEEL_SONG || b->song == song)) return i;
  }
  return -1;
}

// The board of a song, first of all in the innermost open folder: a playlist's songs are in other
// folders too.
static int find_song(const Wheel* w, int song) {
  if (w->open_count) {
    const int at = find_board(w, WHEEL_SONG, w->open[w->open_count - 1], song);
    if (at >= 0) return at;
  }
  for (int i = 0; i < w->count; ++i)
    if (w->boards[i].kind == WHEEL_SONG && w->boards[i].song == song) return i;
  return -1;
}

// The first back board of the innermost open folder, where its own board was.
static int anchor_of(const Wheel* w, int folder) { return find_board(w, WHEEL_BACK, folder, 0); }

// ---------------------------------------------------------------- building the wheel

static void add_board(Wheel* w, int kind, int folder, int ordinal, int song, int genre) {
  if (w->count >= WHEEL_MAX) return;
  WheelBoard* b = &w->boards[w->count++];
  memset(b, 0, sizeof *b);
  b->kind = kind;
  b->folder = folder;
  b->ordinal = ordinal;
  b->song = song;
  b->genre = genre;
  b->born = w->change;
  b->move_start = b->open_start = b->close_start = b->fade_start = -1;
  b->fade_from = b->fade_to = 1;
}

static void add_folder(Wheel* w, int folder);

static void add_contents(Wheel* w, int folder) {
  const int innermost = w->open[w->open_count - 1] == folder;
  const int genre = w->folders[folder].genre;
  int subs = 0;
  for (int f = 0; f < w->folder_count; ++f) subs += w->folders[f].parent == folder;
  // A folder of songs alone draws one of them.
  const int random = !subs && w->folders[folder].song_count > 1;
  int placed = 0;
  // Only the innermost open folder carries back boards: its first, then one before every seventh.
#define BEFORE_BOARD()                                                                         \
  do {                                                                                         \
    if (innermost && placed % BACK_EVERY == 0) {                                               \
      add_board(w, WHEEL_BACK, folder, placed / BACK_EVERY, -1, genre);                        \
      if (random) add_board(w, WHEEL_RANDOM, folder, placed / BACK_EVERY, -1, genre);          \
    }                                                                                          \
    ++placed;                                                                                  \
  } while (0)
  // A source starts with a search of it alone; a search's results have none.
  if (w->folders[folder].parent < 0 && !w->searching) {
    BEFORE_BOARD();
    add_board(w, WHEEL_SEARCH, folder, 0, -1, genre);
  }
  for (int f = 0; f < w->folder_count; ++f) {
    if (w->folders[f].parent != folder) continue;
    BEFORE_BOARD();
    add_folder(w, f);
  }
  for (int i = 0; i < w->folders[folder].song_count; ++i) {
    const int song = w->folders[folder].songs[i];
    BEFORE_BOARD();
    add_board(w, WHEEL_SONG, folder, 0, song, genre ? genre : w->songs[song].genre_frame);
  }
  if (placed % BACK_EVERY == 0) BEFORE_BOARD();  // the loop runs once past the last board
#undef BEFORE_BOARD
}

static void add_folder(Wheel* w, int folder) {
  if (is_open(w, folder)) add_contents(w, folder);
  else add_board(w, WHEEL_FOLDER, folder, 0, -1, w->folders[folder].genre);
}

static int same_board(const WheelBoard* a, const WheelBoard* b) {
  return a->kind == b->kind && a->folder == b->folder && a->ordinal == b->ordinal && a->song == b->song;
}

// SongSelectManager.Rebuild: every folder at the root, an open one as its block, then the root's
// search and back boards while nothing is open. A board that was on the wheel keeps its motion.
static void rebuild(Wheel* w) {
  static WheelBoard old[WHEEL_MAX];
  const int old_count = w->count;
  memcpy(old, w->boards, sizeof(WheelBoard) * (size_t)old_count);
  w->count = 0;
  for (int f = w->first_folder; f < w->folder_count; ++f)
    if (w->folders[f].parent < 0) add_folder(w, f);
  if (!w->open_count || w->searching) add_board(w, WHEEL_SEARCH, -1, 0, -1, 0);
  if (!w->open_count) add_board(w, WHEEL_BACK, -1, 0, -1, 0);
  // The boards kept are in the same order as before, so the next match is mostly the next one.
  char listed[OTPV_MAX_FOLDERS] = {0};
  for (int k = 0; k < old_count; ++k)
    if (old[k].kind == WHEEL_SONG) listed[old[k].folder] = 1;
  int next = 0;
  for (int i = 0; i < w->count; ++i) {
    if (w->boards[i].kind == WHEEL_SONG && !listed[w->boards[i].folder]) continue;
    for (int n = 0; n < old_count; ++n) {
      const int k = (next + n) % old_count;
      if (!same_board(&w->boards[i], &old[k])) continue;
      w->boards[i] = old[k];
      next = (k + 1) % old_count;
      break;
    }
  }
}

// ---------------------------------------------------------------- motion

static int is_song(const WheelBoard* b) { return b->kind == WHEEL_SONG; }
static double close_ms(const WheelBoard* b) { return is_song(b) ? CLOSE_MS : FOLDER_CLOSE_MS; }

// SongSelectScene.OpenAmount: how far the board's centre has grown from its closed size.
static double open_amount(const WheelBoard* b, double frame) {
  if (frame < 0) return 0;
  const double sy = lumen_sample(is_song(b) ? &otpv_sb_board_sy : &otpv_fb_board_sy, (float)frame, 0.2168f);
  return clamp01((sy - 0.2168) / (1 - 0.2168));
}

static double select_on(const WheelBoard* b) { return is_song(b) ? OTPV_SB_SELECT_ON : OTPV_FB_SELECT_ON; }
static double select_off(const WheelBoard* b) { return is_song(b) ? OTPV_SB_SELECT_OFF : OTPV_FB_SELECT_OFF; }

static double board_frame(WheelBoard* b, int focused, double now) {
  if (focused && b->open_start >= 0) {
    const double t = now - b->open_start - b->hold;
    return t >= 0 ? select_on(b) + fmin(t, OPEN_GROW_MS) * 0.06 : -1;
  }
  if (b->close_start >= 0) {
    const double e = now - b->close_start;
    if (e < close_ms(b)) return select_off(b) + e * 0.06;
    b->close_start = -1;
  }
  return -1;
}

// The focused board leaves: select_off from where it is, not from fully open.
static void close_board(Wheel* w, WheelBoard* b, double now) {
  const double open = open_amount(b, board_frame(b, 1, now));
  b->open_start = b->close_start = -1;
  if (open <= 0) return;
  const double from = select_off(b), span = close_ms(b) * 0.06;
  double frame = from;
  while (frame < from + span && open_amount(b, frame) > open) frame += 0.25;
  // A start before the scene's first moment would read as "not closing".
  b->close_start = fmax(0, now - (frame - from) / 0.06);
  w->closing_until = now + CLOSE_MS;
}

static void open_focused(Wheel* w, double hold, double now) {
  WheelBoard* b = &w->boards[w->focused];
  b->open_start = now;
  b->hold = hold;
  b->close_start = -1;
}

static void move_board(WheelBoard* b, double position, double cross, double ms, double now) {
  b->move_from = b->position;
  b->move_to = position;
  b->cross_from = b->cross;
  b->cross_to = cross;
  b->move_start = now;
  b->move_ms = ms;
}

// Where the board's slide has it.
static void slide(WheelBoard* b, double now) {
  if (b->move_start < 0) return;
  const double p = cubic_out((now - b->move_start) / b->move_ms);
  b->position = b->move_from + (b->move_to - b->move_from) * p;
  b->cross = b->cross_from + (b->cross_to - b->cross_from) * p;
  if (now - b->move_start >= b->move_ms) b->move_start = -1;
}

// Rows from the focus, the short way round.
static double row_of(const Wheel* w, int i) {
  const double row = i - w->focused;
  return row > w->count / 2.0 ? row - w->count : row < -w->count / 2.0 ? row + w->count : row;
}

// Navigator::set_positions
static void set_positions(Wheel* w, int snap, double ms, double now) {
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
    slide(b, w->updated_at);  // the far ones have not been looked at since
    const double offset = row_of(w, i);
    const double position = CENTRE_Y + offset * ROW_PITCH, cross = CENTRE_X + offset * ROW_CURVE;
    // A board that goes round the wheel appears at the other end.
    const double moved = fabs(position - b->position);
    if (snap || moved >= 1080 || moved > w->count * ROW_PITCH / 2) {
      b->position = position;
      b->cross = cross;
      b->move_start = -1;
    } else {
      move_board(b, position, cross, ms, now);
    }
  }
}

static double board_fade(const WheelBoard* b, double now) {
  if (b->fade_start < 0) return b->fade_to;
  return b->fade_from + (b->fade_to - b->fade_from) * clamp01((now - b->fade_start) / BOARD_FADE_MS);
}

static void fade_board(WheelBoard* b, double to, double now) {
  b->fade_from = board_fade(b, now);
  b->fade_to = to;
  b->fade_start = now;
}

// SongSelectScene.GapReserve
static double gap_reserve(const Wheel* w, double now) {
  return w->reserve_from + (w->reserve_to - w->reserve_from) * cubic_out((now - w->reserve_at) / MOVE_MS);
}
static void reserve_gap(Wheel* w, double to, double now) {
  if (w->reserve_to == to) return;
  w->reserve_from = gap_reserve(w, now);
  w->reserve_to = to;
  w->reserve_at = now;
}

static void momentum_stop(Wheel* w) {
  w->swipe.dragging = w->swipe.holding = w->swipe.sample_count = 0;
  w->swipe.velocity = w->swipe.carry = w->swipe.offset = 0;
}

// Keys, taps, folders and the course panel take the wheel from a swipe.
static void cancel_swipe(Wheel* w, double now) {
  momentum_stop(w);
  if (w->swipe.layout) reserve_gap(w, 1, now);
  w->swipe.layout = 0;
}

static void change_genre(Wheel* w, double now) {
  w->previous_genre = w->genre;
  w->genre = w->boards[w->focused].genre;
  w->genre_at = now;
}

// ---------------------------------------------------------------- commands

static void set_folders(Wheel* w, const OtpvFolder* folders, int folder_count) {
  w->folders = folders;
  w->folder_count = folder_count;
  memset(w->totals, 0, sizeof w->totals);
  for (int f = 0; f < folder_count; ++f)
    for (int outer = f; outer >= 0; outer = folders[outer].parent)
      if (outer == f || !folders[f].playlist) w->totals[outer] += folders[f].song_count;
}

void wheel_reset(Wheel* w, const OtpvSongEntry* songs, const OtpvFolder* folders, int folder_count) {
  memset(w, 0, sizeof *w);
  w->songs = songs;
  w->reserve_from = w->reserve_to = 1;
  wheel_show(w, folders, folder_count, 0);
}

void wheel_show(Wheel* w, const OtpvFolder* folders, int folder_count, int searching) {
  set_folders(w, folders, folder_count);
  w->searching = searching;
  w->first_folder = 0;
  w->reopen = -1;
  w->count = w->focused = w->open_count = 0;
  memset(w->open_index, 0, sizeof w->open_index);
}

static void loaded(Wheel* w, double now) {
  w->choosing = 0;
  w->swipe.layout = 0;
  momentum_stop(w);
  w->reserve_from = w->reserve_to = 1;
  w->closing_until = 0;
  w->updated_at = now;
  change_genre(w, now);
  if (!w->shown) {
    w->previous_genre = w->genre;
    w->genre_at = now - 10000;
  }
  w->shown = 1;
  w->scrolled_at = now - 10000;
  set_positions(w, 1, 0, now);
  open_focused(w, 0, now);
  wheel_update(w, now);
}

void wheel_load_search(Wheel* w, double now) {
  w->count = w->focused = w->open_count = 0;
  if (w->folder_count == 1) w->open[w->open_count++] = w->reopen = 0;
  ++w->change;
  rebuild(w);
  if (w->open_count) w->focused = anchor_of(w, 0) + 1;
  loaded(w, now);
}

void wheel_focus_search(Wheel* w, int folder, double now) {
  int at = find_board(w, WHEEL_SEARCH, folder, 0);
  for (int i = 0; i < w->count && at < 0; ++i)
    if (w->boards[i].kind == WHEEL_SEARCH) at = i;
  if (at < 0) return;
  w->focused = at;
  loaded(w, now);
}

void wheel_extend(Wheel* w, const OtpvSongEntry* songs, const OtpvFolder* folders, int folder_count, double now) {
  const WheelBoard focused = w->boards[w->focused];
  w->songs = songs;
  set_folders(w, folders, folder_count);
  cancel_swipe(w, now);
  ++w->change;
  rebuild(w);
  for (int i = 0; i < w->count; ++i)
    if (same_board(&w->boards[i], &focused)) w->focused = i;
  set_positions(w, 1, 0, now);
}

void wheel_load(Wheel* w, int song, double now) {
  w->count = w->open_count = w->focused = 0;
  ++w->change;
  for (int f = w->reopen; f >= 0 && w->open_count < WHEEL_DEPTH; f = w->folders[f].parent) {
    memmove(w->open + 1, w->open, sizeof(int) * (size_t)w->open_count);
    w->open[0] = f;
    ++w->open_count;
  }
  rebuild(w);
  if (w->open_count) {
    int at = -1;
    if (song >= 0) at = find_song(w, song);
    w->focused = at >= 0 ? at : anchor_of(w, w->reopen);
  }
  loaded(w, now);
}

static void add_song(Wheel* w, int song, int ordinal) {
  add_board(w, song >= 0 ? WHEEL_SONG : WHEEL_RANDOM, -1, ordinal, song, song >= 0 ? w->songs[song].genre_frame : 0);
}

void wheel_show_songs(Wheel* w, const int* songs, int count, double now) {
  if (count < 1) return;
  w->count = w->open_count = w->focused = 0;
  ++w->change;
  for (int i = 0; i < count; ++i) add_song(w, songs[i], i);
  loaded(w, now);
}

void wheel_reveal(Wheel* w, int song, double now) {
  const int count = w->count;
  w->count = w->focused;
  add_song(w, song, w->focused);
  w->count = count;
  loaded(w, now);
}

const WheelBoard* wheel_focus(const Wheel* w) { return &w->boards[w->focused]; }

int wheel_scrolling(const Wheel* w, double now) { return now - w->scrolled_at < MOVE_MS; }

void wheel_navigate(Wheel* w, int delta, double now) {
  if (!w->count) return;
  const int before = w->focused;
  cancel_swipe(w, now);
  w->focused = ((w->focused + delta) % w->count + w->count) % w->count;
  w->scrolled_at = now;
  if (w->boards[before].open_start >= 0) close_board(w, &w->boards[before], now);
  set_positions(w, 0, MOVE_MS, now);
  open_focused(w, OPEN_HOLD_MS, now);
  change_genre(w, now);
}

void wheel_skip(Wheel* w, int direction, double now) {
  int boards = (w->count - 1) / 2;
  if (boards > WHEEL_SKIP) boards = WHEEL_SKIP;
  if (boards < 1) boards = 1;
  wheel_navigate(w, direction * boards, now);
}

int wheel_go_to_song(Wheel* w, int song, double now) {
  const int at = find_song(w, song);
  if (at < 0) return 0;
  wheel_navigate(w, at - w->focused, now);
  return 1;
}

// SongSelectScene.OnFolderChanged: the new boards start on the anchor's slot, songs fading in.
static void place_added(Wheel* w, double position, double cross, double now) {
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
    if (b->born != w->change) continue;
    b->position = position;
    b->cross = cross;
    if (is_song(b)) {
      b->fade_from = 0;
      b->fade_start = now;
    }
  }
}

// Closes the innermost open folder; the focus stays on its board, or moves to the folder's from
// inside it.
static void collapse_innermost(Wheel* w) {
  const int folder = w->open[w->open_count - 1];
  const WheelBoard focused = w->boards[w->focused];
  const int inside = wheel_in_folder(w, holder(w, &focused), folder);
  if (inside) w->open_index[folder] = w->focused - anchor_of(w, folder);
  --w->open_count;
  rebuild(w);
  int at = -1;
  for (int i = 0; !inside && i < w->count && at < 0; ++i)
    if (same_board(&w->boards[i], &focused)) at = i;
  w->focused = at >= 0 ? at : find_board(w, WHEEL_FOLDER, folder, 0);
}

void wheel_open_folder(Wheel* w, double now) {
  const WheelBoard board = w->boards[w->focused];
  if (board.kind != WHEEL_FOLDER || w->open_count >= WHEEL_DEPTH) return;
  cancel_swipe(w, now);
  ++w->change;
  while (w->open_count &&
         !wheel_in_folder(w, w->folders[board.folder].parent, w->open[w->open_count - 1]))
    collapse_innermost(w);
  w->open[w->open_count++] = board.folder;
  rebuild(w);
  const int anchor = anchor_of(w, board.folder);
  int end = anchor;
  while (end < w->count && wheel_in_folder(w, holder(w, &w->boards[end]), board.folder)) ++end;
  const int at = w->open_index[board.folder];
  w->focused = anchor + (at < end - anchor ? at : 0);
  w->reopen = board.folder;
  place_added(w, board.position, board.cross, now);
  set_positions(w, 0, MOVE_MS, now);
  open_focused(w, 0, now);
  change_genre(w, now);
}

void wheel_close_folder(Wheel* w, double now) {
  if (!w->open_count) return;
  cancel_swipe(w, now);
  ++w->change;
  const WheelBoard previous = w->boards[w->focused];
  const WheelBoard anchor = w->boards[anchor_of(w, w->open[w->open_count - 1])];
  const int inside = holder(w, &previous), folder = inside >= 0 ? inside : w->open[0];
  while (w->open_count) {
    const int innermost = w->open[w->open_count - 1];
    collapse_innermost(w);
    if (innermost == folder) break;
  }
  w->focused = find_board(w, WHEEL_FOLDER, folder, 0);
  w->reopen = w->open_count ? w->open[w->open_count - 1] : -1;
  place_added(w, anchor.position, anchor.cross, now);
  set_positions(w, 0, MOVE_MS, now);
  open_focused(w, 0, now);
  // The backdrop stays as it was (SongSelectScene.OnFocusChanged leaves it alone for FolderClosed).
}

void wheel_enter_courses(Wheel* w, double now) {
  cancel_swipe(w, now);
  w->choosing = 1;
  w->chosen_at = now;
  // Navigator::enter_diff_select: the other boards on screen leave and fade out.
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
    slide(b, w->updated_at);
    if (i == w->focused || b->position < -100 || b->position > 1180) continue;
    move_board(b, b->position < CENTRE_Y ? -150 : 1080 + 150, b->cross, COURSE_ENTER_MS, now);
    fade_board(b, 0, now);
  }
}

void wheel_exit_courses(Wheel* w, double now) {
  w->choosing = 0;
  set_positions(w, 0, COURSE_EXIT_MS, now);
  for (int i = 0; i < w->count; ++i) fade_board(&w->boards[i], 1, now);
  open_focused(w, 0, now);
}

int wheel_song_opened(const Wheel* w, double now) {
  const WheelBoard* b = wheel_focus(w);
  return is_song(b) && b->open_start >= 0 && now - b->open_start >= b->hold + OPEN_GROW_MS;
}

// ---------------------------------------------------------------- swipes (WheelMomentum, SongSelectScene.Swipe)
#define FLICK_SPEED 3.0
#define STOP_SPEED 1.5
#define MAX_SPEED 60.0
#define FRICTION 2.2
#define BRAKE 3.0
#define SAMPLE_WINDOW_MS 100.0
#define SAMPLES ((int)(sizeof ((Wheel*)0)->swipe.samples / sizeof *((Wheel*)0)->swipe.samples))

int wheel_swiping(const Wheel* w) { return w->swipe.dragging || w->swipe.holding || w->swipe.velocity != 0; }

int wheel_press(Wheel* w) {
  if (w->swipe.velocity != 0) {
    w->swipe.carry = w->swipe.velocity;
    w->swipe.velocity = 0;
    w->swipe.holding = 1;
    return 1;
  }
  if (!w->swipe.dragging) w->swipe.carry = 0;
  return 0;
}

void wheel_drag_begin(Wheel* w, double now) {
  if (w->swipe.velocity != 0) w->swipe.carry = w->swipe.velocity;
  w->swipe.velocity = 0;
  w->swipe.dragging = 1;
  w->swipe.holding = 0;
  w->swipe.travel = 0;
  w->swipe.sample_count = 1;
  w->swipe.samples[0].time = now;
  w->swipe.samples[0].travel = 0;
}

void wheel_drag(Wheel* w, double rows, double now) {
  if (!w->swipe.dragging) return;
  w->swipe.offset += rows;
  w->swipe.travel += rows;
  int drop = w->swipe.sample_count == SAMPLES;
  while (w->swipe.sample_count - drop > 1 && w->swipe.samples[drop + 1].time <= now - SAMPLE_WINDOW_MS) ++drop;
  w->swipe.sample_count -= drop;
  memmove(w->swipe.samples, w->swipe.samples + drop, sizeof *w->swipe.samples * (size_t)w->swipe.sample_count);
  w->swipe.samples[w->swipe.sample_count].time = now;
  w->swipe.samples[w->swipe.sample_count++].travel = w->swipe.travel;
}

void wheel_release(Wheel* w, double now) {
  if (w->swipe.dragging) {
    // from the newest sample at least a window old, or the first
    int from = 0;
    for (int i = 0; i < w->swipe.sample_count; ++i)
      if (w->swipe.samples[i].time <= now - SAMPLE_WINDOW_MS) from = i;
    const double span = fmax((now - w->swipe.samples[from].time) / 1000.0, 1 / 60.0);
    const double speed = (w->swipe.travel - w->swipe.samples[from].travel) / span;
    w->swipe.velocity = fabs(speed) >= FLICK_SPEED ? fmax(-MAX_SPEED, fmin(MAX_SPEED, speed + w->swipe.carry)) : 0;
    w->swipe.ticked_at = now;
    w->swipe.dragging = 0;
  }
  w->swipe.holding = 0;
  w->swipe.carry = 0;
}

static void settle_swipe(Wheel* w, double now) {
  w->swipe.layout = 0;
  w->swipe.offset = 0;
  reserve_gap(w, 1, now);
  set_positions(w, 0, MOVE_MS, now);
  open_focused(w, OPEN_HOLD_MS, now);
}

void wheel_swipe_stop(Wheel* w, double now) {
  momentum_stop(w);
  if (w->swipe.layout) settle_swipe(w, now);
}

static void choose_near(Wheel* w);

int wheel_swipe(Wheel* w, double now) {
  const double dt = fmax(0, now - w->swipe.ticked_at) / 1000.0;
  w->swipe.ticked_at = now;
  if (w->swipe.velocity != 0 && dt > 0) {
    const double speed = fabs(w->swipe.velocity), sign = w->swipe.velocity > 0 ? 1 : -1;
    const double slowed = speed - (FRICTION * speed + BRAKE) * dt;
    w->swipe.offset += sign * (speed + fmax(slowed, 0)) / 2 * dt;
    w->swipe.velocity = slowed < STOP_SPEED ? 0 : sign * slowed;
  }
  if ((!wheel_swiping(w) && !w->swipe.layout) || !w->count) return 0;
  if (!w->swipe.layout) {
    // The boards blend from wherever they are into the swipe's layout.
    w->swipe.layout = 1;
    w->swipe.started_at = now;
    for (int i = 0; i < w->count; ++i) {
      WheelBoard* b = &w->boards[i];
      slide(b, w->updated_at);
      b->move_from = b->position;
      b->cross_from = b->cross;
      b->move_start = -1;
    }
    WheelBoard* focus = &w->boards[w->focused];
    if (focus->open_start >= 0) close_board(w, focus, now);
    focus->open_start = -1;
    reserve_gap(w, 0, now);
  }
  const int rows = (int)rint(w->swipe.offset);
  if (rows) {
    w->swipe.offset -= rows;
    w->focused = ((w->focused + rows) % w->count + w->count) % w->count;
    change_genre(w, now);
  }
  choose_near(w);
  const double blend = cubic_out((now - w->swipe.started_at) / MOVE_MS);
  for (int k = 0; k < w->near_count; ++k) {
    WheelBoard* b = &w->boards[w->near_rows[k]];
    const double row = row_of(w, w->near_rows[k]) - w->swipe.offset;
    b->position = b->move_from + (CENTRE_Y + row * ROW_PITCH - b->move_from) * blend;
    b->cross = b->cross_from + (CENTRE_X + row * ROW_CURVE - b->cross_from) * blend;
  }
  if (!wheel_swiping(w)) settle_swipe(w, now);
  return rows;
}

// ---------------------------------------------------------------- each frame

static void choose_near(Wheel* w) {
  w->near_count = 0;
  if (w->count <= 2 * WHEEL_NEAR + 1) {
    while (w->near_count < w->count) { w->near_rows[w->near_count] = w->near_count; ++w->near_count; }
    return;
  }
  // Round the wheel's end the last boards are in it too; they come after the first ones.
  const int first = w->focused - WHEEL_NEAR, last = w->focused + WHEEL_NEAR;
#define ADD(from, to) for (int i = (from); i <= (to); ++i) w->near_rows[w->near_count++] = i
  if (last >= w->count) ADD(0, last - w->count);
  ADD(first < 0 ? 0 : first, last >= w->count ? w->count - 1 : last);
  if (first < 0) ADD(w->count + first, w->count - 1);
#undef ADD
}

static void advance(Wheel* w, int i, double now) {
  WheelBoard* b = &w->boards[i];
  slide(b, now);
  b->frame = board_frame(b, i == w->focused, now);
  b->open = open_amount(b, b->frame);
}

void wheel_update(Wheel* w, double now) {
  // LayOutGaps: the rows part as far as the boards are open, and the focused board takes over what
  // the closing ones let go of.
  struct { double position, weight; } gaps[64];
  int gap_count = 0;
  double others = 0;
  w->updated_at = now;
  choose_near(w);
  const int everywhere = now <= w->closing_until;
  const int looked = everywhere ? w->count : w->near_count;
  for (int k = 0; k < looked; ++k) {
    const int i = everywhere ? k : w->near_rows[k];
    const WheelBoard* b = &w->boards[i];
    advance(w, i, now);
    if (i == w->focused || b->open <= 0 || gap_count == 63) continue;
    others += b->open;
    gaps[gap_count].position = b->position;
    gaps[gap_count++].weight = b->open;
  }
  if (!w->count) return;
  const WheelBoard* focus = &w->boards[w->focused];
  gaps[gap_count].position = focus->position;
  gaps[gap_count++].weight = fmax(focus->open, fmin(gap_reserve(w, now), fmax(0, 1 - others)));
  for (int k = 0; k < w->near_count; ++k) {
    WheelBoard* b = &w->boards[w->near_rows[k]];
    double shift = 0;
    for (int g = 0; g < gap_count; ++g) {
      const double d = b->position - gaps[g].position;
      shift += (d > 0 ? 1 : d < 0 ? -1 : 0) * gaps[g].weight * EXPAND_GAP;
    }
    b->x = b->cross;
    b->y = b->position + shift;
    b->alpha = board_fade(b, now);
  }
}
