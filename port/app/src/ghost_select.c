#include "ghost_select.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __vita__
#include <psp2/rtc.h>
#endif

#include "curtain.h"
#include "draw.h"
#include "game_parts.h"
#include "ghost_battle.h"
#include "hints.h"
#include "lang.h"
#include "log_vita.h"
#include "online.h"
#include "skin.h"
#include "stage.h"

#define PAGE_ROWS 5            // GhostSelectScene.PageRows
#define CONNECT_MS 10000.0     // connectSeconds
#define SERVER_CHECK_MS 250.0
#define SERVERS 2
// A held key goes on as it does on the wheel: after KeyRepeat's first wait, then a step for each of its slides (wheel.c's
// MOVE_MS). A page is there for as long as SettingsOverlay.Press waits, to be seen on the way.
#define HELD_MS 200.0
#define STEP_MS 120.0
#define PAGE_MS 350.0
#define SAME_ROW 12            // PlateUi.RowTolerance
#define CATEGORIES 20          // four rows of five, which is all there is room for over the way back

// PlateUi's colours
#define INK OTPV_RGB(26, 20, 41)
#define ORANGE OTPV_RGB(255, 158, 51)
#define TEAL OTPV_RGB(77, 209, 189)
#define SLATE OTPV_RGB(184, 199, 224)
#define PAPER OTPV_RGB(255, 250, 237)
#define DIM OTPV_RGB(140, 140, 153)
#define GOLD OTPV_RGB(255, 230, 128)

typedef enum { VIEW_SERVERS, VIEW_CATEGORIES, VIEW_PLAYS, VIEW_RESULT } View;

typedef struct {
  OnlineReplay of;
  char day[11];  // "2026-12-25" where the player is, "" for a time that could not be read
} Row;

typedef struct {
  char id[33], title[96];  // "" and none: all of the server's
  Row* rows;
  int count, room;
  long long total;
  int started;    // its first page was asked for, and has not failed
  int page;       // of PAGE_ROWS, from 0
  int next_page;  // the server's, from 1; 0 after the last
  OnlineReplayAsk* ask;
  char error[48];
} Category;

typedef struct {
  int number;  // OtpvSongEntry.server
  char name[96];
  Category categories[CATEGORIES];
  int count;
} Server;

typedef enum { ON_BACK, ON_SERVER, ON_CATEGORY, ON_PLAY, ON_PREV, ON_NEXT, ON_OK } What;
#define KEY_BYTES 72
typedef struct {
  What what;
  int index;
  char key[KEY_BYTES];
  float x, y, w, h;  // its middle and its size
  uint32_t color;
  int enabled;       // one that is not is dim, and neither the focus nor a finger finds it
} Control;

static struct State {
  double ms, check_at;
  View view;
  Server servers[SERVERS];
  int server_count;
  int server, category;  // the ones open, -1 for none
  int resumed;
  GhostOutcome outcome;

  Control controls[CATEGORIES + 1];
  int control_count, focus;  // -1 without any that can be pressed
  int moved;                 // by the player, since `context` began
  char focus_key[KEY_BYTES], context[KEY_BYTES + 48];
  float across;              // where a way up or down began, which has led to `across_key`
  char across_key[KEY_BYTES];
  uint32_t held;             // the button that goes on while it is down, 0 for none
  double step_at;

  int starting, failed, left;
  OnlineReplay picked;
  OnlineReplayAsk* ask;
  GhostMatch* match;         // so far
  char message[256];
}* s;

int (*ghost_battle_begin)(OtpvGame* g, GhostMatch* match) = ghost_battle;

// Where the player was when a battle began, and what came of it.
static struct {
  int set, server, page;
  char category[33], score_id[65];
} s_resume;
static struct {
  int set;
  GhostOutcome of;
} s_outcome;

void ghost_match_free(GhostMatch* match) {
  if (!match) return;
  replay_free(match->record);
  free(match);
}

void ghost_select_show(const GhostOutcome* outcome) {
  s_outcome.set = 1;
  s_outcome.of = *outcome;
}

static Server* open_server(void) { return s->server < 0 ? NULL : &s->servers[s->server]; }
static Category* open_category(void) { return s->server < 0 || s->category < 0 ? NULL : &s->servers[s->server].categories[s->category]; }
static int pages_of(const Category* c) { return c->count ? (c->count + PAGE_ROWS - 1) / PAGE_ROWS : 1; }
static int more_to_come(const Category* c) { return c->count && c->next_page; }
static int can_turn(const Category* c, int delta) { return delta < 0 ? c->page > 0 : c->page + 1 < pages_of(c) || more_to_come(c); }
static const char* named(const char* name) { return name[strspn(name, " \t\r\n")] ? name : tr("玩家"); }  // MultiText.Name

// ---------------------------------------------------------------- the lists

static void local_day(long long seconds, char out[11]) {
  out[0] = 0;
  if (seconds <= 0) return;
  int year, month, day;
#ifdef __vita__
  SceDateTime at;
  SceRtcTick utc, local;
  if (sceRtcSetTime64_t(&at, (SceUInt64)seconds) < 0 || sceRtcGetTick(&at, &utc) < 0 || sceRtcConvertUtcToLocalTime(&utc, &local) < 0 || sceRtcSetTick(&at, &local) < 0) return;
  year = at.year, month = at.month, day = at.day;
#else
  const time_t t = (time_t)seconds;
  struct tm at;
  if (!localtime_r(&t, &at)) return;
  year = at.tm_year + 1900, month = at.tm_mon + 1, day = at.tm_mday;
#endif
  if (year < 0 || year > 9999) return;
  snprintf(out, 11, "%04u-%02u-%02u", (unsigned)year % 10000, (unsigned)month % 100, (unsigned)day % 100);
}

// LoadMoreAsync's question; take_page has what comes of it.
static void load_more(const Server* server, Category* c) {
  if (!c->ask && c->next_page) c->ask = online_replay_ask_page(server->number, c->id[0] ? c->id : NULL, c->next_page, 0);
}

static void open_first_page(const Server* server, Category* c) {
  if (c->started) return;
  c->started = 1;
  c->next_page = 1;
  load_more(server, c);
}

static void load_near_end(const Server* server, Category* c) {
  if (c->started && (c->page + 2) * PAGE_ROWS >= c->count) load_more(server, c);
}

static int listed(const Category* c, const char* score_id) {
  for (int i = 0; i < c->count; ++i)
    if (!strcmp(c->rows[i].of.score_id, score_id)) return i;
  return -1;
}

static void focus_key(const char* key) {
  snprintf(s->focus_key, sizeof s->focus_key, "%s", key);
  s->moved = 1;
}

static void context_now(char out[sizeof s->context]) {
  const Category* c = open_category();
  snprintf(out, sizeof s->context, "%d/%d/%s/%d", (int)s->view, s->server, c ? c->id : "-", c ? c->page : 0);
}

static void play_key(char out[KEY_BYTES], const char* score_id) { snprintf(out, KEY_BYTES, "play:%s", score_id); }

// The page the resumed play is on, once its rows are here, with the focus on it. Upstream asks the plates for it before
// they are there, which leaves the focus on the page's first.
static void resume_page(Category* c) {
  if (!s_resume.set || c != open_category()) return;
  const int at = listed(c, s_resume.score_id);
  c->page = at >= 0 ? at / PAGE_ROWS : s_resume.page < pages_of(c) ? s_resume.page : pages_of(c) - 1;
  if (at >= 0) {
    char key[KEY_BYTES];
    play_key(key, s_resume.score_id);
    context_now(s->context);
    focus_key(key);
  }
  s_resume.set = 0;
  load_near_end(open_server(), c);
}

static void take_page(Category* c) {
  if (!c->ask || !online_replay_answered(c->ask)) return;
  const OnlineReplayPage* page = online_replay_page(c->ask);
  snprintf(c->error, sizeof c->error, "%s", page ? "" : online_replay_error(c->ask));
  if (page) {
    if (c->next_page == 1) c->total = page->total;
    c->next_page = page->more ? c->next_page + 1 : 0;
    if (c->count + page->count > c->room) {
      const int room = c->count + page->count + 20;
      Row* rows = (Row*)realloc(c->rows, sizeof *rows * (size_t)room);
      if (rows) c->rows = rows, c->room = room;
      else c->next_page = 0;
    }
    for (int i = 0; i < page->count && c->count < c->room; ++i) {
      if (listed(c, page->items[i].score_id) >= 0) continue;  // a new play has moved the server's pages on
      c->rows[c->count].of = page->items[i];
      local_day(page->items[i].submitted_at, c->rows[c->count].day);
      ++c->count;
    }
  } else if (c->next_page == 1) {
    c->started = 0;
  }
  online_replay_forget(c->ask);
  c->ask = NULL;
  if (page) resume_page(c);
}

// Questions are answered one after another: what nobody looks at any more would hold up the next one. The count on the
// server's board is still wanted.
static void drop_page(Category* c) {
  if (!c->ask || (!c->id[0] && c->next_page == 1)) return;
  online_replay_forget(c->ask);
  c->ask = NULL;
  if (c->next_page == 1) c->started = 0;
}

static void open_plays(int category) {
  const Server* server = open_server();
  Category* c = &s->servers[s->server].categories[category];
  s->category = category;
  s->view = VIEW_PLAYS;
  open_first_page(server, c);
  load_near_end(server, c);  // when that was dropped
}

// GhostSelectScene.Resume
static void resume(void) {
  if (!s_resume.set || s->resumed || s->view == VIEW_RESULT) return;
  for (int i = 0; i < s->server_count; ++i) {
    if (s->servers[i].number != s_resume.server) continue;
    int category = 0;
    for (int k = 1; k < s->servers[i].count; ++k)
      if (!strcmp(s->servers[i].categories[k].id, s_resume.category)) category = k;
    s->resumed = 1;
    s->server = i;
    open_plays(category);
    Category* c = open_category();
    if (c->count) resume_page(c);  // all of the server's, which came while the result was shown
    return;
  }
}

// AddServers: after the ones that are there, so that no board moves.
static void add_servers(OtpvGame* g) {
  s->check_at = s->ms + SERVER_CHECK_MS;
  if (s->server_count < SERVERS && online_connected()) {
    take_online_library(g);
    for (int f = 0; f < g->folder_count && s->server_count < SERVERS; ++f) {
      const OtpvFolder* source = &g->folders[f];
      if (!source->server || source->parent >= 0) continue;
      int known = 0;
      for (int i = 0; i < s->server_count; ++i) known |= s->servers[i].number == source->server;
      if (known) continue;
      Server* server = &s->servers[s->server_count++];
      server->number = source->server;
      snprintf(server->name, sizeof server->name, "%s", source->title);
      server->count = 1;
      for (int k = 0; k < g->folder_count && server->count < CATEGORIES; ++k) {
        if (g->folders[k].server != source->server || !g->folders[k].category[0]) continue;
        Category* c = &server->categories[server->count++];
        snprintf(c->id, sizeof c->id, "%s", g->folders[k].category);
        snprintf(c->title, sizeof c->title, "%s", g->folders[k].title);
      }
      open_first_page(server, &server->categories[0]);
    }
  }
  resume();
}

// ---------------------------------------------------------------- a battle

static void fail(const char* message) {
  online_replay_forget(s->ask);
  s->ask = NULL;
  ghost_match_free(s->match);
  s->match = NULL;
  s->starting = 0;
  s->failed = 1;
  snprintf(s->message, sizeof s->message, "%s", message);
}

// GhostSelectScene.Describe
static void fail_with(const char* code) {
  char text[sizeof s->message];
  log_line("ghost: a play cannot be fetched: %s", code);
  if (!strcmp(code, "REPLAY_OUTDATED")) snprintf(text, sizeof text, "%s", tr("该记录之后歌曲已更新，请选择其他记录。"));
  else if (!strcmp(code, "REPLAY_NOT_FOUND") || !strcmp(code, "CHART_NOT_FOUND")) snprintf(text, sizeof text, "%s", tr("该记录已不可用。"));
  else if (!strcmp(code, "REPLAY_UNREADABLE")) snprintf(text, sizeof text, "%s", tr("当前版本无法读取该记录。"));
  else if (!strcmp(code, "SERVER_NOT_CONNECTED")) snprintf(text, sizeof text, "%s", tr("其服务器已离线。"));
  else snprintf(text, sizeof text, tr("无法加载该记录（%s）。"), code);
  fail(text);
}

static void take_song(const OtpvSongEntry* song) {
  s->match->song = *song;
  s->match->song.search = NULL;  // it goes with the library or the question, and the places in it
  memset(s->match->song.names, 0, sizeof s->match->song.names);
}

static int song_listed(const OtpvGame* g, const OnlineReplay* row) {
  for (int i = g->local_songs; i < g->song_count; ++i)
    if (g->songs[i].server == row->server && !strcmp(g->songs[i].online_id, row->song_id)) return i;
  return -1;
}

static void pick(const OtpvGame* g, const OnlineReplay* row) {
  s->picked = *row;
  s->starting = 1;
  GhostMatch* m = s->match = (GhostMatch*)calloc(1, sizeof *s->match);
  if (!m) {
    fail(tr("无法开始对战。"));
    return;
  }
  m->song_at = song_listed(g, row);
  m->course = row->course;
  m->side = row->side;
  m->server = row->server;
  m->score = row->score;
  snprintf(m->nickname, sizeof m->nickname, "%s", row->nickname);
  snprintf(m->score_id, sizeof m->score_id, "%s", row->score_id);
  const OtpvSongEntry* song = m->song_at < 0 ? NULL : &g->songs[m->song_at];
  int there = 0;
  for (int i = 0; song && i < song->num_courses; ++i) there |= song->courses[i].course_id == row->course && song->courses[i].side == row->side;
  if (there) take_song(song);
  // The game's lists have one side of a course for two: of the other, only the server knows.
  s->ask = there ? online_replay_ask_record(row) : online_replay_ask_song(row);
}

// PrepareAsync and the end of Pick: the song, then the recording.
static void run_pick(OtpvGame* g) {
  if (!s->starting || s->left || !online_replay_answered(s->ask)) return;
  if (*online_replay_error(s->ask)) {
    fail_with(online_replay_error(s->ask));
    return;
  }
  const OtpvSongEntry* song = online_replay_song(s->ask);
  if (song) {
    take_song(song);
    online_replay_forget(s->ask);
    s->ask = online_replay_ask_record(&s->picked);
    return;
  }
  s->match->record = online_replay_take_record(s->ask);
  if (!s->match->record) {
    fail_with("REPLAY_UNREADABLE");
    return;
  }
  s->match->song_at = song_listed(g, &s->picked);  // another server's lists may have come meanwhile
  const Category* c = open_category();
  s_resume.set = 1;
  s_resume.server = s->picked.server;
  s_resume.page = c ? c->page : 0;
  snprintf(s_resume.category, sizeof s_resume.category, "%s", c ? c->id : "");
  snprintf(s_resume.score_id, sizeof s_resume.score_id, "%s", s->picked.score_id);
  if (!ghost_battle_begin || !ghost_battle_begin(g, s->match)) {
    s_resume.set = 0;
    fail(tr("无法开始对战。"));
    return;
  }
  s->match = NULL;  // the battle's
  s->left = 1;
  online_replay_forget(s->ask);
  s->ask = NULL;
}

// ---------------------------------------------------------------- the plates

static Control* place(What what, int index, const char* key, float w, float h, float x, float y, uint32_t color, int enabled) {
  Control* c = &s->controls[s->control_count++];
  *c = (Control){.what = what, .index = index, .x = x, .y = y, .w = w, .h = h, .color = enabled ? color : DIM, .enabled = enabled};
  snprintf(c->key, sizeof c->key, "%s", key);
  return c;
}

static int control(const char* key) {
  for (int i = 0; i < s->control_count; ++i)
    if (s->controls[i].enabled && !strcmp(s->controls[i].key, key)) return i;
  return -1;
}

// Where the focus was: when that can no longer be pressed, what is nearest to it in its row.
static int kept_focus(void) {
  int i = 0, best = -1;
  while (i < s->control_count && strcmp(s->controls[i].key, s->focus_key)) ++i;
  if (i == s->control_count || s->controls[i].enabled) return i < s->control_count ? i : -1;
  const Control* was = &s->controls[i];
  for (i = 0; i < s->control_count; ++i) {
    const Control* c = &s->controls[i];
    if (c->enabled && fabsf(c->y - was->y) < SAME_ROW && (best < 0 || fabsf(c->x - was->x) < fabsf(s->controls[best].x - was->x))) best = i;
  }
  return best;
}

static void focus_on(int i) {
  s->focus = i;
  snprintf(s->focus_key, sizeof s->focus_key, "%s", i < 0 ? "" : s->controls[i].key);
}

// Rebuild: what can be pressed now, and PlateUi.Settle.
static void lay_out(void) {
  char key[KEY_BYTES], preferred[KEY_BYTES] = "back";
  s->control_count = 0;
  if (s->view == VIEW_SERVERS) {
    static const uint32_t COLORS[SERVERS] = {ORANGE, TEAL};
    for (int i = 0; i < s->server_count; ++i) {
      snprintf(key, sizeof key, "server:%d", s->servers[i].number);
      place(ON_SERVER, i, key, 520, 340, 960 + ((float)i - (float)(s->server_count - 1) / 2) * 580, 520, COLORS[i], 1);
      if (!i) memcpy(preferred, key, sizeof preferred);
    }
  } else if (s->view == VIEW_CATEGORIES) {
    const int count = open_server()->count, columns = count > 12 ? 5 : 4;
    const float width = columns == 5 ? 330 : 400;
    for (int i = 0; i < count; ++i) {
      snprintf(key, sizeof key, "category:%s", open_server()->categories[i].id);
      place(ON_CATEGORY, i, key, width, 124, 960 + ((float)(i % columns) - (float)(columns - 1) / 2) * (width + 24), 340 + (float)(i / columns) * 146,
            i ? PAPER : ORANGE, 1);
    }
    snprintf(preferred, sizeof preferred, "category:");
  } else if (s->view == VIEW_PLAYS) {
    const Category* c = open_category();
    for (int i = c->page * PAGE_ROWS, n = 0; n < PAGE_ROWS && i < c->count; ++i, ++n) {
      play_key(key, c->rows[i].of.score_id);
      place(ON_PLAY, i, key, 1700, 110, 960, 304 + (float)n * 118, PAPER, !s->starting);
      if (!n) memcpy(preferred, key, sizeof preferred);
    }
  }
  if (s->view == VIEW_RESULT) {
    place(ON_OK, 0, "ok", 320, 92, 960, 800, ORANGE, 1);
    snprintf(preferred, sizeof preferred, "ok");
  } else {
    place(ON_BACK, 0, "back", 300, 92, 210, 950, SLATE, !s->starting);
  }
  if (s->view == VIEW_PLAYS) {
    const Category* c = open_category();
    // 40 farther apart than upstream's, whose gap has no room for "12 / 34".
    place(ON_PREV, 0, "prev", 300, 92, 720, 950, SLATE, can_turn(c, -1) && !s->starting);
    place(ON_NEXT, 0, "next", 300, 92, 1200, 950, SLATE, can_turn(c, 1) && !s->starting);
  }

  char context[sizeof s->context];
  context_now(context);
  if (strcmp(context, s->context)) {
    memcpy(s->context, context, sizeof context);
    s->moved = 0;
  }
  if (s->starting) {  // nothing can be pressed, and what was picked keeps the focus for when it fails
    s->focus = -1;
    return;
  }
  const int kept = kept_focus(), wanted = control(preferred);
  int focus = s->moved && kept >= 0 ? kept : wanted >= 0 ? wanted : kept;
  for (int i = 0; focus < 0 && i < s->control_count; ++i)
    if (s->controls[i].enabled) focus = i;
  focus_on(focus);
}

static int accepts(const OtpvGame* g) { return s && !g->cover && !s->left && !s->starting; }

// The next one to the side, -1 or 1, in the row of the focus; -1 at its end.
static int beside(int direction) {
  const Control* here = &s->controls[s->focus];
  int best = -1;
  for (int i = 0; i < s->control_count; ++i) {
    const Control* c = &s->controls[i];
    const float along = (c->x - here->x) * (float)direction;
    if (!c->enabled || fabsf(c->y - here->y) >= SAME_ROW || along <= 0) continue;
    if (best < 0 || along < (s->controls[best].x - here->x) * (float)direction) best = i;
  }
  return best;
}

// PlateUi.MoveRow: the nearest row above (-1) or below (1), and what is nearest to `across` in it; of two as near the right one,
// which below a page is the next page.
static int in_next_row(int direction, float across) {
  const Control* here = &s->controls[s->focus];
  int best = -1;
  for (int i = 0; i < s->control_count; ++i) {
    const Control *c = &s->controls[i], *b = best < 0 ? NULL : &s->controls[best];
    const float down = (c->y - here->y) * (float)direction, nearer = b ? (b->y - c->y) * (float)direction : 0;
    if (!c->enabled || down < SAME_ROW || nearer <= -SAME_ROW) continue;
    if (!b || nearer >= SAME_ROW || fabsf(c->x - across) <= fabsf(b->x - across)) best = i;
  }
  return best;
}

// By where the controls are. It stops at the edges without a sound, as PlateUi.MoveRow and the dan courses' pages do.
static void move(OtpvGame* g, int side, int down) {
  if (s->focus < 0) return;
  const float across = strcmp(s->across_key, s->focus_key) ? s->controls[s->focus].x : s->across;
  const int to = down ? in_next_row(down, across) : beside(side);
  if (to < 0) return;
  focus_on(to);
  s->across = across;
  snprintf(s->across_key, sizeof s->across_key, "%s", down ? s->focus_key : "");
  s->moved = 1;
  s->failed = 0;
  sfx(g, OTPV_ACT_SFX_MOVE);
}

static void close_result(void) {
  s->view = VIEW_SERVERS;
  resume();
}

static void drop_questions(void) {
  for (int i = 0; s && i < s->server_count; ++i)
    for (int k = 0; k < s->servers[i].count; ++k) {
      online_replay_forget(s->servers[i].categories[k].ask);
      s->servers[i].categories[k].ask = NULL;
    }
  if (!s) return;
  online_replay_forget(s->ask);
  s->ask = NULL;
}

// The view above, on what this one was opened with.
static void back_to(View view, const char* key) {
  s->view = view;
  context_now(s->context);
  focus_key(key);
}

// One view up; from the servers, to Entry.
static void go_back(OtpvGame* g) {
  char key[KEY_BYTES];
  s->failed = 0;
  sfx(g, OTPV_ACT_SFX_MOVE);
  if (s->view == VIEW_RESULT) {
    close_result();
  } else if (s->view == VIEW_PLAYS) {
    s_resume.set = 0;  // of a page that never came: it is not to turn those of another category
    drop_page(open_category());
    snprintf(key, sizeof key, "category:%s", open_category()->id);
    back_to(VIEW_CATEGORIES, key);
  } else if (s->view == VIEW_CATEGORIES) {
    snprintf(key, sizeof key, "server:%d", open_server()->number);
    back_to(VIEW_SERVERS, key);
  } else {
    s->left = 1;
    s_resume.set = 0;
    drop_questions();
    switch_scene(g, OTPV_SCREEN_ENTRY);
  }
}

// To the page before or after, 0 without one. The focus stays in its row, or in the last one there is, or on its button.
// Past the last page that is here, a new press asks again for one that failed; a held one does not.
static int turn_page(int delta, int held) {
  Category* c = open_category();
  const int page = c->page + delta, turns = page >= 0 && page < pages_of(c);
  if (turns) {
    const Control* on = s->focus < 0 ? NULL : &s->controls[s->focus];
    char key[KEY_BYTES];
    snprintf(key, sizeof key, "%s", s->focus_key);
    if (on && on->what == ON_PLAY) {
      const int same = on->index + delta * PAGE_ROWS;
      play_key(key, c->rows[same < c->count ? same : c->count - 1].of.score_id);
    }
    c->page = page;
    context_now(s->context);
    focus_key(key);
  }
  if (turns || (delta > 0 && !(held && c->error[0]))) load_near_end(open_server(), c);
  return turns;
}

// L and R.
static void flip(OtpvGame* g, int delta, int held) {
  if (s->view != VIEW_PLAYS || !turn_page(delta, held)) return;
  s->failed = 0;
  sfx(g, OTPV_ACT_SFX_MOVE);
}

static void press(OtpvGame* g) {
  if (s->focus < 0) return;
  const Control on = s->controls[s->focus];
  s->failed = 0;
  sfx(g, OTPV_ACT_SFX_OK);
  switch (on.what) {
    case ON_SERVER:
      s->server = on.index;
      s->category = -1;
      s->view = VIEW_CATEGORIES;
      break;
    case ON_CATEGORY: open_plays(on.index); break;
    case ON_PLAY: pick(g, &open_category()->rows[on.index].of); break;
    case ON_PREV: turn_page(-1, 0); break;
    case ON_NEXT: turn_page(1, 0); break;
    case ON_OK: close_result(); break;
    case ON_BACK: go_back(g); break;
  }
}

void ghost_select_tap(OtpvGame* g, int x, int y) {
  if (!accepts(g)) return;
  s->held = 0;
  for (int i = s->control_count - 1; i >= 0; --i) {  // the one on top first
    const Control* c = &s->controls[i];
    if (!c->enabled || !panel_hit(x, y, c->x - c->w / 2, c->y - c->h / 2, c->w, c->h)) continue;
    focus_on(i);
    s->across_key[0] = 0;
    s->moved = 1;
    press(g);
    lay_out();
    return;
  }
}

// The one button that moves something now: just pressed, or still down and its time has come. The times are the clock's, so
// that a slow frame does not put off the ones after it.
static uint32_t stepping(const OtpvGame* g, uint32_t pressed) {
  static const uint32_t PAGES = OTPV_BTN_L | OTPV_BTN_R, STEPS = PAGES | OTPV_BTN_LEFT | OTPV_BTN_RIGHT | OTPV_BTN_UP | OTPV_BTN_DOWN;
  if (pressed) {
    s->held = pressed & STEPS & (~(pressed & STEPS) + 1);  // one of them
    s->step_at = s->ms + (s->held & PAGES ? PAGE_MS : HELD_MS);
    return s->held;
  }
  if (!(g->menu_held & s->held) || g->pointer.down) s->held = 0;
  if (!s->held || s->ms < s->step_at) return 0;
  s->step_at += s->held & PAGES ? PAGE_MS : STEP_MS;
  return s->held;
}

void ghost_select_update(OtpvGame* g, float dt_sec, uint32_t pressed) {
  if (!s) return;
  s->ms += dt_sec * 1000.0;
  if (!s->left) {
    if (s->ms >= s->check_at) add_servers(g);
    for (int i = 0; i < s->server_count; ++i)
      for (int k = 0; k < s->servers[i].count; ++k) take_page(&s->servers[i].categories[k]);
    run_pick(g);
  }
  if (!s || g->screen != OTPV_SCREEN_GHOST_SELECT) return;  // the battle has begun
  lay_out();
  if (!accepts(g)) {
    s->held = 0;
    return;
  }
  if (pressed & (OTPV_BTN_CROSS | OTPV_BTN_CIRCLE | OTPV_BTN_START)) {
    s->held = 0;
    if (pressed & OTPV_BTN_CROSS) go_back(g);
    else press(g);
    lay_out();
    return;
  }
  const uint32_t step = stepping(g, pressed);
  if (step & (OTPV_BTN_L | OTPV_BTN_R)) flip(g, step & OTPV_BTN_L ? -1 : 1, !pressed);
  else if (step) move(g, !!(step & OTPV_BTN_RIGHT) - !!(step & OTPV_BTN_LEFT), !!(step & OTPV_BTN_DOWN) - !!(step & OTPV_BTN_UP));
  else return;
  lay_out();
}

// ---------------------------------------------------------------- coming and going

static void drop(void) {
  if (!s) return;
  drop_questions();
  ghost_match_free(s->match);
  for (int i = 0; i < s->server_count; ++i)
    for (int k = 0; k < s->servers[i].count; ++k) free(s->servers[i].categories[k].rows);
  free(s);
  s = NULL;
}

void ghost_select_enter(OtpvGame* g) {
  static const char* const PICTURES[] = {"ghost/ghost_bg.png", "ghost/ghost_mark.png", "ghost/wisp.png", "multi/panel.png", "multi/plate.png",
                                         "multi/inset.png", "multi/focus.png", "ghost/ghost_face.png", "game/lane/lane_difficulty.png",
                                         "result/score/max_combo_ja.png", "hints/buttons.png"};
  static const char* const RESULT[] = {"ghost/vs.png", "multi/disc.png", "multi/ribbon.png"};
  static const char* const BEFORE[] = {"entry/", "ghost/ghost_board",
#ifdef OTPV_ROOMS
                                       "multi/entry_board",
#endif
                                       "about/", "pad/", "result/", "rating/", "game/"};
  for (size_t i = 0; i < sizeof BEFORE / sizeof *BEFORE; ++i) skin_evict(BEFORE[i]);
  if (g->screen != OTPV_SCREEN_ENTRY) {
    stage_shutdown();
    curtain_free();
  }
  drop();
  g->paused = 0;
  g->screen = OTPV_SCREEN_GHOST_SELECT;
  if (!s_outcome.set) s_resume.set = 0;
  s = (struct State*)calloc(1, sizeof *s);
  if (s) {
    s->server = s->category = s->focus = -1;
    if (s_outcome.set) {
      s->outcome = s_outcome.of;
      s->view = VIEW_RESULT;
    }
    add_servers(g);
    lay_out();
  }
  s_outcome.set = 0;
  for (size_t i = 0; i < sizeof PICTURES / sizeof *PICTURES; ++i) skin_get(PICTURES[i]);
  for (size_t i = 0; s && s->view == VIEW_RESULT && i < sizeof RESULT / sizeof *RESULT; ++i) skin_get(RESULT[i]);
}

void ghost_select_free(void) {
  drop();
  s_resume.set = s_outcome.set = 0;
}

void ghost_select_leave(OtpvGame* g) {
  (void)g;
  drop();
  // Its own of ghost/, not the boards of Entry, which may be read ahead already.
  static const char* const OWN[] = {"ghost/ghost_bg", "ghost/ghost_mark", "ghost/ghost_face", "ghost/wisp", "ghost/vs", "multi/",
                                    "game/lane/lane_difficulty.png", "result/score/max_combo_ja.png"};
  for (size_t i = 0; i < sizeof OWN / sizeof *OWN; ++i) skin_evict(OWN[i]);
}

// ---------------------------------------------------------------- drawing

static void panel(float x, float y, float w, float h) { sel_nineslice("multi/panel.png", x - w / 2, y - h / 2, w, h, 32, 96, 96, WHITE); }
static void inset(float x, float y, float w, float h, uint32_t color) { sel_nineslice("multi/inset.png", x - w / 2, y - h / 2, w, h, 20, 64, 64, color); }
static void icon(const char* rel, float x, float y, float w, float h, uint32_t tint) { sel_tex(rel, x - w / 2, y - h / 2, w, h, tint); }

// PlateUi.Label, drawn smaller where upstream squeezes it. `align`: -1 from x on, 0 about it, 1 up to it. INK stands on
// light plates, without an outline.
static void label(const char* text, float size, float x, float y, float max_w, uint32_t color, int align) {
  if (!*text) return;
  float w = sel_text_width(size, text);
  if (max_w > 0 && w > max_w) {
    size *= max_w / w;
    w = max_w;
  }
  sel_text_c(x - (float)align * w / 2, y, size, color, (color & 0xFFFFFFu) != (INK & 0xFFFFFFu), text);
}

static void course_icon(int course, int level, float h, float x, float y) {
  const float w = h * 132 / 96;
  char stars[16];
  sel_uv("game/lane/lane_difficulty.png", 0, (float)course / 7, 1, (float)(course + 1) / 7, x - 34 - w / 2, y - h / 2, w, h, WHITE);
  if (level <= 0) return;
  snprintf(stars, sizeof stars, "★%d", level);
  label(stars, h * 0.44f, x + w / 2 - 26, y - 2, 0, WHITE, -1);
}

// PlateUi.Counts, one after another from x on, with the result screen's words before them. Four digits each would reach
// what stands beside them, so that all are smaller then than upstream has them.
typedef enum { WORD_GOOD, WORD_OK, WORD_BAD, WORD_ROLLS, WORD_COMBO } Word;
typedef struct {
  Word word;
  int count;
} Count;
static void counts(const Count* all, int n, float x, float y, float h, float gap, float max_w) {
  static const float CELLS[][4] = {{13, 250, 42, 49}, {13, 187, 43, 47}, {12, 124, 76, 47}, {8, 63, 123, 47}, {10, 1, 204, 48}};  // from the bottom up
  char number[16];
  float room = -gap;
  for (int i = 0; i < n; ++i) {
    snprintf(number, sizeof number, "%d", all[i].count);
    room += h * CELLS[all[i].word][2] / CELLS[all[i].word][3] + 6 + sel_text_width(h * 0.84f, number) + gap;
  }
  const float k = fminf(1, max_w / room);
  h *= k;
  for (int i = 0; i < n; ++i) {
    const float *c = CELLS[all[i].word], w = h * c[2] / c[3];
    sel_uv("result/score/max_combo_ja.png", c[0] / 220, (300 - c[1] - c[3]) / 300, (c[0] + c[2]) / 220, (300 - c[1]) / 300, x, y - h / 2, w, h, WHITE);
    x += w + 6 * k;
    snprintf(number, sizeof number, "%d", all[i].count);
    label(number, h * 0.84f, x, y - 2, 0, WHITE, -1);
    x += sel_text_width(h * 0.84f, number) + gap * k;
  }
}

static void with_commas(long long value, char out[32]) {
  char digits[24];
  const int n = snprintf(digits, sizeof digits, "%lld", value < 0 ? 0 : value);
  int at = 0;
  for (int i = 0; i < n; ++i) {
    if (i && (n - i) % 3 == 0) out[at++] = ',';
    out[at++] = digits[i];
  }
  out[at] = 0;
}

static const char* count_text(const Category* c, char out[64]) {
  out[0] = 0;
  if (c->started && !c->ask && !c->error[0]) snprintf(out, 64, tr("%d 条"), c->total > 999999999 ? 999999999 : (int)c->total);
  return out;
}

// StatusNow and CategoryStatus
static const char* status_text(char out[256]) {
  out[0] = 0;
  if (s->starting) {
    snprintf(out, 256, tr("正在加载 %s 的游玩记录…"), named(s->picked.nickname));
    return out;
  }
  if (s->failed) return s->message;
  if (!s->server_count) return s->ms > CONNECT_MS ? tr("没有在线的服务器，无法进行幽灵对战。") : tr("连接中…");
  const Category* c = s->view == VIEW_PLAYS ? open_category() : NULL;
  if (!c) return out;
  if (c->ask && c->page + 1 >= pages_of(c)) return tr("加载中…");
  if (!strcmp(c->error, "SERVER_NOT_CONNECTED")) return tr("离线");
  if (!strcmp(c->error, "HTTP_404")) return tr("没有回放列表");
  if (c->error[0]) return c->error;
  return c->count ? out : c->id[0] ? tr("该分类还没有游玩记录。") : tr("该服务器还没有任何游玩记录。");
}

// Of all the server has, as far as it has told.
static int pages_in_all(const Category* c) {
  const long long told = (c->total + PAGE_ROWS - 1) / PAGE_ROWS;
  return more_to_come(c) && told > pages_of(c) ? told > 99999 ? 99999 : (int)told : pages_of(c);
}

static void draw_status(float y) {
  char text[256];
  const char* status = status_text(text);
  if (!*status) return;
  panel(960, y, 1300, 84);
  label(status, 32, 960, y - 2, 1240, WHITE, 0);
}

static void draw_heading(const char* text, const char* right) {
  panel(960, 196, 1800, 100);
  icon("ghost/wisp.png", 112, 192, 50, 61, WHITE);
  label(text, 42, 160, 192, 1100, WHITE, -1);
  label(right, 34, 1810, 194, 500, WHITE, 1);
}

static void draw_server(const Server* server, float left, float top) {
  const Category* all = &server->categories[0];
  char count[64];
  inset(left + 260, top + 262, 464, 110, white_a(0.5f));
  icon("ghost/ghost_mark.png", left + 260, top + 76, 112, 112, WHITE);
  label(server->name, 42, left + 260, top + 164, 470, INK, 0);
  label(all->ask ? tr("加载中…") : all->error[0] ? tr("离线") : count_text(all, count), 34, left + 260, top + 260, 430, INK, 0);
}

static void draw_category(const Category* c, float w, float left, float top) {
  char count[64];
  count_text(c, count);
  label(c->id[0] ? c->title : tr("全部"), 36, left + w / 2, top + (count[0] ? 44 : 58), w - 40, INK, 0);
  label(count, 24, left + w / 2, top + 90, w - 40, with_alpha(INK, 0.75f), 0);
}

static void draw_play(const Row* row, float left, float top) {
  const OnlineReplay* r = &row->of;
  char score[32];
  icon("ghost/ghost_face.png", left + 64, top + 48, 80, 80, WHITE);
  label(named(r->nickname), 32, left + 122, top + 30, 330, INK, -1);
  label(row->day, 22, left + 122, top + 68, 330, with_alpha(INK, 0.6f), -1);
  label(r->title, 34, left + 480, top + (r->subtitle[0] ? 30 : 46), 560, INK, -1);
  label(r->subtitle, 22, left + 480, top + 68, 560, with_alpha(INK, 0.6f), -1);
  course_icon(r->course, r->level, 62, left + 1150, top + 47);
  with_commas(r->score, score);
  label(score, 38, left + 1660, top + 28, 300, INK, 1);
  counts((const Count[]){{WORD_GOOD, r->good}, {WORD_OK, r->ok}, {WORD_BAD, r->bad}}, 3, left + 1392, top + 68, 26, 12, 292);
}

static void draw_controls(void) {
  for (int i = 0; i < s->control_count; ++i) {
    static const SliceBorder PLATE = {32, 30, 32, 36};  // plate.png.meta
    const Control* c = &s->controls[i];
    const float left = c->x - c->w / 2, top = c->y - c->h / 2;
    sel_sliced("multi/plate.png", left, top, c->w, c->h, PLATE, 96, 96, c->color);
    if (i == s->focus) sel_nineslice("multi/focus.png", left - 17, top - 19, c->w + 34, c->h + 34, 44, 120, 120, WHITE);
    switch (c->what) {
      case ON_SERVER: draw_server(&s->servers[c->index], left, top); break;
      case ON_CATEGORY: draw_category(&open_server()->categories[c->index], c->w, left, top); break;
      case ON_PLAY: draw_play(&open_category()->rows[c->index], left, top); break;
      case ON_BACK: label(TRC("board", "返回"), 38, c->x, c->y - 3, c->w - 36, INK, 0); break;
      case ON_PREV: label(tr("上一页"), 34, c->x, c->y - 3, c->w - 36, INK, 0); break;
      case ON_NEXT: label(tr("下一页"), 34, c->x, c->y - 3, c->w - 36, INK, 0); break;
      case ON_OK: label(TRC("plate", "确定"), 40, c->x, c->y - 3, c->w - 36, INK, 0); break;
    }
  }
}

static void draw_side(const GhostOutcome* o, int player, float y, int rank) {
  static const char* const CROWNS[] = {"multi/crown_clear.png", "multi/crown_fc.png", "multi/crown_dfc.png"};
  static const SliceBorder RIBBON = {48, 0, 48, 0};  // ribbon.png.meta
  const GhostSide* r = player ? &o->player : &o->ghost;
  const char* name = player ? named(o->player_name) : o->ghost_name[0] ? o->ghost_name : tr("幽灵");
  const int draw = o->player.score == o->ghost.score, won = !draw && player == (o->player.score > o->ghost.score);
  char text[32];
  inset(960, y, 1620, 106, player ? OTPV_RGBA(255, 230, 115, 82) : white_a(0.1f));
  icon("multi/disc.png", 200, y, 74, 74, rank == 1 ? OTPV_RGB(255, 212, 51) : OTPV_RGB(209, 219, 235));
  snprintf(text, sizeof text, "%d", rank);
  label(text, 38, 200, y - 2, 0, INK, 0);
  if (player) {  // PlateUi.Avatar: the first letter, on the first place's colour
    char first[8] = {0};
    int n = 1;
    while ((name[n] & 0xC0) == 0x80 && n < 4) ++n;
    memcpy(first, name, (size_t)n);
    first[0] = (char)toupper((unsigned char)first[0]);
    icon("multi/disc.png", 290, y, 74, 74, OTPV_RGB(255, 89, 54));
    label(first, 37, 290, y - 2.2f, 0, WHITE, 0);
  } else {
    icon("ghost/ghost_face.png", 290, y, 74, 74, WHITE);
  }
  label(name, 34, 344, y - 2, 300, WHITE, -1);
  course_icon(r->course, r->level, 72, 770, y);
  with_commas(r->score, text);
  label(text, 46, 1120, y - 2, 230, WHITE, 1);
  counts((const Count[]){{WORD_GOOD, r->good}, {WORD_OK, r->ok}, {WORD_BAD, r->bad}}, 3, 1146, y - 20, 36, 16, 344);
  counts((const Count[]){{WORD_COMBO, r->max_combo}, {WORD_ROLLS, r->rolls}}, 2, 1146, y + 22, 30, 18, 344);
  if (r->crown >= 1 && r->crown <= 3) icon(CROWNS[r->crown - 1], 1530, y, 68, 60, WHITE);
  if (!won && !draw) return;
  sel_sliced("multi/ribbon.png", 1688 - 86, y - 29, 172, 58, RIBBON, 160, 64, won ? OTPV_RGB(255, 212, 51) : SLATE);
  label(won ? "WIN" : "DRAW", 22, 1688, y - 6, 100, INK, 0);
}

static void draw_result(void) {
  const GhostOutcome* o = &s->outcome;
  const int draw = o->player.score == o->ghost.score, first = o->player.score >= o->ghost.score;
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, OTPV_RGBA(0, 0, 0, 128));
  panel(960, 540, 1700, 700);
  icon("ghost/vs.png", 330, 268, 192, 120, WHITE);
  label(tr("对战结果"), 54, 960, 250, 700, WHITE, 0);
  label(o->title, 34, 960, 314, 1100, GOLD, 0);
  draw_side(o, 1, first ? 430 : 556, first ? 1 : 2);
  draw_side(o, 0, first ? 556 : 430, !first || draw ? 1 : 2);
}

static void draw_keys(void) {
  const Category* c = s->view == VIEW_PLAYS ? open_category() : NULL;
  Hint keys[4];
  int n = 0;
  if (s->view != VIEW_RESULT) keys[n++] = (Hint){HINT_DPAD, HINT_STICK, tr("选择"), 0};
  if (c && (can_turn(c, -1) || can_turn(c, 1))) keys[n++] = (Hint){HINT_L, HINT_R, tr("翻页"), 0};
  keys[n++] = (Hint){HINT_CIRCLE, HINT_NONE, tr("确定"), 0};
  keys[n++] = (Hint){HINT_CROSS, HINT_NONE, tr("返回"), 0};
  hints_line(keys, n, 960, 1048, WHITE, s->starting ? 0.45f : 1);  // nothing is taken then
}

void ghost_select_draw(const OtpvGame* g) {
  (void)g;
  sel_tex("ghost/ghost_bg.png", 0, 0, 1920, 1080, WHITE);
  if (!s) return;
  icon("ghost/ghost_mark.png", 92, 76, 112, 112, WHITE);
  label(tr("幽灵对战"), 58, 164, 74, 0, WHITE, -1);
  draw_keys();
  char text[224], count[64];
  switch (s->view) {
    case VIEW_SERVERS: draw_heading(tr("选择服务器"), ""); break;
    case VIEW_CATEGORIES:
      snprintf(text, sizeof text, "%s　%s", open_server()->name, tr("选择分类"));
      draw_heading(text, "");
      break;
    case VIEW_PLAYS: {
      const Category* c = open_category();
      snprintf(text, sizeof text, "%s　›　%s", open_server()->name, c->id[0] ? c->title : tr("全部"));
      draw_heading(text, count_text(c, count));
      break;
    }
    case VIEW_RESULT: draw_result(); break;
  }
  draw_controls();
  if (s->view == VIEW_SERVERS) draw_status(800);
  if (s->view == VIEW_PLAYS) {
    const Category* c = open_category();
    snprintf(text, sizeof text, "%d / %d", c->page + 1, pages_in_all(c));
    label(text, 36, 960, 948, 170, WHITE, 0);
    draw_status(c->count ? 866 : 560);
  }
}
