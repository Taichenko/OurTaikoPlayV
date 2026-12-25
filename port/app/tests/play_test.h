// What the play tests share: the game with its statics, and a chart written to a folder and opened.
#include <stddef.h>
#include <stdio.h>

#include "../src/online.h"

// What was last handed over to be sent to a server.
static int s_turned[4096], s_turned_count = -1, s_recorded, s_submitted;
static OnlinePlay s_submission_seen;  // but for its presses, which are gone by now
static char s_submitted_song[64];
static void keep_submitted(const OtpvSongEntry* song, const OnlinePlay* play) {
  ++s_submitted;
  s_submission_seen = *play;
  snprintf(s_submitted_song, sizeof s_submitted_song, "%s", song->online_id);
  s_recorded = play->inputs != NULL;
  s_turned_count = play->flipped_count;
  for (int i = 0; i < play->flipped_count && i < 4096; ++i) s_turned[i] = play->flipped[i];
}
#define online_submit keep_submitted
#include "../src/game.c"

static OtpvGame g;
static OtpvSeat* const p1 = &g.seats[0];
static int s_fail = 0;
static const char* s_dir;

static int s_drums, s_acts;  // drums sounded, and everything asked of the console
static int act(void* u, OtpvActionType a, const char* o, double f, OtpvSongEntry* s, int c, int sc,
               int cr, int r) {
  ++s_acts;
  s_drums += a == OTPV_ACT_SFX_DON || a == OTPV_ACT_SFX_KA;
  (void)u; (void)o; (void)f; (void)s; (void)c; (void)sc; (void)cr; (void)r;
  return 0;
}
static void want(const char* what, double got, double expected) {
  const int ok = fabs(got - expected) < 1e-6;
  printf("%s %-58s %g%s", ok ? "ok  " : "FAIL", what, got, ok ? "\n" : "");
  if (!ok) printf(" (want %g)\n", expected);
  s_fail |= !ok;
}

// Past the cover the program opens with; the song's clock starts with the first frame after it.
static void begin(void) {
  g.cover = 0;
  start_song(&g);
  game_update(&g, 0, 0, 0, 0);
}

// The chart upstream's tests parse, ready to be played.
static void open_chart(const char* headers, const char* body, int automatic) {
  char path[600];
  snprintf(path, sizeof path, "%s/branch.tja", s_dir);
  FILE* f = fopen(path, "wb");
  if (!f) { printf("cannot write %s\n", path); exit(2); }
  fprintf(f, "TITLE:Branch Test\nBPM:120\n%sCOURSE:Oni\n#START\n%s\n#END\n", headers, body);
  fclose(f);
  const OtpvCallbacks cb = {act, NULL};
  game_fini(&g);
  game_init(&g, s_dir, NULL, NULL, cb);
  g.sel_song = p1->sel_course = 0;
  p1->auto_play = automatic;
  begin();
}
