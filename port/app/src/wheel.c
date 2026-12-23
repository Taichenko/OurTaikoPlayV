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

int wheel_folder_songs(const Wheel* w, int folder) {
  int n = 0;
  for (int i = 0; i < w->song_count; ++i) n += wheel_in_folder(w, w->songs[i].folder, folder);
  return n;
}

int wheel_current_folder(const Wheel* w) { return w->open_count ? w->open[w->open_count - 1] : 0; }

static int own_songs(const Wheel* w, int folder) {
  int n = 0;
  for (int i = 0; i < w->song_count; ++i) n += w->songs[i].folder == folder;
  return n;
}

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

// The first back board of the innermost open folder, where its own board was.
static int anchor_of(const Wheel* w, int folder) { return find_board(w, WHEEL_BACK, folder, 0); }

// ---------------------------------------------------------------- building the wheel

static WheelBoard g_before[WHEEL_MAX];
static int g_before_count;

static void add_board(Wheel* w, int kind, int folder, int ordinal, int song, int genre) {
  if (w->count >= WHEEL_MAX) return;
  WheelBoard* b = &w->boards[w->count++];
  memset(b, 0, sizeof *b);
  b->kind = kind;
  b->folder = folder;
  b->ordinal = ordinal;
  b->song = song;
  b->genre = genre;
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
  const int random = !subs && own_songs(w, folder) > 1;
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
  for (int f = 0; f < w->folder_count; ++f) {
    if (w->folders[f].parent != folder) continue;
    BEFORE_BOARD();
    add_folder(w, f);
  }
  for (int i = 0; i < w->song_count; ++i) {
    if (w->songs[i].folder != folder) continue;
    BEFORE_BOARD();
    add_board(w, WHEEL_SONG, folder, 0, i, w->songs[i].genre_frame);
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
// back board while nothing is open. A board that was on the wheel keeps its motion.
static void rebuild(Wheel* w) {
  static WheelBoard old[WHEEL_MAX];
  const int old_count = w->count;
  memcpy(old, w->boards, sizeof(WheelBoard) * (size_t)old_count);
  w->count = 0;
  for (int f = 0; f < w->folder_count; ++f)
    if (w->folders[f].parent < 0) add_folder(w, f);
  if (!w->open_count) add_board(w, WHEEL_BACK, -1, 0, -1, 0);
  for (int i = 0; i < w->count; ++i)
    for (int k = 0; k < old_count; ++k)
      if (same_board(&w->boards[i], &old[k])) {
        w->boards[i] = old[k];
        break;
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
static void close_board(WheelBoard* b, double now) {
  const double open = open_amount(b, board_frame(b, 1, now));
  b->open_start = b->close_start = -1;
  if (open <= 0) return;
  const double from = select_off(b), span = close_ms(b) * 0.06;
  double frame = from;
  while (frame < from + span && open_amount(b, frame) > open) frame += 0.25;
  // A start before the scene's first moment would read as "not closing".
  b->close_start = fmax(0, now - (frame - from) / 0.06);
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

// Navigator::set_positions
static void set_positions(Wheel* w, int snap, double ms, double now) {
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
    double offset = i - w->focused;
    if (offset > w->count / 2.0) offset -= w->count;
    else if (offset < -w->count / 2.0) offset += w->count;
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

static void change_genre(Wheel* w, double now) {
  w->previous_genre = w->genre;
  w->genre = w->boards[w->focused].genre;
  w->genre_at = now;
}

// ---------------------------------------------------------------- commands

void wheel_reset(Wheel* w, const OtpvSongEntry* songs, int song_count, const OtpvFolder* folders,
                 int folder_count) {
  memset(w, 0, sizeof *w);
  w->songs = songs;
  w->song_count = song_count;
  w->folders = folders;
  w->folder_count = folder_count;
  w->reopen = -1;
}

void wheel_load(Wheel* w, int song, double now) {
  w->count = w->open_count = w->focused = 0;
  w->choosing = 0;
  for (int f = w->reopen; f >= 0 && w->open_count < WHEEL_DEPTH; f = w->folders[f].parent) {
    memmove(w->open + 1, w->open, sizeof(int) * (size_t)w->open_count);
    w->open[0] = f;
    ++w->open_count;
  }
  rebuild(w);
  if (w->open_count) {
    int at = -1;
    if (song >= 0) at = find_board(w, WHEEL_SONG, w->songs[song].folder, song);
    w->focused = at >= 0 ? at : anchor_of(w, w->reopen);
  }
  w->genre = w->previous_genre = w->boards[w->focused].genre;
  w->genre_at = w->scrolled_at = -10000;
  set_positions(w, 1, 0, now);
  open_focused(w, 0, now);
  wheel_update(w, now);
}

const WheelBoard* wheel_focus(const Wheel* w) { return &w->boards[w->focused]; }

int wheel_scrolling(const Wheel* w, double now) { return now - w->scrolled_at < MOVE_MS; }

void wheel_navigate(Wheel* w, int delta, double now) {
  if (!w->count) return;
  const int before = w->focused;
  w->focused = ((w->focused + delta) % w->count + w->count) % w->count;
  w->scrolled_at = now;
  if (w->boards[before].open_start >= 0) close_board(&w->boards[before], now);
  set_positions(w, 0, MOVE_MS, now);
  open_focused(w, OPEN_HOLD_MS, now);
  change_genre(w, now);
}

int wheel_go_to_song(Wheel* w, int song, double now) {
  const int at = find_board(w, WHEEL_SONG, w->songs[song].folder, song);
  if (at < 0) return 0;
  wheel_navigate(w, at - w->focused, now);
  return 1;
}

static void remember(const Wheel* w) {
  g_before_count = w->count;
  memcpy(g_before, w->boards, sizeof(WheelBoard) * (size_t)w->count);
}

// SongSelectScene.OnFolderChanged: the new boards start on the anchor's slot, songs fading in.
static void place_added(Wheel* w, double position, double cross, double now) {
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
    int kept = 0;
    for (int k = 0; k < g_before_count && !kept; ++k) kept = same_board(b, &g_before[k]);
    if (kept) continue;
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
  remember(w);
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
  remember(w);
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
  // The backdrop keeps the folder's genre, which is its board's too.
}

void wheel_enter_courses(Wheel* w, double now) {
  w->choosing = 1;
  w->chosen_at = now;
  // Navigator::enter_diff_select: the other boards on screen leave and fade out.
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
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

// ---------------------------------------------------------------- each frame

void wheel_update(Wheel* w, double now) {
  double others = 0;
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
    if (b->move_start >= 0) {
      const double p = cubic_out((now - b->move_start) / b->move_ms);
      b->position = b->move_from + (b->move_to - b->move_from) * p;
      b->cross = b->cross_from + (b->cross_to - b->cross_from) * p;
      if (now - b->move_start >= b->move_ms) b->move_start = -1;
    }
    b->frame = board_frame(b, i == w->focused, now);
    b->open = open_amount(b, b->frame);
    if (i != w->focused) others += b->open;
  }
  // LayOutGaps: the rows part as far as the boards are open, and the focused board takes over what
  // the closing ones let go of.
  const WheelBoard* focus = &w->boards[w->focused];
  const double focus_gap = fmax(focus->open, fmin(1, fmax(0, 1 - others)));
  for (int i = 0; i < w->count; ++i) {
    WheelBoard* b = &w->boards[i];
    double shift = 0;
    for (int k = 0; k < w->count; ++k) {
      const WheelBoard* at = &w->boards[k];
      const double weight = k == w->focused ? focus_gap : at->open;
      if (weight <= 0) continue;
      const double d = b->position - at->position;
      shift += (d > 0 ? 1 : d < 0 ? -1 : 0) * weight * EXPAND_GAP;
    }
    b->x = b->cross;
    b->y = b->position + shift;
    b->alpha = board_fade(b, now);
  }
}
