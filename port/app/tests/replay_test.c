// Recorded plays (replay.cpp): read as upstream reads them, and played again to the same end by the game's own judging.
//   (objects of the game) replay_test <empty folder>
// The refused records are those of upstream's Tests/Finished/EditMode/ReplayTests.cs, and more. The charts and the
// plays are made here.
// What the stage and the Don would have shown.
static int s_shown;
static void show_judged(int below, int missed, double bpm) { (void)below; (void)missed; (void)bpm; ++s_shown; }
static void show_renda(int below) { (void)below; ++s_shown; }
static void show_react(int id) { (void)id; ++s_shown; }
static void show_balloon(double at, int hits, int total, int popped) { (void)at; (void)hits; (void)total; (void)popped; ++s_shown; }
static void show_kusu(double at, int result) { (void)at; (void)result; ++s_shown; }
#define stage_judged show_judged
#define stage_renda_hit show_renda
#define don3d_react show_react
#define don3d_balloon_hit show_balloon
#define don3d_kusu_hit show_kusu
#include "play_test.h"

#include "../src/replay.h"

#define DON_L OTPV_BTN_RIGHT
#define HEAD "{\"version\":2,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":["
#define OPTIONS ",\"options\":{\"speed\":10,\"inverse\":false,\"display\":false,\"random\":0,\"flipped\":["

static Replay* read_text_of(const char* text) {
  // To the byte: AddressSanitizer sees one read past its end.
  const size_t size = strlen(text);
  char* exact = (char*)malloc(size ? size : 1);
  memcpy(exact, text, size);
  Replay* out = replay_parse(exact, size);
  free(exact);
  return out;
}
static void refused(const char* text) {
  Replay* r = read_text_of(text);
  if (r) {
    printf("FAIL taken: %.120s\n", text);
    s_fail = 1;
  }
  replay_free(r);
}
static void taken(const char* text, int inputs, int flipped) {
  Replay* r = read_text_of(text);
  if (!r || r->input_count != inputs || r->flipped_count != flipped) {
    printf("FAIL refused or wrong: %.120s\n", text);
    s_fail = 1;
  }
  replay_free(r);
}

// `count` items between a head and a tail.
static char* long_text(const char* head, const char* item, int count, const char* tail) {
  const size_t a = strlen(head), b = strlen(item), c = strlen(tail);
  char* text = (char*)malloc(a + (b + 12) * (size_t)count + c + 1);
  memcpy(text, head, a);
  size_t at = a;
  for (int i = 0; i < count; ++i) {
    if (i) text[at++] = ',';
    at += (size_t)sprintf(text + at, item, i);
  }
  memcpy(text + at, tail, c + 1);
  return text;
}

static void reading(void) {
  printf("reading\n");
  Replay* r = read_text_of("{\"version\":1,\"audio_offset_ms\":3,\"visual_offset_ms\":0,\"inputs\":[[10,1],[20.5,3]]}");
  want("version 1", r ? r->version : 0, 1);
  if (r) {
    want("its inputs", r->input_count == 2 && r->inputs[0].ms == 10 && r->inputs[0].type == 1 && r->inputs[1].ms == 20.5 && r->inputs[1].type == 3, 1);
    want("and no options", r->speed == 10 && !r->inverse && !r->display && !r->random && !r->flipped_count && r->audio_offset_ms == 3, 1);
  }
  replay_free(r);
  static const char* const BAD[] = {
      "", " ", "null", "[]", "3", "\"x\"", "{}", "{\"version\":2", HEAD "[1,1]]" OPTIONS "]}", HEAD "[1,1]" OPTIONS "]}}",
      "{\"version\":3,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[]}", "{\"version\":0,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[]}",
      "{\"version\":1.0,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[]}", "{\"version\":\"1\",\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[]}",
      "{\"version\":1,\"visual_offset_ms\":0,\"inputs\":[]}", "{\"version\":1,\"audio_offset_ms\":0,\"inputs\":[]}",
      "{\"version\":1,\"audio_offset_ms\":0.5,\"visual_offset_ms\":0,\"inputs\":[]}", "{\"version\":1,\"audio_offset_ms\":2147483648,\"visual_offset_ms\":0,\"inputs\":[]}",
      "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0}", "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":{}}",
      "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1,4]]}", "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1,-1]]}",
      "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1,1.0]]}", "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[\"1\",1]]}",
      "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1e12,1]]}", "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1e999,1]]}",
      "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[-86400001,1]]}", "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1]]}",
      "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1,1,1]]}", "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[1,1]}",
      "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[NaN,1]]}", "{\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1,1],[[1],1],[2,1]]}",
      "{\"version\":2,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[]}", "{\"version\":2,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[],\"options\":null}",
      HEAD "]" OPTIONS "2,2]}}", HEAD "]" OPTIONS "3,2]}}", HEAD "]" OPTIONS "-1]}}", HEAD "]" OPTIONS "1.5]}}", HEAD "]" OPTIONS "2147483648]}}",
      HEAD "],\"options\":{\"speed\":0,\"inverse\":false,\"display\":false,\"random\":0,\"flipped\":[]}}",
      HEAD "],\"options\":{\"speed\":41,\"inverse\":false,\"display\":false,\"random\":0,\"flipped\":[]}}",
      HEAD "],\"options\":{\"speed\":10,\"inverse\":false,\"display\":false,\"random\":3,\"flipped\":[]}}",
      HEAD "],\"options\":{\"speed\":10,\"inverse\":0,\"display\":false,\"random\":0,\"flipped\":[]}}",
      HEAD "],\"options\":{\"speed\":10,\"inverse\":false,\"random\":0,\"flipped\":[]}}",
      HEAD "],\"options\":{\"speed\":10,\"inverse\":false,\"display\":false,\"random\":0}}"};
  for (size_t i = 0; i < sizeof BAD / sizeof *BAD; ++i) refused(BAD[i]);

  taken(HEAD "[86400000,1],[-86400000,2],[1e2,0]]" OPTIONS "0,7,2147483647]}}", 3, 3);
  taken("{\"options\":{\"flipped\":[4],\"random\":1,\"display\":true,\"inverse\":true,\"speed\":40},\"inputs\":[[1,1]],\"visual_offset_ms\":-2,\"audio_offset_ms\":4,\"version\":2}", 1, 1);
  taken("{\"client\":{\"platform\":\"PS Vita\",\"version\":\"0.53\"},\"later\":[[[{\"a\":[1e5,null,true]}]]],\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[],\"options\":7}", 0, 0);
  // Of two with one name the last counts, whatever the first was.
  taken("{\"inputs\":[[1,9]],\"version\":7,\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":[[1,1],[2,1]]}", 2, 0);
  refused("{\"inputs\":[[1,1]],\"version\":1,\"audio_offset_ms\":0,\"visual_offset_ms\":0,\"inputs\":null}");

  // As many as there may be, and one more.
  for (int more = 0; more < 2; ++more) {
    char* text = long_text(HEAD, "[%d.5,1]", ONLINE_MAX_INPUTS + more, "]" OPTIONS "]}}");
    if (more) refused(text); else taken(text, ONLINE_MAX_INPUTS, 0);
    free(text);
    text = long_text(HEAD "]" OPTIONS, "%d", 100000 + more, "]}}");
    if (more) refused(text); else taken(text, 0, 100000);
    free(text);
  }
  // Something else where a number belongs is not kept, however much of it there is; nor is anything endlessly deep.
  char* text = long_text(HEAD "[[", "[%d]", 300000, "],1]]" OPTIONS "]}}");
  refused(text);
  free(text);
  text = (char*)malloc(200001);
  memset(text, '[', 200000);
  text[200000] = 0;
  refused(text);
  memcpy(text, "{\"inputs\":", 10);
  refused(text);
  free(text);

  // Cut anywhere, and with any one character another.
  static const char WHOLE[] = HEAD "[12.25,1],[-3e1,2]]" OPTIONS "1,5]},\"client\":{\"platform\":\"PS \\u0056ita\"}}";
  taken(WHOLE, 2, 2);
  char cut[sizeof WHOLE];
  for (size_t n = 0; n + 1 < sizeof WHOLE; ++n) {
    memcpy(cut, WHOLE, n);
    cut[n] = 0;
    refused(cut);
  }
  for (size_t n = 0; n + 1 < sizeof WHOLE; ++n)
    for (const char* c = "\"\\{}[],:-.e09n\x01\xff"; *c; ++c) {
      memcpy(cut, WHOLE, sizeof cut);
      cut[n] = *c;
      replay_free(read_text_of(cut));
    }
}

static void writing(void) {
  printf("writing\n");
  const OnlineInput inputs[] = {{120.5, 2}, {-0.1, 0}, {1.0 / 3, 3}, {86399999.123456, 1}, {120.5, 1}};
  const int flipped[] = {0, 3, 99};
  OnlinePlay play = {.inputs = inputs, .input_count = 5, .audio_offset_ms = 4, .visual_offset_ms = -2, .speed = 25, .inverse = 1, .display = 1, .random = 2, .flipped = flipped, .flipped_count = 3};
  for (int client = 0; client < 2; ++client) {
    char* text = replay_write(&play, client);
    Replay* r = read_text_of(text);
    want("read again", r != NULL, 1);
    if (r) {
      int same = r->input_count == 5 && r->flipped_count == 3 && !memcmp(r->flipped, flipped, sizeof flipped);
      for (int i = 0; same && i < 5; ++i) same = r->inputs[i].type == inputs[i].type && fabs(r->inputs[i].ms - inputs[i].ms) < 1e-7;
      want("the same presses in the same order", same, 1);
      want("the same options", r->speed == 25 && r->inverse == 1 && r->display == 1 && r->random == 2 && r->audio_offset_ms == 4 && r->visual_offset_ms == -2, 1);
    }
    replay_free(r);
    free(text);
  }
  play.input_count = ONLINE_MAX_INPUTS + 1;  // not looked at
  char* text = replay_write(&play, 0);
  want("too long a one is sent as null", strcmp(text, "null"), 0);
  free(text);
  const OnlineInput never = {NAN, 1};
  play.inputs = &never;
  play.input_count = 1;
  text = replay_write(&play, 0);
  want("so is one with no time", strcmp(text, "null"), 0);
  free(text);
}

// ---------------------------------------------------------------- played again

typedef struct {
  int counts[9];  // good ok bad rolls score max_combo, and the ones counted apart
  double gauge;
  int notes, branches;
  int state[4096], missed[4096], hits[4096], kind[4096], route[16];
} End;

static void end_of(const OtpvSeat* seat, End* e) {
  memset(e, 0, sizeof *e);
  const int counts[9] = {seat->good, seat->ok, seat->bad, seat->rolls, seat->score, seat->max_combo, seat->adlib_good, seat->adlib_ok, seat->mines};
  memcpy(e->counts, counts, sizeof counts);
  e->gauge = seat->gauge;
  e->notes = seat->chart.note_count;
  e->branches = seat->chart.branch_count;
  for (int i = 0; i < e->notes && i < 4096; ++i) {
    const OtpvNote* n = &seat->chart.notes[i];
    e->state[i] = n->state;
    e->missed[i] = n->missed;
    e->hits[i] = n->roll_hits;
    e->kind[i] = n->kind;
  }
  for (int i = 0; i < e->branches && i < 16; ++i) e->route[i] = seat->chart.branches[i].selected;
}

typedef struct {
  const char *name, *headers, *body;
  int inverse, random, offset;  // offset: B, the judge's
  const char* apart;            // a kind of note that has to have been struck: 'G', 'C' or 'F', and 'B' for more routes than one
} Case;

static unsigned s_seed;
static double chance(void) {
  s_seed = s_seed * 1103515245u + 12345u;
  return ((s_seed >> 16) & 0x7fff) / 32768.0;
}
static int by_time(const void* a, const void* b) {
  const double d = ((const OnlineInput*)a)->ms - ((const OnlineInput*)b)->ms;
  return (d > 0) - (d < 0);
}

static void start(const Case* c, int inverse, int random, int recorded) {
  open_chart(c->headers, c->body, 0);
  p1->recorded = recorded;
  p1->opt_inverse = inverse;
  p1->opt_random = random;
  begin();
  g.songs[g.sel_song].server = 1;  // what a record is made for
  p1->input_count = 0;
}

// Somebody plays: near the notes and beside them, by buttons and by a finger seen some ms late, on frames of no even length.
static void perform(const Case* c, unsigned seed, double spread) {
  static const uint32_t BUTTONS[4] = {OTPV_BTN_L, 0, 0, OTPV_BTN_R};
  static OnlineInput plan[16384];
  int count = 0;
  s_seed = seed;
  start(c, c->inverse, c->random, 0);
  p1->played.judge_offset_ms = c->offset;
  for (int i = 0; i < p1->chart.note_count; ++i) {
    const OtpvNote* n = &p1->chart.notes[i];
    if (note_is_long(n)) {
      for (double t = n->time_ms - 40; t < n->end_ms + 40 && count < 16000; t += 40 + 60 * chance()) plan[count++] = (OnlineInput){t, chance() < 0.8};
      continue;
    }
    if (chance() < (n->kind == OTPV_NOTE_MINE ? 0.5 : 0.07)) continue;
    const double t = n->time_ms + (chance() - 0.5) * 2 * spread;
    const int ka = chance() < 0.95 ? note_is_ka(n) : !note_is_ka(n);
    plan[count++] = (OnlineInput){t, !ka};
    if (n->kind == OTPV_NOTE_KADON && chance() < 0.9) plan[count++] = (OnlineInput){t + 70 * chance(), ka};
    if (chance() < 0.05) plan[count++] = (OnlineInput){t + 120 * chance(), chance() < 0.5};
  }
  qsort(plan, (size_t)count, sizeof *plan, by_time);
  int next = 0;
  const double b = c->offset, until = p1->chart.duration_ms + 1500;
  for (double now = -1500, before = now; now < until; before = now, now += 8 + 18 * chance() + (chance() < 0.01 ? 90 : 0)) {
    uint32_t press = 0;
    g.late_ms = (chance() - 0.5) * 30;
    if (next < count && plan[next].ms + b <= now) {
      const int ka = !plan[next].type, right = chance() < 0.5;
      if (chance() < 0.5) {
        press = ka ? BUTTONS[right ? 3 : 0] : right ? OTPV_BTN_SQUARE : DON_L;
      } else {
        g.touch_age_ms = fmin(now - plan[next].ms - b, now - before);
        game_touch_drum(&g, ka ? (right ? 1100 : 60) : 860, 980);
      }
      while (next < count && plan[next].ms + b <= now) ++next;
    }
    game_update(&g, (float)((now - before) / 1000), now - g.late_ms, 1, press);
  }
  g.late_ms = 0;
}

static void compare(const char* what, const End* a, const End* b) {
  static const char* const NAMES[9] = {"good", "ok", "bad", "rolls", "score", "max combo", "ad-lib good", "ad-lib ok", "mines"};
  int same = a->notes == b->notes && a->branches == b->branches && fabs(a->gauge - b->gauge) < 1e-9 && !memcmp(a->state, b->state, sizeof a->state) &&
             !memcmp(a->missed, b->missed, sizeof a->missed) && !memcmp(a->hits, b->hits, sizeof a->hits) && !memcmp(a->kind, b->kind, sizeof a->kind) &&
             !memcmp(a->route, b->route, sizeof a->route);
  for (int i = 0; i < 9; ++i)
    if (a->counts[i] != b->counts[i]) {
      printf("FAIL %s: %s %d, played %d\n", what, NAMES[i], b->counts[i], a->counts[i]);
      s_fail = 1;
    }
  if (!same) {
    printf("FAIL %s: the notes, the gauge or the routes are not the same\n", what);
    s_fail = 1;
  }
}

// On the first seat, or on the second while somebody else plays the first with an offset, windows and options of their own:
// there as the song goes, without a sound or an effect, or a good way behind and brought level in silence now and then, as
// a partner's drum is.
enum { FIRST, SECOND, SILENT, BEHIND, WAYS };
static const char* const WAY[WAYS] = {"first seat", "second seat", "in silence", "behind the song"};
static void play_again(const Case* c, const Replay* r, double frame, int way, End* e) {
  const int second = way != FIRST;
  start(c, second, second, !second);
  OtpvSeat* const seat = &g.seats[second];
  g.settings.judge_offset_ms = 31;
  g.settings.judge_custom = 1;
  for (int i = 0; i < 3; ++i) g.settings.judge_ms[i] = 5 + i;
  if (second) {
    seat->recorded = 1;
    seat->opt_neiro = NEIRO_MUTE;
    seat->has_chart = songlib_load_chart(&g.songs[g.sel_song], p1->sel_course, &seat->chart);
    begin();
    take_settings(&g, seat);
    prepare_notes(&g, seat);
    begin_seat(&g, seat, 0);
  } else begin();
  replay_apply(r, &seat->chart);
  ReplayFeed feed = replay_feed(r, &seat->chart);
  double at;
  int ka, right, turn = 0;
  const double late = way == BEHIND ? 340 : 0;
  for (double now = -1500; now < seat->chart.duration_ms + 1500 + late + frame; now += frame, ++turn) {
    s_drums = s_acts = s_shown = 0;
    const int silent = way == SILENT || (way == BEHIND && turn % 5 < 2);
    while (replay_take(&feed, now - late, &at, &ka, &right)) strike_at(&g, seat, at, ka, right, silent);
    if (way >= SILENT) advance_to(&g, seat, now - late, silent);
    if (seat->silent || (silent && (s_acts || s_shown))) {
      printf("FAIL %s: heard or seen in silence\n", c->name);
      s_fail = 1;
    }
    if (way == SILENT && (seat->judge_timer > 0 || seat->ring_timer > 0 || seat->hit_timer > 0 || seat->score_pop_timer > 0 || seat->combo_pop > 0 ||
                          seat->combo_announce_timer > 0 || seat->balloon_pop_timer > 0 || seat->fly_next || seat->score_add_next ||
                          seat->flash_l_don > 0 || seat->flash_r_don > 0 || seat->flash_l_ka > 0 || seat->flash_r_ka > 0)) {
      printf("FAIL %s: an effect in silence\n", c->name);
      s_fail = 1;
    }
    if (second && s_drums) {
      printf("FAIL %s: a silent drum sounds\n", c->name);
      s_fail = 1;
    }
    g.late_ms = turn % 5 * 6 - 12;  // the player's presses alone are moved by it
    game_update(&g, (float)(frame / 1000), now, 1, second && turn % 3 == 0 ? OTPV_BTN_SQUARE : second && turn % 7 == 0 ? OTPV_BTN_L : 0);
    if (way == SECOND) advance_seat(&g, seat, 0);
  }
  if (feed.next != r->input_count || seat->input_count) {
    printf("FAIL %s: %d of %d presses handed out, %d recorded again\n", c->name, feed.next, r->input_count, seat->input_count);
    s_fail = 1;
  }
  if (second && (!p1->input_count || p1->played.judge_offset_ms != 31 || !p1->played.judge_custom || seat->played.judge_offset_ms || seat->played.judge_custom)) {
    printf("FAIL %s: the first seat does not play as the player has it\n", c->name);
    s_fail = 1;
  }
  end_of(seat, e);
}

static void again(const Case* c) {
  static End played, seen;
  int presses = 0, plays = 0, special = 0, routes = 0;
  for (unsigned seed = 1; seed <= 12; ++seed) {
    perform(c, seed * 77, seed % 4 ? 30.0 * (seed % 4) : 5);
    end_of(p1, &played);
    const char* apart = c->apart;
    if (*apart == 'G')
      for (int i = 0; i < played.notes; ++i) special += played.kind[i] == OTPV_NOTE_KADON && (played.state[i] == 1 || played.state[i] == 2);
    if (*apart == 'C') special += played.counts[8];
    if (*apart == 'F') special += played.counts[6] + played.counts[7];
    for (int i = 0; i < played.branches; ++i) routes |= 1 << (played.route[i] + 1);
    OnlinePlay play = make_play(&g, p1, 0);
    char* text = replay_write(&play, seed % 2);
    Replay* r = read_text_of(text);
    if (!r || r->input_count != play.input_count || r->flipped_count != play.flipped_count || (c->random && !r->flipped_count)) {
      printf("FAIL %s: the record does not come back\n", c->name);
      s_fail = 1;
    } else {
      static const double FRAMES[] = {1000 / 60.0, 1000 / 30.0, 100, 7, 777};
      for (int f = 0; f < 5; ++f) {
        char what[128];
        for (int way = 0; way < WAYS; ++way) {
          snprintf(what, sizeof what, "%s, play %u, frames of %.1f ms, %s", c->name, seed, FRAMES[f], WAY[way]);
          play_again(c, r, FRAMES[f], way, &seen);
          compare(what, &played, &seen);
        }
      }
      presses += r->input_count;
      ++plays;
    }
    replay_free(r);
    free(text);
    free_play(&play);
  }
  printf("     %-34s %d plays of %d presses", c->name, plays, presses);
  if (*c->apart && *c->apart != 'B') printf(", %d of its own notes struck", special);
  if (*c->apart == 'B') printf(", routes seen %s%s%s", routes & 2 ? "N" : "", routes & 4 ? "E" : "", routes & 8 ? "M" : "");
  printf("\n");
  if ((*c->apart && *c->apart != 'B' && !special) || (*c->apart == 'B' && routes != 14)) {
    printf("FAIL %s: what it is about never happened\n", c->name);
    s_fail = 1;
  }
}

#define MIX "1212121211221122,\n3003400450000008,\n1010221030104020,\n60000008,\n7000000000000800,\n"
#define FORKS "1212121211221122,\n#SECTION\n#BRANCHSTART p,60,90\n#N\n1111,\n1010,\n#E\n12121212,\n7008,\n#M\n1212121212121212,\n1122,\n#BRANCHEND\n" \
  "#SECTION\n1212,\n#BRANCHSTART r,1,8\n#N\n1000,\n#E\n1200,\n#M\n1221,\n#BRANCHEND\n5000000800000000,\n1121,\n#BRANCHSTART r,9,12\n#N\n1000,\n#E\n1200,\n#M\n1221,\n#BRANCHEND\n1121211270080000,\n1000,"
static const Case CASES[] = {
    {"notes, rolls and balloons", "BALLOON:4\n", MIX "9000000000000800,\n1212,", 0, 0, 0, ""},
    {"OFFSET -2.37", "BALLOON:4\nOFFSET:-2.37\n", MIX "1212,", 0, 0, 0, ""},
    {"OFFSET 0.613, judged 20 ms late", "BALLOON:4\nOFFSET:0.613\n", MIX "1212,", 0, 0, 20, ""},
    {"judged 35 ms early", "BALLOON:4\nOFFSET:-1\n", MIX "1212,", 0, 0, -35, ""},
    {"every colour turned", "BALLOON:4\n", MIX "1212,", 1, 0, 0, ""},
    {"some turned", "BALLOON:4\nOFFSET:-0.5\n", MIX "1212,", 0, 1, 0, ""},
    {"every one and some again", "BALLOON:4\n", MIX "1212,", 1, 2, 0, ""},
    {"branches", "BALLOON:3,6\nOFFSET:-1.5\n", FORKS, 0, 0, 0, "B"},
    {"branches, some turned", "BALLOON:3,6\n", FORKS, 0, 2, 0, "B"},
    {"Kadon", "", "G0G01G2G,\nG1G2G1G2,\n#BPMCHANGE 240\nGGGG,\n1G2G1G2G,\n0000,", 0, 0, 0, "G"},
    {"Kadon, turned", "OFFSET:-1\n", "G0G01G2G,\nG1G2G1G2,\nGGGG,\n1G2G1G2G,\n0000,", 1, 2, 0, "G"},
    {"mines", "", "1C2C1C2C,\n1C1C2C2C1C1C2C2C,\nC1C2CC11,\n0000,", 0, 0, 0, "C"},
    {"Ad-Libs", "OFFSET:0.2\n", "1F2F1F2F,\n1F1F2F2F1F1F2F2F,\nFFFF,\n0000,", 0, 0, 0, "F"},
};

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  s_dir = argv[1];
  reading();
  writing();
  printf("played again\n");
  for (size_t i = 0; i < sizeof CASES / sizeof *CASES; ++i) again(&CASES[i]);
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "PASSED");
  return s_fail;
}
