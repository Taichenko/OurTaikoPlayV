#include "friends.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dan.h"
#include "draw.h"
#include "game_parts.h"
#include "lang.h"
#include "pictures.h"
#include "second_seat.h"
#include "skin.h"
#include "text.h"

#define CARDS 3
#define IN_SEC 0.3
#define HOLD_SEC 5.0
#define OUT_SEC 0.4
#define KEEP_SEC 600.0  // a friend who came during a play is worth a card afterwards for so long
#define KEPT 32
#define CARD_W 460.0f
#define CARD_H 116.0f
#define MARGIN 28.0f
#define GAP 12.0f
#define PICTURE 84.0f
#define MIDDLE_X ((CARD_H - PICTURE) / 2 + PICTURE / 2)
#define TEXT_X (MIDDLE_X + PICTURE / 2 + 18)
#define TEXT_W (CARD_W - CARD_H - 18 - 20)
#define PLATE OTPV_RGBA(23, 28, 41, 245)
#define PLATE_ART "multi/plate.png"
#define ONLINE_BLUE OTPV_RGB(87, 204, 240)
#define GAME_GREEN OTPV_RGB(163, 219, 77)
#define QUIET OTPV_RGB(204, 214, 230)
// PresenceScenes, in seconds
#define HOLD_SLACK 60
#define HOLD_UNKNOWN 600
#define HOLD_DAN 900

typedef struct {
  PresenceNews who;  // the first of them once it stands for several
  int count;
  double born;
  float lift;        // above its place at the bottom; it follows its place in the stack
  int whole;         // its plate and its characters are there, and it can come
} Card;

static struct {
  double now;
  int screen;  // and 1, so that 0 is none yet
  PresenceActivity activity;
  Card cards[CARDS];  // the oldest first, which is the bottom one
  int card_count;
  struct { PresenceNews who; double at; } kept[KEPT];
  int kept_count;
} s;

// PresenceScenes.IsBusy: nothing comes over a play, the loading before it or the result after it.
static int busy(int screen) {
  return screen == OTPV_SCREEN_PLAY || screen == OTPV_SCREEN_LOADING || screen == OTPV_SCREEN_DAN_LOADING ||
         screen == OTPV_SCREEN_RESULT || screen == OTPV_SCREEN_DAN_RESULT;
}

static const char* source_of(int server) { return server == 1 ? "fanmade" : server == 2 ? "official" : ""; }

static void of_dan(const OtpvGame* g, PresenceActivity* out) {
  const DanCourse* course = g->dan ? g->dan->course : NULL;
  if (!course || !course->server) return;
  snprintf(out->source, sizeof out->source, "%s", source_of(course->server));
  snprintf(out->dan, sizeof out->dan, "%.32s", course->id);
}

static void of_song(const OtpvGame* g, PresenceActivity* out) {
  static const char* const COURSES[] = {"Easy", "Normal", "Hard", "Oni", "Edit"};
  const OtpvSongEntry* song = song_played(g);
  if (!song) return;
  if (song->server) {
    snprintf(out->source, sizeof out->source, "%s", source_of(song->server));
    snprintf(out->chart, sizeof out->chart, "%s", song->online_id);
  }
  const OtpvSeat* const lead = &g->seats[0];  // whose account it is
  const int course = lead->chart.course_id;
  if (lead->has_chart && course >= 0 && course < 5) snprintf(out->course, sizeof out->course, "%s", COURSES[course]);
  const char* const beside = in_round(g) ? "multi" : g->second ? g->second->activity : NULL;
  snprintf(out->mode, sizeof out->mode, "%s", beside ? beside : g->practice_mode ? "practice" : "single");
}

void friends_activity(const OtpvGame* g, PresenceActivity* out) {
  // Only the way into another: the player is still at what they did, and the play says the rest.
  if (g->screen == OTPV_SCREEN_LOADING || g->screen == OTPV_SCREEN_DAN_LOADING) return;
  memset(out, 0, sizeof *out);
  const char* kind = "menu";
  switch (g->screen) {
    case OTPV_SCREEN_SELECT:
#ifdef OTPV_ROOMS
      if (g->remote.pick) { kind = "remote_room"; break; }
      if (g->room_select.on) { kind = "multi_room"; break; }  // PresenceTracker
#endif
      // fall through
    case OTPV_SCREEN_GHOST_SELECT: kind = "song_select"; break;
    case OTPV_SCREEN_ROOM: kind = "multi_room"; break;
    case OTPV_SCREEN_REMOTE: kind = "remote_room"; break;
    case OTPV_SCREEN_DAN_SELECT: kind = "dan"; break;
    case OTPV_SCREEN_DAN_RESULT:
      kind = "dan";
      of_dan(g, out);
      break;
    case OTPV_SCREEN_PLAY:
      if (g->dan_mode) {
        kind = "dan";
        of_dan(g, out);
        out->hold_sec = HOLD_DAN;
      } else {
        kind = "playing";
        of_song(g, out);
        out->hold_sec = g->music_sec > 0 ? (int)ceil(g->music_sec) + HOLD_SLACK : HOLD_UNKNOWN;
      }
      break;
    case OTPV_SCREEN_RESULT:
      kind = "result";
      of_song(g, out);
      break;
    default: break;
  }
  snprintf(out->kind, sizeof out->kind, "%s", kind);
}

// ---------------------------------------------------------------- the stack

static float place(int i) { return (float)i * (CARD_H + GAP); }

static void show(const PresenceNews* who) {
  if (s.card_count == CARDS) {  // the top one stands for them too, and holds its whole time again
    Card* top = &s.cards[CARDS - 1];
    ++top->count;
    if (s.now - top->born > IN_SEC) top->born = s.now - IN_SEC;
    return;
  }
  s.cards[s.card_count] = (Card){*who, 1, s.now, place(s.card_count), 0};
  ++s.card_count;
}

static void keep(const PresenceNews* who) {
  int n = 0;
  for (int i = 0; i < s.kept_count; ++i)  // told of again meanwhile: once, as they came last
    if (strcmp(s.kept[i].who.id, who->id)) s.kept[n++] = s.kept[i];
  if (n == KEPT) memmove(s.kept, s.kept + 1, (size_t)--n * sizeof s.kept[0]);
  s.kept[n].who = *who;
  s.kept[n].at = s.now;
  s.kept_count = n + 1;
}

void friends_came(const PresenceNews* news) {
  if (news->picture[0]) {
    for (int i = 0; i < s.card_count; ++i)
      if (!strcmp(s.cards[i].who.id, news->id)) memcpy(s.cards[i].who.picture, news->picture, sizeof news->picture);
    for (int i = 0; i < s.kept_count; ++i)
      if (!strcmp(s.kept[i].who.id, news->id)) memcpy(s.kept[i].who.picture, news->picture, sizeof news->picture);
  } else if (busy(s.screen - 1)) {
    keep(news);
  } else {
    show(news);
  }
}

static int is_whole(const Card* c);

void friends_update(const OtpvGame* g, float dt_sec) {
  s.now += dt_sec;
  if (s.screen != (int)g->screen + 1) {
    s.screen = (int)g->screen + 1;
    friends_activity(g, &s.activity);
    if (!s.activity.kind[0]) snprintf(s.activity.kind, sizeof s.activity.kind, "menu");
    presence_set(&s.activity);
    if (busy(g->screen)) s.card_count = 0;
  }
  PresenceNews news;
  while (presence_take(&news)) friends_came(&news);
  if (s.kept_count && !busy(g->screen) && !g->cover) {
    for (int i = 0; i < s.kept_count; ++i)
      if (s.now - s.kept[i].at <= KEEP_SEC) show(&s.kept[i].who);
    s.kept_count = 0;
  }
  int n = 0;
  for (int i = 0; i < s.card_count; ++i)
    if (!s.cards[i].whole && !(s.cards[i].whole = is_whole(&s.cards[i]))) s.cards[i].born = s.now;
  for (int i = 0; i < s.card_count; ++i)
    if (s.now - s.cards[i].born < IN_SEC + HOLD_SEC + OUT_SEC) s.cards[n++] = s.cards[i];
  s.card_count = n;
  for (int i = 0; i < n; ++i) {
    float* lift = &s.cards[i].lift;
    *lift += (place(i) - *lift) * (1 - expf(-12 * dt_sec));
    if (fabsf(*lift - place(i)) < 0.5f) *lift = place(i);
  }
}

void friends_forget(void) { memset(&s, 0, sizeof s); }
int friends_kept(void) { return s.kept_count; }

// ---------------------------------------------------------------- drawing

static double shown(const Card* c) {
  const double age = s.now - c->born;
  if (age < IN_SEC) return fmax(0, age / IN_SEC);
  if (age < IN_SEC + HOLD_SEC) return 1;
  return fmax(0, 1 - (age - IN_SEC - HOLD_SEC) / OUT_SEC);
}

static const char* name_of(const Card* c) {
  const char* name = c->who.name;
  return name[strspn(name, " ")] ? name : tr("玩家");
}

static void texts(const Card* c, char* name, char* line, size_t size) {
  if (c->count == 1) {
    snprintf(name, size, "%s", name_of(c));
    snprintf(line, size, "%s", c->who.game ? tr("开始游戏了") : tr("上线了"));
  } else {
    snprintf(name, size, tr("%d 位好友上线了"), c->count);
    snprintf(line, size, tr("%s 等"), name_of(c));
  }
}

int friends_shown(int card, char* name, char* line, int size) {
  if (card < 0 || card >= s.card_count) return 0;
  texts(&s.cards[card], name, line, (size_t)size);
  return s.cards[card].count;
}

// A text wider than its room is drawn smaller, as everywhere here; upstream's is drawn narrower.
static float fit(float size, float room, const char* text) {
  const float w = sel_text_width(size, text);
  return (w > room ? size * room / w : size) * 0.5f;
}

static void draw_line(float x, float cy, float size, float room, uint32_t color, const char* text) {
  text_draw(DSX(x), DSY(cy), fit(size, room, text), color, 1, text);
}

// What stands in the frame where there is no picture.
static void initial(const Card* c, const char* name, char* out, size_t size) {
  if (c->count > 1) {
    snprintf(out, size, "+%d", c->count);
    return;
  }
  int n = 1;
  while ((name[n] & 0xC0) == 0x80 && n < 4) ++n;
  snprintf(out, size, "%.*s", n, name);
  out[0] = (char)toupper((unsigned char)out[0]);
}

// Nothing is read or made for a card while it is seen, nor does it come with letters missing.
static int is_whole(const Card* c) {
  char name[192], line[192], first[16];
  texts(c, name, line, sizeof name);
  initial(c, name, first, sizeof first);
  return skin_want(PLATE_ART) & text_ahead(fit(PICTURE / 2, PICTURE - 16, first), 1, first) & text_ahead(fit(32, TEXT_W, name), 1, name) &
         text_ahead(fit(24, TEXT_W, line), 1, line);
}

static void draw_card(const Card* c) {
  const float left = 1 - (float)shown(c), in = 1 - left * left * left;  // CubicOut
  const float x = 1920 - MARGIN - CARD_W, y = 1080 - MARGIN - CARD_H - c->lift + (1 - in) * (CARD_H + MARGIN);
  const uint32_t accent = c->count == 1 && c->who.game ? GAME_GREEN : ONLINE_BLUE;
  sel_nineslice(PLATE_ART, x, y, CARD_W, CARD_H, 32, 96, 96, with_alpha(PLATE, in));
  sel_nineslice(PLATE_ART, x + MIDDLE_X - PICTURE / 2, y + (CARD_H - PICTURE) / 2, PICTURE, PICTURE, 32, 96, 96, with_alpha(accent, in));
  char name[192], line[192];
  texts(c, name, line, sizeof name);
  text_moving(in < 1 || c->lift != place((int)(c - s.cards)));
  const float side = PICTURE - 8;
  GfxTexture* picture = c->count == 1 && c->who.picture[0] ? pictures_get(c->who.picture, (int)DSW(side), 0) : NULL;
  if (picture) {  // its middle square
    const float w = (float)gfx_texture_width(picture), h = (float)gfx_texture_height(picture), part = fminf(w, h);
    gfx_texture_draw_uv(picture, (w - part) / 2, (h - part) / 2, part, part, DSX(x + MIDDLE_X - side / 2), DSY(y + (CARD_H - side) / 2), DSW(side), DSH(side),
                        white_a(in));
  } else {
    char first[16];
    initial(c, name, first, sizeof first);
    const float w = fminf(sel_text_width(PICTURE / 2, first), PICTURE - 16);
    draw_line(x + MIDDLE_X - w / 2, y + CARD_H / 2, PICTURE / 2, PICTURE - 16, white_a(in), first);
  }
  draw_line(x + TEXT_X, y + CARD_H / 2 - 20, 32, TEXT_W, with_alpha(accent, in), name);
  draw_line(x + TEXT_X, y + CARD_H / 2 + 22, 24, TEXT_W, with_alpha(QUIET, in), line);
  text_moving(0);
}

void friends_draw(void) {
  for (int i = 0; i < s.card_count; ++i)
    if (s.cards[i].whole) draw_card(&s.cards[i]);
}
