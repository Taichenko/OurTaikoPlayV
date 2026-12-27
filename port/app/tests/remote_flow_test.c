// What the screens of remote two-player play do and say for a state of the room (remote_flow.c), after RemoteFlowTests.cs.
#include <stdio.h>
#include <string.h>

#include "../src/lang.h"
#include "../src/remote_flow.h"

static int checks, failures;
#define CHECK(c)                                                     \
  do {                                                               \
    ++checks;                                                        \
    if (!(c)) { ++failures; printf("line %d: %s\n", __LINE__, #c); } \
  } while (0)

static RemoteState state;  // too large for a stack
typedef struct { int chooser, status, leaving, met, left_play, match; } With;
static const RemoteState* of(int phase, With w) {
  memset(&state, 0, sizeof state);
  state.status = w.status;
  state.leaving = w.leaving;
  state.has_met = w.met;
  state.has_match = w.match;
  state.has_room = phase != REMOTE_NO_PHASE;
  state.room.phase = phase;
  state.room.chooser = w.chooser ? 0 : 1;
  state.room.member_count = 2;
  for (int i = 0; i < 2; ++i) state.room.members[i] = (RemoteMember){.seat = i, .connected = 1};
  state.room.members[0].left_play = w.left_play;
  return &state;
}
static RemoteWayOn next(RemotePlace at, int phase, int chooser, int picking, int met, int open) {
  return remote_way_on(at, of(phase, (With){.chooser = chooser, .status = open ? REMOTE_CONNECTED : REMOTE_OUT, .met = 1}), picking, met);
}
static RemoteView view(int phase, With w, int code) { return remote_view(of(phase, w), code); }

static void from_screen_to_screen(void) {
  CHECK(next(REMOTE_AT_ROOM, REMOTE_SELECT, 1, 1, 1, 1) == REMOTE_GO_SELECT);
  CHECK(next(REMOTE_AT_ROOM, REMOTE_SELECT, 1, 1, 0, 1) == REMOTE_STAY);  // they greet each other first
  CHECK(next(REMOTE_AT_ROOM, REMOTE_SELECT, 0, 1, 1, 1) == REMOTE_STAY);
  CHECK(next(REMOTE_AT_ROOM, REMOTE_SETUP, 1, 1, 1, 1) == REMOTE_STAY);
  CHECK(next(REMOTE_AT_SELECT, REMOTE_SELECT, 1, 1, 1, 1) == REMOTE_STAY);
  CHECK(next(REMOTE_AT_SELECT, REMOTE_SETUP, 1, 1, 1, 1) == REMOTE_GO_ROOM);   // the song was taken
  CHECK(next(REMOTE_AT_SELECT, REMOTE_SELECT, 1, 1, 1, 0) == REMOTE_GO_ROOM);  // the partner left
  CHECK(next(REMOTE_AT_SELECT, REMOTE_SETUP, 1, 0, 1, 1) == REMOTE_STAY);      // a song select of another mode
  CHECK(next(REMOTE_AT_RESULT, REMOTE_PLAYING, 1, 0, 1, 1) == REMOTE_STAY && next(REMOTE_AT_RESULT, REMOTE_RESULT, 1, 0, 1, 1) == REMOTE_STAY);
  CHECK(next(REMOTE_AT_RESULT, REMOTE_SELECT, 1, 0, 1, 1) == REMOTE_GO_SELECT);
  CHECK(next(REMOTE_AT_RESULT, REMOTE_SELECT, 0, 0, 1, 1) == REMOTE_GO_ROOM);
  CHECK(next(REMOTE_AT_RESULT, REMOTE_SETUP, 0, 0, 1, 1) == REMOTE_GO_ROOM);  // the partner had picked before this result was left
  CHECK(next(REMOTE_AT_RESULT, REMOTE_SELECT, 1, 0, 1, 0) == REMOTE_STAY);    // the result stays when the partner leaves
  for (int phase = REMOTE_NO_PHASE; phase <= REMOTE_RESULT + 1; ++phase)
    for (int open = 0; open < 2; ++open) CHECK(next(REMOTE_AT_ELSEWHERE, phase, 1, 1, 1, open) == REMOTE_STAY);
}

static void views(void) {
  const With met = {.status = REMOTE_CONNECTED, .met = 1, .match = 1}, alone = {.status = REMOTE_CONNECTED}, out = {.status = REMOTE_OUT}, joins = {.status = REMOTE_CONNECTING};
  const With closed = {.status = REMOTE_OUT, .met = 1}, away = {.status = REMOTE_RECONNECTING, .met = 1}, leaves = {.status = REMOTE_CONNECTED, .met = 1, .leaving = 1};
  With left = met, came_back = met;
  left.left_play = 1;
  came_back.match = 0;
  CHECK(view(REMOTE_NO_PHASE, out, 0) == REMOTE_VIEW_MENU && view(REMOTE_NO_PHASE, out, 1) == REMOTE_VIEW_CODE);
  CHECK(view(REMOTE_NO_PHASE, joins, 0) == REMOTE_VIEW_CONNECTING && view(REMOTE_NO_PHASE, joins, 1) == REMOTE_VIEW_CODE);
  CHECK(view(REMOTE_WAITING_ROOM, out, 0) == REMOTE_VIEW_MENU && view(REMOTE_WAITING_ROOM, alone, 1) == REMOTE_VIEW_WAITING);
  CHECK(view(REMOTE_SELECT, met, 0) == REMOTE_VIEW_CHOOSING && view(REMOTE_SETUP, away, 0) == REMOTE_VIEW_SETUP);
  for (int phase = REMOTE_LOADING; phase <= REMOTE_PLAYING; ++phase) CHECK(view(phase, met, 0) == REMOTE_VIEW_STARTING);
  CHECK(view(REMOTE_PLAYING, left, 0) == REMOTE_VIEW_PARTNER_PLAYING && view(REMOTE_PLAYING, came_back, 0) == REMOTE_VIEW_PARTNER_PLAYING);
  CHECK(view(REMOTE_RESULT, left, 0) == REMOTE_VIEW_OVER && view(REMOTE_SETUP, leaves, 0) == REMOTE_VIEW_LEAVING);
  CHECK(view(REMOTE_RESULT + 1, met, 0) == REMOTE_VIEW_STARTING);  // of a later server
  for (int phase = REMOTE_SELECT; phase <= REMOTE_RESULT; ++phase) CHECK(view(phase, closed, 0) == REMOTE_VIEW_ENDED);
}

static void loads_and_rows(void) {
  const RemoteMember has = {.connected = 1, .prepared = 1}, lacks = {.connected = 1}, gone = {.prepared = 1};
  CHECK(remote_load_of(&lacks, &has, 1) == REMOTE_LOAD_DOWNLOADING && remote_load_of(&has, &lacks, 1) == REMOTE_LOAD_WAITING);
  CHECK(remote_load_of(&has, &lacks, 0) == REMOTE_LOAD_READY);  // the partner's side says what they have, not whom they wait for
  CHECK(remote_load_of(&has, &has, 1) == REMOTE_LOAD_READY && remote_load_of(&gone, &has, 0) == REMOTE_LOAD_RECONNECTING);
  CHECK(remote_load_of(NULL, &has, 0) == REMOTE_LOAD_RECONNECTING && remote_load_of(&has, NULL, 1) == REMOTE_LOAD_READY);
  CHECK(remote_row(REMOTE_PARTNER_FINISHED, 1, "PARTNER_LEFT") == REMOTE_ROW_CONFIRMED);  // their leaving afterwards takes nothing back
  CHECK(remote_row(REMOTE_PARTNER_PLAYING, 0, NULL) == REMOTE_ROW_WAITING && remote_row(REMOTE_PARTNER_AWAY, 0, NULL) == REMOTE_ROW_RECONNECTING);
  CHECK(remote_row(REMOTE_PARTNER_LEFT, 0, NULL) == REMOTE_ROW_LEFT && remote_row(REMOTE_PARTNER_PLAYING, 0, "PARTNER_LEFT") == REMOTE_ROW_LEFT);
  CHECK(remote_row(REMOTE_PARTNER_PLAYING, 0, "CONNECTION_LOST") == REMOTE_ROW_LOST);
}

static void courses(void) {
  static const OnlineBlock ALL[] = {{1, 0, 5, 11, ""}, {3, 0, 5, 12, ""}, {3, 1, 5, 13, ""}, {3, 2, 5, 14, ""}};
  RemoteState* s = (RemoteState*)of(REMOTE_SETUP, (With){.status = REMOTE_CONNECTED, .met = 1});
  int list[OTPV_MAX_COURSES];
  memcpy(s->blocks, ALL, sizeof ALL);
  s->block_count = 4;
  CHECK(remote_courses(s, list) == 2 && list[0] == 1 && list[1] == 3);
  RemoteSetup setup = {.block = 13};
  CHECK(remote_course_of(s, &setup) == 3);  // two play: 1P's own block
  s->seat = 1;
  CHECK(remote_course_of(s, &setup) == -1);  // not what 2P reads
  setup.block = 99;
  CHECK(remote_course_of(s, &setup) == -1 && remote_course_of(s, NULL) == -1);
  setup.block = 0;
  CHECK(remote_course_of(s, &setup) == -1);
  s->room.member_count = 1;
  s->room.members[0].seat = 1;  // alone at 2P's drum: the course as one plays it
  setup.block = 12;
  CHECK(remote_course_of(s, &setup) == 3);
  setup.block = 14;
  CHECK(remote_course_of(s, &setup) == -1);
  CHECK(remote_start_course((int[]){1, 3}, 2, 3) == 3 && remote_start_course((int[]){1, 3}, 2, 2) == 3 && remote_start_course((int[]){0, 1}, 2, -1) == 1);
  CHECK(remote_start_course((int[]){0, 2, 4}, 3, 1) == 2 && remote_start_course(NULL, 0, 3) == -1);
}

// Every code the server or the game can give has its own words, in every language; a new one says its name.
static void words(void) {
  static const char* const ENDS[] = {"PARTNER_LEFT", "ROOM_NOT_FOUND", "BAD_ROOM_CODE", "ROOM_FULL", "SAME_ACCOUNT", "RULES_MISMATCH", "UPDATE_REQUIRED", "RESUME_REFUSED", "REPLACED",
                                     "IDLE", "DRAINING", "PROTOCOL_ERROR", "NOT_AVAILABLE", "SIGN_IN_REQUIRED", "AUTH_REQUIRED", "AUTH_UNAVAILABLE", "BANNED", "SERVER_UNREACHABLE", "TIMEOUT",
                                     "SERVER_FULL", "CONNECTION_LOST", "TOO_MANY_MESSAGES"};
  static const char* const NOTICES[] = {"NOT_CHOOSER", "SONG_UNAVAILABLE", "LOAD_FAILED", "AUDIO_MISMATCH", "CHART_MISMATCH", "LOAD_TIMEOUT", "START_VOIDED", "DRAINING"};
  char text[256], other[256];
  for (int l = 0; l < LANGUAGES; ++l) {
    lang_set((Lang)l);
    for (size_t i = 0; i < sizeof ENDS / sizeof *ENDS; ++i) {
      remote_error_text(ENDS[i], text, sizeof text);
      CHECK(text[0] && !strstr(text, ENDS[i]) && !strchr(text, '\004'));
    }
    for (size_t i = 0; i < sizeof NOTICES / sizeof *NOTICES; ++i)
      for (int seat = -1; seat < 2; ++seat) {
        RemoteEvent e = {.kind = REMOTE_NOTICE, .seat = seat};
        snprintf(e.code, sizeof e.code, "%s", NOTICES[i]);
        remote_notice_text(&e, 1, text, sizeof text);
        CHECK(text[0] && !strstr(text, NOTICES[i]) && !strchr(text, '%'));
      }
    RemoteEvent e = {.kind = REMOTE_NOTICE, .code = "LOAD_FAILED", .seat = 1};
    remote_notice_text(&e, 1, text, sizeof text);
    remote_notice_text(&e, 0, other, sizeof other);
    CHECK(strcmp(text, other) && strstr(text, tr("你")) == text && strstr(other, tr("对方")) == other);
    remote_error_text("SOMETHING_NEW", text, sizeof text);
    CHECK(strstr(text, "SOMETHING_NEW") != NULL);
    snprintf(e.code, sizeof e.code, "SOMETHING_NEW");
    remote_notice_text(&e, 0, text, sizeof text);
    CHECK(strstr(text, "SOMETHING_NEW") != NULL);
    remote_error_text("LEFT", text, sizeof text);
    CHECK(!text[0]);
    for (int i = 0; i <= REMOTE_LOAD_RECONNECTING; ++i) CHECK(remote_load_text((RemoteLoad)i)[0]);
  }
}

int main(void) {
  from_screen_to_screen();
  views();
  loads_and_rows();
  courses();
  words();
  printf("remote_flow_test: %d checks, %d failures\n", checks, failures);
  return failures != 0;
}
