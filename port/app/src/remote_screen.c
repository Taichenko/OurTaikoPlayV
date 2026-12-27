#include "remote_screen.h"

#ifdef OTPV_ROOMS

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "curtain.h"
#include "draw.h"
#include "game_parts.h"
#include "grpc_line.h"
#include "hints.h"
#include "lang.h"
#include "remote_load.h"
#include "remote_play.h"
#include "settings.h"
#include "skin.h"

#define SEATS 2
#define CARD_Y 868.0f
#define CENTRE_W 820.0f
#define MEETING_SEC 3.0f  // MeetingSeconds
#define IDLE_WARNING_SEC 60

// ---------------------------------------------------------------- pictures

static const char* const PICTURES[] = {"remote/remote_bg.png", "remote/remote_mark.png", "remote/remote_ring.png", "remote/remote_seat.png",
                                       "multi/panel.png", "multi/plate.png", "multi/focus.png", "multi/inset.png", "multi/bubble.png", "multi/open.png",
                                       "multi/lock.png", "multi/mark.png", "game/lane/lane_difficulty.png"};
const char* remote_screen_picture(int i) { return i >= 0 && i < (int)(sizeof PICTURES / sizeof *PICTURES) ? PICTURES[i] : NULL; }

int remote_screen_ready(void) {
  int ready = 1;
  for (int i = 0; remote_screen_picture(i); ++i) ready &= skin_want(remote_screen_picture(i));
  return ready;
}

// ---------------------------------------------------------------- the session

static int phase_of(const RemoteState* s) { return s->has_room ? s->room.phase : REMOTE_NO_PHASE; }
static int is_open(const RemoteState* s) { return s->status != REMOTE_OUT; }
static int is_over(const RemoteState* s) { return s->status == REMOTE_OUT && s->code[0]; }  // Closed, and not forgotten yet
static int can_join(const RemoteScreen* r) { return !r->signing_in && !is_open(r->now); }

// Follow: another session, of which nothing has been said yet.
static void anew(RemoteScreen* r) {
  r->in_session = r->met = r->draining = r->was_reconnecting = r->pending = r->launched = 0;
  r->told_in = REMOTE_NO_PHASE;
  r->meeting = 0;
  r->failure[0] = r->song_id[0] = r->chosen_for[0] = 0;
  r->has_song = 0;
  r->course = -1;
}

void remote_screen_forget(RemoteScreen* r) {
  remote_forget();
  r->now = remote_look();
  anew(r);
}

void remote_screen_say(RemoteScreen* r, const char* text) { room_toast_say(&r->toast, text); }

// Tell: of the step the room is at now, which it may have come to with it.
static void tell(RemoteScreen* r, const char* text) {
  r->told_in = phase_of(r->now);
  remote_screen_say(r, text);
}

int remote_screen_ask_leave(RemoteScreen* r) {
  if (!room_sure(&r->sure, &r->toast, "leave", tr("再按一次离开房间。"))) return 0;
  r->toast.left = 0;
  remote_leave();
  return 1;
}

static void take_event(RemoteScreen* r, const RemoteEvent* e) {
  char text[sizeof r->failure];
  switch (e->kind) {
    case REMOTE_ENTERED: r->sounds |= REMOTE_SOUND_JOINED; break;
    case REMOTE_LOAD:
      r->failure[0] = 0;
      r->pending = r->now->play.round;
      r->sounds |= REMOTE_SOUND_STARTED;
      break;
    case REMOTE_NOTICE:
      remote_notice_text(e, r->now->seat, text, sizeof text);
      if (!strcmp(e->code, "DRAINING")) r->draining = 1;
      // A round that came to nothing leads back to the setup, where the song's card says why for as long as it stands.
      if (!strcmp(e->code, "DRAINING") || !strcmp(e->code, "SONG_UNAVAILABLE") || !strcmp(e->code, "NOT_CHOOSER")) remote_screen_say(r, text);
      else snprintf(r->failure, sizeof r->failure, "%s", text);
      break;
    default: break;  // a partner who leaves a room of two ends it
  }
}

// Song: whether this game can have the room's song, looked for again when either is another.
static void find_song(RemoteScreen* r) {
  const RemoteState* s = r->now;
  char id[sizeof r->song_id] = "";
  if (s->has_room && s->room.has_song && s->room.song.chart[0]) snprintf(id, sizeof id, "%s/%s", s->room.song.source, s->room.song.chart);
  const int same = !strcmp(id, r->song_id);
  if (same && r->song_looked == s->rooms && r->song_listed == r->songs) return;
  if (!same) r->failure[0] = 0;
  if (same && r->has_song && r->song_listed == r->songs) {
    r->song_looked = s->rooms;
    return;
  }
  const char* why;
  const OtpvSongEntry* song = id[0] ? remote_song(s, r->songs, r->song_count, &why) : NULL;
  memcpy(r->song_id, id, sizeof id);
  r->song_looked = s->rooms;
  r->song_listed = r->songs;
  r->has_song = song != NULL;
  snprintf(r->title, sizeof r->title, "%s", song && song->title[0] ? song->title : s->room.song.title);
  snprintf(r->subtitle, sizeof r->subtitle, "%s", visible_subtitle(song ? song->subtitle : s->room.song.subtitle));
}

void remote_screen_follow(RemoteScreen* r, float dt_sec) {
  RemoteEvent e;
  const RemoteState* s = r->now = remote_play_on() ? remote_play_now() : remote_look();
  room_sure_update(&r->sure, dt_sec);
  room_toast_update(&r->toast, dt_sec);
  while (remote_take(&e)) take_event(r, &e);
  if (is_open(s)) {
    r->in_session = 1;
  } else if (r->in_session) {
    r->in_session = 0;
    r->pending = 0;
    // The room and the result say themselves why it closed, song select is left for the room, and the play goes on under
    // this.
    if (is_over(s) && strcmp(s->code, "PARTNER_LEFT") && r->in_play) {
      char text[sizeof r->failure];
      remote_error_text(s->code, text, sizeof text);
      tell(r, text);
    }
  }
  if (!is_open(s) && !is_over(s)) return;
  find_song(r);
  // Back in a room that is past its first song's choosing, the game having been closed meanwhile: they have met.
  if (phase_of(s) > REMOTE_SELECT || (phase_of(s) == REMOTE_SELECT && !remote_partner(s))) r->met = 1;
  if (r->told_in != phase_of(s)) {  // what was said of one step of the room is over with it
    r->told_in = phase_of(s);
    r->toast.left = 0;
  }
  // The notice of it went to nobody when the player was cut off: the room they came back to is all there is.
  if (r->launched && s->play.round == r->launched && s->play.voided) {
    const RemoteEvent voided = {.kind = REMOTE_NOTICE, .code = "START_VOIDED", .seat = -1};
    r->launched = 0;
    if (!r->failure[0]) remote_notice_text(&voided, s->seat, r->failure, sizeof r->failure);
  }
  const int reconnecting = s->status == REMOTE_RECONNECTING;
  if (r->was_reconnecting && is_open(s) && !reconnecting) remote_screen_say(r, tr("已重新连上。"));
  r->was_reconnecting = reconnecting;
}

int remote_idle_seconds(const RemoteState* s, double now) {
  if (!is_open(s) || !s->has_room || s->room.phase == REMOTE_LOADING) return -1;
  const int64_t left = remote_left_ms(s, now);
  return left < 0 || left > IDLE_WARNING_SEC * 1000 ? -1 : (int)((left + 999) / 1000);
}

void remote_idle_text(const RemoteState* s, double now, char* out, size_t size) {
  const int left = remote_idle_seconds(s, now);
  out[0] = 0;
  if (left >= 0) snprintf(out, size, tr("再过 %d 秒没有操作，房间就会关闭。"), left);
}

// ---------------------------------------------------------------- the way into a room, and out

// Open
static void open_room(RemoteScreen* r) {
  remote_screen_forget(r);
  const int begun = r->way == REMOTE_BY_NUMBER ? remote_join(r->number) : r->way == REMOTE_BY_ROOM ? remote_create_private() : remote_quick_match();
  r->now = remote_look();
  r->in_session = is_open(r->now);
  if (!begun) remote_error_text("CONNECTION_LOST", r->message, sizeof r->message);
}

static void sign_in(RemoteScreen* r, const char* code) {
  r->asked_to_sign_in = r->signing_in = 1;
  snprintf(r->asked_for, sizeof r->asked_for, "%s", code);
  r->wish = REMOTE_WISH_SIGN_IN;
}

static void join(RemoteScreen* r, int way) {
  if (!can_join(r)) return;
  r->way = way;
  snprintf(r->number, sizeof r->number, "%s", way == REMOTE_BY_NUMBER ? r->pad.digits : "");
  r->joins = 1;
  r->asked_to_sign_in = 0;
  r->message[0] = 0;
  if (remote_signed_in()) open_room(r);
  else sign_in(r, "SIGN_IN_REQUIRED");
}

void remote_screen_signed_in(RemoteScreen* r, int joined) {
  if (!r->signing_in || r->has_left) return;
  r->signing_in = 0;
  if (joined && remote_signed_in()) open_room(r);
  else remote_error_text(r->asked_for, r->message, sizeof r->message);
}

// TakeEnd: a way in that came to nothing, or the player's own leaving, leads back to where the player chose it. After the
// two have met the screen says how the room ended.
static void take_end(RemoteScreen* r) {
  char code[ROOM_CODE];
  if (!is_over(r->now) || (r->now->has_met && strcmp(r->now->code, "LEFT"))) return;
  memcpy(code, r->now->code, sizeof code);
  remote_screen_forget(r);
  if (!r->asked_to_sign_in && r->joins && (!strcmp(code, "AUTH_REQUIRED") || !strcmp(code, "SIGN_IN_REQUIRED"))) sign_in(r, code);
  else remote_error_text(code, r->message, sizeof r->message);
}

static void to_menu(RemoteScreen* r) {
  r->entering = 0;
  r->message[0] = 0;
  remote_screen_forget(r);
  memset(&r->pad, 0, sizeof r->pad);
}

static void go_out(RemoteScreen* r) {
  if (!can_join(r)) return;
  r->has_left = 1;
  remote_screen_forget(r);
  r->wish = REMOTE_WISH_LEAVE;
}

static void back(RemoteScreen* r) {
  switch (r->view) {
    case REMOTE_VIEW_MENU: go_out(r); break;
    case REMOTE_VIEW_CODE:
      if (can_join(r)) { to_menu(r); break; }
      // fall through
    case REMOTE_VIEW_CONNECTING:
    case REMOTE_VIEW_WAITING: remote_leave(); break;
    case REMOTE_VIEW_LEAVING: break;
    case REMOTE_VIEW_ENDED: to_menu(r); break;
    default: remote_screen_ask_leave(r); break;
  }
}

// ---------------------------------------------------------------- the setup

// Whether there is anything to choose: a song this game can play, and what its courses are.
static int has_chart(const RemoteScreen* r) { return r->has_song && r->now->block_count > 0; }
static int own_setup(const RemoteScreen* r, RemoteSetup* out) {
  const RemoteOptions* o = &r->options;
  return r->course >= 0 && remote_setup_for(r->now, r->now->blocks, r->now->block_count, r->course, o->speed, o->inverse, o->display, o->random, out);
}
static void send(RemoteScreen* r, int ready) {
  RemoteSetup setup;
  if (own_setup(r, &setup)) remote_set_setup(&setup, ready);
}

// TakeSetup: once for a song of a round, what the room already has for this player, or what they usually play.
static void take_setup(RemoteScreen* r) {
  const RemoteState* s = r->now;
  int courses[OTPV_MAX_COURSES];
  if (!has_chart(r)) {
    r->chosen_for[0] = 0;
    r->course = -1;
    return;
  }
  if (!strcmp(r->chosen_for, r->song_id) && r->chosen_round == s->room.round) return;
  memcpy(r->chosen_for, r->song_id, sizeof r->chosen_for);
  r->chosen_round = s->room.round;
  const RemoteMember* me = remote_me(s);
  const RemoteSetup* had = me && me->has_setup ? &me->setup : NULL;
  r->options = r->defaults;
  r->course = remote_course_of(s, had);
  if (r->course >= 0) {
    r->options = (RemoteOptions){had->speed, had->inverse, had->display, had->random};
    return;
  }
  r->course = remote_start_course(courses, remote_courses(s, courses), r->last_course);
  send(r, 0);
}

static int is_ready(const RemoteState* s) {
  const RemoteMember* me = remote_me(s);
  return me && me->ready;
}
static int can_choose(const RemoteScreen* r) { return r->view == REMOTE_VIEW_SETUP && r->course >= 0 && !is_ready(r->now); }

// 0 for a key that is none of the setup's.
static int press_setup(RemoteScreen* r, const char* key) {
  RemoteOptions* const o = &r->options;
  if (!strcmp(key, "ready")) {
    if (r->view == REMOTE_VIEW_SETUP && r->course >= 0) send(r, !is_ready(r->now));
    return 1;
  }
  if (!strcmp(key, "change")) {
    remote_unpick_song();
    return 1;
  }
  const int course = !strncmp(key, "course:", 7) ? key[7] - '0' : -1;
  if (course < 0 && strcmp(key, "speed-") && strcmp(key, "speed+") && strcmp(key, "inverse") && strcmp(key, "display") && strcmp(key, "random")) return 0;
  if (!can_choose(r)) return 1;
  if (course >= 0) r->course = r->last_course = course;
  else if (!strcmp(key, "speed-")) o->speed = option_step_speed(o->speed, -1);
  else if (!strcmp(key, "speed+")) o->speed = option_step_speed(o->speed, 1);
  else if (!strcmp(key, "inverse")) o->inverse = !o->inverse;
  else if (!strcmp(key, "display")) o->display = !o->display;
  else o->random = (o->random + 1) % 3;
  send(r, 0);
  return 1;
}

// ---------------------------------------------------------------- what can be pressed

static int part(Plates* ui, int plate) {
  if (plate >= 0) ui->plates[plate].part = 1;
  return plate;
}
static void place_leave(Plates* ui, float x, float y) { plates_text_button(ui, "leave", 380, 92, x, y, PLATE_ROSE, tr("离开房间"), 36, 1); }

static const char* place_setup(RemoteScreen* r) {
  Plates* ui = &r->ui;
  const int ready = is_ready(r->now), chooser = remote_is_chooser(r->now), chart = has_chart(r);
  if (chart) {
    int courses[OTPV_MAX_COURSES];
    char key[16];
    const int n = remote_courses(r->now, courses);
    for (int i = 0; i < n; ++i) {
      snprintf(key, sizeof key, "course:%d", courses[i]);
      part(ui, plates_button(ui, key, 150, 132, 960 + ((float)i - (float)(n - 1) / 2) * 162, 480, courses[i] == r->course ? PLATE_GOLD : PLATE_SLATE, !ready));
    }
    const RemoteOptions* o = &r->options;
    plates_text_button(ui, "speed-", 80, 88, 600, 634, PLATE_TEAL, "-", 48, !ready);
    plates_text_button(ui, "speed+", 80, 88, 830, 634, PLATE_TEAL, "+", 48, !ready);
    part(ui, plates_button(ui, "inverse", 148, 116, 965, 634, o->inverse ? PLATE_GOLD : PLATE_PAPER, !ready));
    part(ui, plates_button(ui, "display", 148, 116, 1125, 634, o->display ? PLATE_GOLD : PLATE_PAPER, !ready));
    part(ui, plates_button(ui, "random", 148, 116, 1285, 634, o->random ? PLATE_GOLD : PLATE_PAPER, !ready));
    plates_text_button(ui, "ready", 480, 104, 960, 806, ready ? PLATE_SLATE : PLATE_ORANGE, ready ? tr("取消准备") : TRC("remote button", "准备好了"), 46, 1);
  }
  if (chooser) plates_text_button(ui, "change", 380, 84, 760, 920, PLATE_VIOLET, tr("换一首"), 34, !ready);  // only who picked it can put it back
  place_leave(ui, chooser ? 1160 : 960, 920);
  return chart ? "ready" : chooser ? "change" : "leave";
}

// The song comes with the partner's pick: its characters are asked for, and what was up stays until they are there.
#define TITLE_WAIT_SEC 0.5f
static int title_there(const RemoteScreen* r) {
  return plate_label_ahead(r->title, 50, CENTRE_W - 80, 1) & plate_label_ahead(r->subtitle, 28, CENTRE_W - 80, 1);
}

static void place(RemoteScreen* r) {
  const RemoteState* s = r->now;
  Plates* ui = &r->ui;
  char context[32];
  const char* wanted = "";
  const RemoteMember *me = remote_me(s);
  const RemoteView was = r->view;
  r->view = remote_view(s, r->entering);
  if (r->view == REMOTE_VIEW_SETUP && was == REMOTE_VIEW_CHOOSING && r->title_sec > 0 && r->title_sec < TITLE_WAIT_SEC) r->view = was;
  if (r->view == REMOTE_VIEW_CHOOSING && was == REMOTE_VIEW_WAITING && r->unseen && !r->met) r->view = was;
  if (r->view == REMOTE_VIEW_SETUP) take_setup(r);
  plates_begin(ui);
  ui->by_place = 1;  // upstream's keys go round everything in one line
  switch (r->view) {
    case REMOTE_VIEW_MENU:
      plates_board(ui, "quick", 380, 500, PLATE_ORANGE, can_join(r));
      plates_board(ui, "create", 960, 500, PLATE_TEAL, can_join(r));
      plates_board(ui, "join", 1540, 500, PLATE_VIOLET, can_join(r));
      break;
    case REMOTE_VIEW_CODE:
      code_pad_place(ui, can_join(r));
      wanted = "key:ok";
      break;
    case REMOTE_VIEW_CONNECTING:
    case REMOTE_VIEW_WAITING: plates_text_button(ui, "cancel", 380, 92, 960, 850, PLATE_ROSE, TRC("remote", "取消"), 36, 1); break;
    case REMOTE_VIEW_CHOOSING:
      if (r->met && !remote_is_chooser(s)) place_leave(ui, 960, 900);
      break;
    case REMOTE_VIEW_SETUP: wanted = place_setup(r); break;
    case REMOTE_VIEW_STARTING:
    case REMOTE_VIEW_PARTNER_PLAYING: place_leave(ui, 960, 900); break;
    case REMOTE_VIEW_OVER: {
      const int mine = me && me->again;
      plates_text_button(ui, "again", 400, 104, 740, 700, mine ? PLATE_SLATE : PLATE_ORANGE, mine ? tr("取消等待") : tr("再来一首"), 42, mine || !r->draining);
      place_leave(ui, 1180, 700);
      wanted = "again";
      break;
    }
    case REMOTE_VIEW_LEAVING: break;
    case REMOTE_VIEW_ENDED:
      plates_text_button(ui, "find", 460, 104, 960, 660, PLATE_ORANGE, tr("重新找人"), 42, 1);
      plates_text_button(ui, "menu", 380, 92, 760, 800, PLATE_TEAL, tr("房间菜单"), 36, 1);
      plates_text_button(ui, "exit", 380, 92, 1160, 800, PLATE_SLATE, tr("返回入口"), 36, 1);
      wanted = "find";
      break;
  }
  if (r->view == REMOTE_VIEW_MENU || r->view == REMOTE_VIEW_CODE) plates_text_button(ui, "back", 300, 92, 210, 950, PLATE_SLATE, TRC("board", "返回"), 38, can_join(r));
  snprintf(context, sizeof context, "%d/%d", r->view, s->has_room ? s->room.round : 0);
  plates_settle(ui, context, wanted);
}

// ---------------------------------------------------------------- what the plates do

static void press(RemoteScreen* r, const char* key) {
  if (!strcmp(key, "quick")) {
    join(r, REMOTE_BY_MATCH);
  } else if (!strcmp(key, "create")) {
    join(r, REMOTE_BY_ROOM);
  } else if (!strcmp(key, "join")) {
    r->entering = 1;
    r->message[0] = 0;
    memset(&r->pad, 0, sizeof r->pad);
  } else if (!strcmp(key, "back") || !strcmp(key, "cancel")) {
    r->sounds |= REMOTE_SOUND_KA;  // over the don, as Back plays it
    back(r);
  } else if (!strcmp(key, "leave")) {
    remote_screen_ask_leave(r);
  } else if (!strcmp(key, "again")) {
    const RemoteMember* me = remote_me(r->now);
    remote_again(!(me && me->again));
  } else if (!strcmp(key, "find")) {
    to_menu(r);
    join(r, REMOTE_BY_MATCH);
  } else if (!strcmp(key, "menu")) {
    to_menu(r);
  } else if (!strcmp(key, "exit")) {
    go_out(r);
  } else if (!press_setup(r, key) && code_pad_press(&r->pad, key) == CODE_ENTERED) {
    if (code_pad_full(&r->pad)) join(r, REMOTE_BY_NUMBER);
    else remote_error_text("BAD_ROOM_CODE", r->message, sizeof r->message);
  }
}

static RemoteWish done(RemoteScreen* r) {
  const RemoteWish wish = r->wish;
  r->wish = REMOTE_WISH_NOTHING;
  return wish;
}

static RemoteWish act(RemoteScreen* r, PlateAct what) {
  char key[PLATE_KEY_BYTES];
  if (what == PLATE_NOTHING) return done(r);
  r->sounds |= what == PLATE_PRESSED ? REMOTE_SOUND_DON : REMOTE_SOUND_KA;
  snprintf(key, sizeof key, "%s", plates_focused(&r->ui));
  if (what == PLATE_PRESSED) press(r, key);
  else if (what == PLATE_BACK) back(r);
  if (what != PLATE_MOVED) place(r);
  return done(r);
}

static int listens(const RemoteScreen* r) { return !r->has_left && !r->signing_in; }

RemoteWish remote_screen_update(RemoteScreen* r, float dt_sec, uint32_t pressed) {
  r->clock = fmodf(r->clock + dt_sec, 3 * 2 * (float)M_PI);  // both of the waiting's motions begin again there, or near it
  remote_screen_follow(r, dt_sec);
  if (!r->has_left) take_end(r);
  r->title_sec = r->song_id[0] && !title_there(r) ? r->title_sec + dt_sec : 0;
  place(r);
  if (r->view == REMOTE_VIEW_CHOOSING && !r->met) {
    const int over = listens(r) && (pressed & OTPV_BTN_CIRCLE);
    if (over) r->sounds |= REMOTE_SOUND_DON;
    pressed &= ~(uint32_t)OTPV_BTN_CIRCLE;
    if (!r->unseen) r->meeting += dt_sec;
    if (over || r->meeting >= MEETING_SEC) {
      r->met = 1;
      place(r);
    }
  }
  return act(r, listens(r) ? plates_input(&r->ui, pressed) : PLATE_NOTHING);
}

RemoteWish remote_screen_tap(RemoteScreen* r, int x, int y) { return act(r, listens(r) ? plates_tap(&r->ui, x, y) : PLATE_NOTHING); }

unsigned remote_screen_sounds(RemoteScreen* r) {
  const unsigned sounds = r->sounds;
  r->sounds = 0;
  return sounds;
}

void remote_screen_open(RemoteScreen* r, int visit) {
  if (visit) {
    const RemoteOptions defaults = r->defaults;
    const int last = r->last_course;
    memset(r, 0, sizeof *r);
    r->defaults = defaults;
    r->last_course = last;
    r->course = -1;
  }
  r->up = 1;
  r->entering = 0;
  r->has_left = r->signing_in = 0;
  r->wish = REMOTE_WISH_NOTHING;
  r->now = remote_look();
  r->in_session = is_open(r->now);
  take_end(r);
  if (r->find_again) {
    r->find_again = 0;
    join(r, REMOTE_BY_MATCH);
  }
  place(r);
}

void remote_screen_close(RemoteScreen* r) {
  r->up = 0;
  for (int i = 0; remote_screen_picture(i); ++i) skin_evict(remote_screen_picture(i));
}

// ---------------------------------------------------------------- lines over a screen

void remote_banner_text(const RemoteScreen* r, char* out, size_t size) {
  remote_idle_text(r->now, grpc_now(), out, size);
  if (r->now->picking) snprintf(out, size, "%s", tr("正在确认歌曲…"));
  else if (!out[0]) snprintf(out, size, "%s", tr("轮到你选歌"));
}

const char* remote_notice_line(const RemoteScreen* r, RemotePlace at) {
  const RemoteState* s = r->now;
  const RemoteMember* partner = remote_partner(s);
  if (!is_open(s) || s->leaving || at == REMOTE_AT_ELSEWHERE || (at == REMOTE_AT_SELECT && r->toast.left > 0)) return "";  // the corner has room for one of the two
  if (s->status == REMOTE_RECONNECTING) return tr("连接中断，正在重连…");
  return s->status == REMOTE_CONNECTED && partner && !partner->connected ? tr("对方连接中断，正在等待对方回来…") : "";
}

void remote_screen_lines(const RemoteScreen* r, RemotePlace at) {
  const char *notice = remote_notice_line(r, at), *toast = room_toast_text(&r->toast);
  if (at == REMOTE_AT_SELECT) {
    char banner[256];
    remote_banner_text(r, banner, sizeof banner);
    float top = room_line_draw_corner(LINE_BANNER, ROOM_CORNER_TOP, is_open(r->now) ? banner : "");
    top = room_line_draw_corner(LINE_REMOTE_TOAST, top, toast);
    room_line_draw_corner(LINE_REMOTE_NOTICE, top, notice);
    return;
  }
  if (at == REMOTE_AT_RESULT) room_line_draw_at(LINE_REMOTE_NOTICE, 960, 160, notice);
  else room_line_draw(LINE_REMOTE_NOTICE, notice);
  room_line_draw(LINE_REMOTE_TOAST, toast);
}

// ---------------------------------------------------------------- drawing

RemoteSitter remote_screen_sitter(const RemoteScreen* r, int seat) {
  const RemoteState* s = r->now;
  if (r->view == REMOTE_VIEW_MENU || r->view == REMOTE_VIEW_CODE || r->view == REMOTE_VIEW_LEAVING) return REMOTE_NOBODY;
  if (seat == (s->has_room ? s->seat : 0)) return REMOTE_OWN;
  return remote_partner(s) && r->view != REMOTE_VIEW_ENDED ? REMOTE_OTHER : REMOTE_NOBODY;
}

static void heading(const char* text, const char* info) {
  const int two = info[0] != 0;
  plate_panel(960, 470, CENTRE_W, two ? 190 : 130, WHITE);
  plate_label(text, 46, 960, two ? 436 : 466, CENTRE_W - 80, 0, 0);
  plate_label(info, 30, 960, 506, CENTRE_W - 80, 0, 0);
}

static void line(const char* text, float y, float w) {
  if (!text[0]) return;
  plate_panel(960, y, w, 72, WHITE);
  plate_label(text, 32, 960, y - 2, w - 60, 0, 0);
}

static void draw_waiting(const RemoteScreen* r) {
  const RemoteState* s = r->now;
  const char* code = s->has_room ? s->room.code : "";
  const int n = (int)strlen(code);
  if (r->view == REMOTE_VIEW_CONNECTING) heading(tr("连接中…"), "");
  else if (n) heading(tr("等待朋友加入"), tr("把这个号码告诉朋友"));
  else heading(tr("正在找人一起玩"), tr("有人来就会马上开始"));
  for (int i = 0; i < n && r->view == REMOTE_VIEW_WAITING; ++i) {
    const char digit[2] = {code[i], 0};
    const float x = 960 + ((float)i - (float)(n - 1) / 2) * 132;
    plate_plate(x, 654, 120, 144, PLATE_PAPER);
    plate_label(digit, 84, x, 647, 0, 1, 0);
  }
  remote_screen_draw_seat(r, s->has_room ? 1 - s->seat : 1);
}

// Animate, over the seat that is still empty
void remote_screen_draw_seat(const RemoteScreen* r, int seat) {
  const float x = REMOTE_SEAT_X(seat);
  for (int i = 0; i < 3; ++i) {
    const float u = fmodf(r->clock / 3 + (float)i / 3, 1), size = 250 + 270 * u;
    sel_tex("remote/remote_ring.png", x - size / 2, 480 - size / 2, size, size, white_a(0.7f * (1 - u) * fminf(1, u * 8)));
  }
  sel_tex("remote/remote_seat.png", x - 150, 480 - 150, 300, 300, white_a(0.55f + 0.35f * sinf(r->clock * 2.4f)));
}

static void draw_choosing(const RemoteScreen* r) {
  if (r->met) {
    if (remote_is_chooser(r->now)) heading(tr("轮到你选歌"), tr("马上进入选歌…"));
    else heading(tr("对方正在选歌"), tr("选好以后就能选难度"));
    return;
  }
  if (r->unseen) {  // their seat still looks empty
    heading(tr("连接中…"), "");
    return;
  }
  heading(tr("两个人都到齐了！"), "");
  for (int seat = 0; seat < SEATS; ++seat) {
    const float x = REMOTE_SEAT_X(seat) + (seat ? -130 : 130);
    sel_uv("multi/bubble.png", (float)seat, 0, (float)!seat, 1, x - 190, 210 - 65, 380, 130, WHITE);  // its tail points at 1P's side as it is drawn
    plate_label(seat ? tr("一起加油！") : TRC("remote", "请多指教！"), 34, x, 196, 330, 1, 0);
  }
}

static const char* on_off(int on) { return on ? TRC("remote", "开") : TRC("remote", "关"); }
static const char* random_text(int random) { return random == 0 ? TRC("remote", "关") : random == 1 ? tr("少量") : tr("大量"); }

static void options_text(const RemoteSetup* s, char* out, size_t size) {
  int n = snprintf(out, size, "%s %d.%d", TRC("remote", "流速"), s->speed / 10, s->speed % 10);
  if (s->inverse && n < (int)size) n += snprintf(out + n, size - (size_t)n, " / %s", tr("阴阳"));
  if (s->display && n < (int)size) n += snprintf(out + n, size - (size_t)n, " / %s", tr("消失"));
  if (s->random && n < (int)size) snprintf(out + n, size - (size_t)n, " / %s %s", tr("随机"), random_text(s->random));
}

static void draw_seat_card(const RemoteScreen* r, int seat) {
  const RemoteState* s = r->now;
  const RemoteMember* m = remote_member(s, seat);
  const float x = REMOTE_SEAT_X(seat);
  RemoteSetup setup;
  if (!m) return;
  const int has = seat == s->seat && own_setup(r, &setup) ? 1 : m->has_setup && m->setup.block ? (setup = m->setup, 1) : 0;
  plate_panel(x, CARD_Y, 460, 190, WHITE);
  if (has) {
    char text[192];
    options_text(&setup, text, sizeof text);
    plate_course(setup.course, setup.level, 62, x, CARD_Y - 56);
    plate_label(text, 26, x, CARD_Y - 4, 410, 0, 0);
  } else {
    plate_label("—", 40, x, CARD_Y - 30, 410, 0, 0);
  }
  const int ready = m->ready && m->connected;
  plate_plate(x, CARD_Y + 52, 300, 60, !m->connected ? PLATE_ROSE : ready ? PLATE_TEAL : PLATE_SLATE);
  plate_label(!m->connected ? tr("重连中…") : ready ? TRC("remote", "准备好了") : tr("正在选择"), 30, x, CARD_Y + 49, 270, 1, 0);
}

static void draw_choice(const Plates* ui, const char* key, const char* name, const char* value) {
  const int i = plates_find(ui, key);
  if (i < 0) return;
  const float x = ui->plates[i].x, top = ui->plates[i].y - 58;
  plates_draw_one(ui, i);
  plate_label(name, 26, x, top + 32, 130, 1, 0);
  plate_label(value, 34, x, top + 76, 130, 1, 0);
}

static void draw_setup(const RemoteScreen* r) {
  const RemoteState* s = r->now;
  const Plates* ui = &r->ui;
  const RemoteMember* partner = remote_partner(s);
  const int ready = is_ready(s), chart = has_chart(r), failed = r->failure[0] && !ready;
  char text[32];
  plate_panel(960, 236, CENTRE_W, 196, WHITE);
  plate_label(r->title, 50, 960, r->subtitle[0] ? 196 : 214, CENTRE_W - 80, 0, 0);
  plate_label(r->subtitle, 28, 960, 248, CENTRE_W - 80, 0, 0);
  for (int seat = 0; seat < SEATS; ++seat) draw_seat_card(r, seat);
  const char* said = !chart                      ? remote_is_chooser(s) ? tr("这首歌在这里无法演奏，请换一首。") : tr("当前版本无法演奏这首歌，请让对方换一首。")
                     : failed                    ? r->failure
                     : ready                     ? partner ? tr("等待对方准备…") : tr("正在准备歌曲…")
                     : partner && partner->ready ? tr("对方已经准备好了。")
                                                 : tr("选择你的难度和选项。");
  plate_label_in(said, 30, 960, 372, CENTRE_W, !chart || failed ? PLATE_GOLD : WHITE, 1, 0);
  if (!chart) return;
  for (int i = 0; i < ui->count; ++i) {
    const Plate* p = &ui->plates[i];
    if (strncmp(p->key, "course:", 7)) continue;
    const int course = p->key[7] - '0';
    plates_draw_one(ui, i);
    if (course < 5) sel_uv("game/lane/lane_difficulty.png", 0, (float)course / 7, 1, (float)(course + 1) / 7, p->x - 76.f * 132 / 96 / 2, p->y - 66 + 44 - 38, 76.f * 132 / 96, 76, WHITE);
    RemoteSetup setup;
    if (!remote_setup_for(s, s->blocks, s->block_count, course, 10, 0, 0, 0, &setup)) continue;
    snprintf(text, sizeof text, "★%d", setup.level);
    plate_label(text, 28, p->x, p->y - 66 + 97, 130, 1, 0);
  }
  const RemoteOptions* o = &r->options;
  plate_plate(715, 634, 330, 116, ready ? PLATE_DIM : PLATE_PAPER);
  plate_label(TRC("remote", "流速"), 26, 715, 608, 140, 1, 0);
  snprintf(text, sizeof text, "%d.%d", o->speed / 10, o->speed % 10);
  plate_label(text, 42, 715, 652, 140, 1, 0);
  draw_choice(ui, "inverse", tr("阴阳"), on_off(o->inverse));
  draw_choice(ui, "display", tr("消失"), on_off(o->display));
  draw_choice(ui, "random", tr("随机"), random_text(o->random));
}

static void draw_over(const RemoteScreen* r) {
  const RemoteMember *me = remote_me(r->now), *partner = remote_partner(r->now);
  heading(tr("这一曲结束了。"), me && me->again && partner    ? tr("等待对方答复…")
                               : partner && partner->again    ? tr("对方想再来一首！")
                               : remote_is_chooser(r->now)    ? tr("下一首由你来选。")
                                                              : tr("下一首由对方来选。"));
}

static void draw_ended(const RemoteScreen* r) {
  char text[256];
  remote_error_text(r->now->code, text, sizeof text);
  heading(text, r->now->room.completed > 0 ? tr("本局你的成绩已保留。") : tr("房间已结束"));
}

void remote_screen_draw_back(const RemoteScreen* r) {
  (void)r;
  gfx_rect(0, 0, OTPV_SCREEN_W, OTPV_SCREEN_H, PLATE_INK);
  sel_tex("remote/remote_bg.png", 0, 0, 1920, 1080, WHITE);
  plate_icon("remote/remote_mark.png", 92, 76, 104, 104);
  plate_label(tr("远程双人"), 58, 160, 74, 0, 0, -1);
}

void remote_screen_draw(const RemoteScreen* r) {
  const Hint hints[HINTS_MAX] = {{HINT_DPAD, HINT_STICK, tr("选择"), 0}, {HINT_CIRCLE, HINT_NONE, tr("确定"), 0}, {HINT_CROSS, HINT_NONE, tr("返回"), 0}};
  char status[256] = "";
  hints_line(hints, 3, 960, 1048, WHITE, 1);
  switch (r->view) {
    case REMOTE_VIEW_MENU:
      plates_draw_board(&r->ui, "quick", "multi/open.png", tr("找人一起玩"), tr("和正在等待的玩家"), tr("一起演奏"));
      plates_draw_board(&r->ui, "create", "multi/lock.png", tr("开房"), tr("拿到 5 位号码，"), tr("告诉朋友来加入"));
      plates_draw_board(&r->ui, "join", "multi/mark.png", tr("输入号码"), tr("用朋友给的 5 位号码"), tr("加入房间"));
      room_line_draw(LINE_MESSAGE, r->message);
      break;
    case REMOTE_VIEW_CODE:
      code_pad_draw(&r->pad, &r->ui, tr("输入房间号码"));
      line(is_open(r->now) ? tr("连接中…") : r->message, 968, 1080);
      break;
    case REMOTE_VIEW_CONNECTING:
    case REMOTE_VIEW_WAITING: draw_waiting(r); break;
    case REMOTE_VIEW_CHOOSING: draw_choosing(r); break;
    case REMOTE_VIEW_SETUP: draw_setup(r); break;
    case REMOTE_VIEW_STARTING: heading(tr("正在准备歌曲…"), ""); break;
    case REMOTE_VIEW_PARTNER_PLAYING:
      if (remote_partner(r->now)) heading(tr("你离开了这一曲，对方还在演奏。"), tr("对方打完后可以继续一起玩。"));
      else heading(tr("这一曲结束了。"), "");
      break;
    case REMOTE_VIEW_OVER: draw_over(r); break;
    case REMOTE_VIEW_LEAVING: heading(tr("正在离开…"), ""); break;
    case REMOTE_VIEW_ENDED: draw_ended(r); break;
  }
  // StatusLine
  remote_idle_text(r->now, grpc_now(), status, sizeof status);
  if (!status[0] && is_open(r->now) && r->draining) snprintf(status, sizeof status, "%s", tr("服务器即将更新，不能再开始新的一首。"));
  line(status, 1000, 1300);
  plates_draw(&r->ui);
}

void remote_screen_draw_ahead(int part_of) {
  static RemoteScreen r;
  static const RemoteState NONE = {0};
  if (!r.now) {
    r.now = &NONE;
    r.course = -1;
  }
  plates_begin(&r.ui);
  r.view = part_of ? REMOTE_VIEW_WAITING : REMOTE_VIEW_CODE;
  if (part_of == 0) code_pad_place(&r.ui, 1);
  remote_screen_draw(&r);
}

// ---------------------------------------------------------------- what comes by itself

// In the sizes draw_waiting and the others have them in (remote_scene_test: arrival).
static int heads(const char* text, const char* info) { return plate_label_ahead(text, 46, CENTRE_W - 80, 1) & plate_label_ahead(info, 30, CENTRE_W - 80, 1); }
static int on_button(const char* text, float size, float w) { return plate_label_ahead(text, size, w - 36, 0); }
static int says(const char* text) { return plate_label_ahead(text, 30, CENTRE_W, 1); }

static int notice_ahead(const char* code, int seat) {
  RemoteEvent of = {.kind = REMOTE_NOTICE, .seat = seat};
  char text[256];
  snprintf(of.code, sizeof of.code, "%s", code);
  remote_notice_text(&of, 0, text, sizeof text);
  return says(text);
}
static int end_ahead(const char* code) {
  char text[256];
  remote_error_text(code, text, sizeof text);
  return heads(text, "");
}

#define SELECT_SAYS 8
static int select_says(int which) {
  char text[256];
  if (which == 7) {
    snprintf(text, sizeof text, tr("再过 %d 秒没有操作，房间就会关闭。"), 1234567890);
    return room_line_corner_ahead(text);
  }
  const char* const said[SELECT_SAYS] = {tr("只能选双方都能下载的在线歌曲。"), tr("再按一次离开房间。"), tr("已重新连上。"), tr("连接中断，正在重连…"), tr("对方连接中断，正在等待对方回来…"), tr("正在确认歌曲…"), tr("这首歌不能一起演奏，请换一首。"), ""};
  return room_line_corner_ahead(said[which]);
}

#define COMING 16
static int coming(const RemoteScreen* r, int part) {
  static const char DIGITS[] = "0123456789";
  char text[256];
  switch (part) {
    case 0: return heads(tr("两个人都到齐了！"), "") & plate_label_ahead(TRC("remote", "请多指教！"), 34, 330, 0) & plate_label_ahead(tr("一起加油！"), 34, 330, 0);
    case 1:
      snprintf(text, sizeof text, tr("再过 %d 秒没有操作，房间就会关闭。"), 1234567890);
      return plate_label_ahead(text, 32, 0, 1) & heads(tr("连接中…"), "") & on_button(TRC("remote", "取消"), 36, 380);
    case 2: return heads(tr("等待朋友加入"), tr("把这个号码告诉朋友")) & heads(tr("正在找人一起玩"), tr("有人来就会马上开始")) & plate_label_ahead(DIGITS, 84, 0, 0);
    case 3: return heads(tr("轮到你选歌"), tr("马上进入选歌…")) & heads(tr("对方正在选歌"), tr("选好以后就能选难度")) & on_button(tr("离开房间"), 36, 380);
    case 4:
      return on_button(TRC("remote button", "准备好了"), 46, 480) & on_button(tr("取消准备"), 46, 480) & on_button(tr("换一首"), 34, 380) & on_button("-", 48, 80) & on_button("+", 48, 80) &
             plate_label_ahead("0123456789.", 42, 0, 0) & plate_label_ahead("★0123456789", 28, 0, 0) & plate_course_ahead(62);
    case 5: {
      int there = plate_label_ahead(TRC("remote", "流速"), 26, 140, 0) & plate_label_ahead(tr("阴阳"), 26, 130, 0) & plate_label_ahead(tr("消失"), 26, 130, 0) & plate_label_ahead(tr("随机"), 26, 130, 0);
      for (int i = 0; i < 3; ++i) there &= plate_label_ahead(random_text(i), 34, 130, 0);
      return there & plate_label_ahead(on_off(1), 34, 130, 0);
    }
    case 6: {  // the two cards; a line of them that is too wide is of a size of its own
      const RemoteSetup all = {.speed = 10, .inverse = 1, .display = 1, .random = 1}, none = {.speed = 10};
      int there = plate_label_ahead("0123456789.", 26, 0, 1) & plate_label_ahead("—", 40, 410, 1);
      options_text(&none, text, sizeof text), there &= plate_label_ahead(text, 26, 410, 1);
      options_text(&all, text, sizeof text), there &= plate_label_ahead(text, 26, 0, 1) & plate_label_ahead(text, 26, 410, 1);
      return there & plate_label_ahead(tr("大量"), 26, 0, 1) & plate_label_ahead(tr("重连中…"), 30, 270, 0) & plate_label_ahead(TRC("remote", "准备好了"), 30, 270, 0) & plate_label_ahead(tr("正在选择"), 30, 270, 0);
    }
    case 7: return says(tr("选择你的难度和选项。")) & says(tr("对方已经准备好了。")) & says(tr("等待对方准备…")) & says(tr("正在准备歌曲…"));
    case 8:
      return says(tr("这首歌在这里无法演奏，请换一首。")) & says(tr("当前版本无法演奏这首歌，请让对方换一首。")) & notice_ahead("LOAD_FAILED", 0) & notice_ahead("LOAD_FAILED", 1) &
             notice_ahead("LOAD_TIMEOUT", 0) & notice_ahead("LOAD_TIMEOUT", 1) & notice_ahead("START_VOIDED", -1) & notice_ahead("AUDIO_MISMATCH", -1) & notice_ahead("CHART_MISMATCH", -1);
    case 9: return remote_load_ahead() & (!r->song_id[0] || curtain_ahead(r->title, r->subtitle)) & heads(tr("正在准备歌曲…"), "");
    case 10:
      return heads(tr("这一曲结束了。"), tr("等待对方答复…")) & heads("", tr("对方想再来一首！")) & heads("", tr("下一首由你来选。")) & heads("", tr("下一首由对方来选。")) & on_button(tr("再来一首"), 42, 400) &
             on_button(tr("取消等待"), 42, 400) & heads(tr("你离开了这一曲，对方还在演奏。"), tr("对方打完后可以继续一起玩。"));
    case 11:
      return end_ahead("PARTNER_LEFT") & end_ahead("CONNECTION_LOST") & end_ahead("RESUME_REFUSED") & end_ahead("IDLE") & heads(tr("正在离开…"), tr("房间已结束")) & heads("", tr("本局你的成绩已保留。")) &
             on_button(tr("重新找人"), 42, 460) & on_button(tr("房间菜单"), 36, 380) & on_button(tr("返回入口"), 36, 380);
    case 12:
      return room_line_ahead(LINE_REMOTE_NOTICE, tr("连接中断，正在重连…")) & room_line_ahead(LINE_REMOTE_NOTICE, tr("对方连接中断，正在等待对方回来…")) & room_line_ahead(LINE_REMOTE_TOAST, tr("已重新连上。")) &
             room_line_ahead(LINE_REMOTE_TOAST, tr("再按一次离开房间。"));
    case 13: {
      int there = plate_label_ahead(TRC("room", "确定"), 40, 170 - 36, 0) & plate_label_ahead(DIGITS, 52, 0, 0);  // code_pad_place
      for (int i = 0; i < SELECT_SAYS; ++i) there &= select_says(i);
      return there;
    }
    case 14: {  // online.cpp's prepare
      snprintf(text, sizeof text, tr("谱面 %s　音频 %s"), "0123456789.%", "(KB/MB)");
      const char* const said[] = {text, tr("等待中"), tr("校验中"), tr("已缓存"), TRC("file", "完成"), tr("正在准备谱面…"), tr("正在加载音频…")};
      int there = 1;
      for (size_t i = 0; i < sizeof said / sizeof *said; ++i) there &= curtain_status_ahead(said[i]);
      return there;
    }
    default: return plate_label_ahead(tr("服务器即将更新，不能再开始新的一首。"), 32, 1240, 1) & room_line_ahead(LINE_REMOTE_TOAST, tr("服务器即将更新，不能再开始新的一首。"));
  }
}

// One part at a time: what the screen itself asks for meanwhile has little to wait behind.
void remote_screen_ahead(RemoteScreen* r) {
  if (coming(r, r->ahead % COMING)) r->ahead = (r->ahead + 1) % COMING;
}

void remote_screen_select_ahead(RemoteScreen* r) {
  if (select_says(r->ahead % SELECT_SAYS)) r->ahead = (r->ahead + 1) % SELECT_SAYS;
}

#endif  // OTPV_ROOMS
