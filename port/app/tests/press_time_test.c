// A player's presses go by the clock (late_ms), whatever time the frame is told: up to a refresh behind or ahead of it.
//   (objects of the game) press_time_test <empty folder>
#include "play_test.h"

#define DON OTPV_BTN_SQUARE
#define MISSED 9

static double s_late;

static void open_with(const char* body, int automatic, int offset, double rate) {
  open_chart("BALLOON:3\n", body, automatic);
  p1->played.judge_offset_ms = offset;
  g.song_rate = (float)rate;
}
// A frame at `ms` by the clock.
static void at(double ms, uint32_t press) {
  g.late_ms = s_late;
  game_update(&g, 1.0f / 60, ms + (p1->played.audio_offset_ms - s_late) * g.song_rate, 1, press);
}
static int state(int i) { return p1->chart.notes[i].missed ? MISSED : p1->chart.notes[i].state; }

static void cases(int offset, double rate) {
  printf("told %+g ms from the clock, judge offset %d, rate %g\n", -s_late, offset, rate);
  const double b = offset * rate, bad = BAD_MS * rate, ok = OK_MS * rate;
  open_with("1000,\n0000,", 0, offset, rate);
  at(b + bad - 30, 0);
  at(b + bad - 1, DON);
  want("1 ms before its window ends: bad, by the press", state(0), 3);
  want("counted once", p1->bad, 1);
  want("the press's own time", round(p1->last_offset_ms * 100), round((bad - 1) * 100));
  open_with("1000,\n0000,", 0, offset, rate);
  at(b + bad - 30, 0);
  at(b + bad + 1, DON);
  want("1 ms after: a miss", state(0), MISSED);
  want("counted once", p1->bad, 1);
  open_with("1000,\n0000,", 0, offset, rate);
  at(b + ok - 1, DON);
  want("1 ms inside ok", state(0), 2);
  // Notes 125 ms apart: the front one is gone by the clock, and the next one's early window is open.
  if (rate >= 1) {
    open_with("1100000000000000,\n0000,", 0, offset, rate);
    at(b + 40, 0);
    at(b + bad + 1, DON);
    want("the front note gone, the press is the next one's", state(0) == MISSED && state(1) >= 1 && state(1) <= 3, 1);
  }

  // A roll of a second, and a balloon.
  static const char* const LONG[2] = {"50000008,\n0000,", "70000008,\n0000,"};
  for (int k = 0; k < 2; ++k) {
    open_with(LONG[k], 0, offset, rate);
    const double end = p1->chart.notes[0].end_ms, start = p1->chart.notes[0].time_ms;
    at(b + start - 1, DON);
    want(k ? "a balloon: not before its start" : "a roll: not before its start", p1->rolls, 0);
    at(b + start + 1, DON);
    want("from its start on", p1->rolls, 1);
    at(b + end - 30, 0);
    at(b + end - 1, DON);
    want("to 1 ms before its end", p1->rolls, 2);
    want("it is still there", state(0), 0);
    at(b + end + 1, DON);
    want("not after", p1->rolls, 2);
    want("it is over", state(0), 4);
  }

  // A Kadon's second colour, 1 ms inside the wait and 1 ms after.
  for (int out = 0; out < 2; ++out) {
    open_with("G000,\n0000,", 0, offset, rate);
    at(b, DON);
    at(b + (out ? 51 : 49) * rate, OTPV_BTN_L);
    want(out ? "a Kadon after the wait" : "a Kadon within the wait", state(0), out ? 0 : 1);
  }

  // The record has the time that was judged.
  open_with("1000,\n0000,", 0, offset, rate);
  g.songs[g.sel_song].server = 1;
  p1->input_count = 0;
  at(b + 5, DON);
  want("recorded", p1->input_count, 1);
  want("at the time judged", p1->input_count ? p1->inputs[0].ms : -1, 5);
  g.songs[g.sel_song].server = 0;

  // It counts from the start of the music, as upstream's does: the first bar is at -OFFSET.
  static const char* const OFFSET[2] = {"OFFSET:-2\n", "OFFSET:0.5\n"};
  static const double BAR[2] = {2000, -500};
  for (int k = 0; k < 2; ++k) {
    open_chart(OFFSET[k], "1000,\n0000,", 0);
    p1->played.judge_offset_ms = offset;
    g.song_rate = (float)rate;
    g.songs[g.sel_song].server = 1;
    p1->input_count = 0;
    at(b + 5, DON);
    want("a chart with an OFFSET: judged as ever", round(p1->last_offset_ms * 100), 500);
    want("recorded by the music's time", p1->input_count == 1 ? p1->inputs[0].ms : -1e9, BAR[k] + 5);
    g.songs[g.sel_song].server = 0;
  }
}

// A finger that came down `age` ms before the frame at `ms` by the clock.
static void finger_at(double ms, double age) {
  g.touch_age_ms = age;
  if (!game_touch_drum(&g, 860, 980)) s_fail |= printf("FAIL no drum\n") > 0;
  at(ms, 0);
}
static void fingers(int offset, double rate) {
  printf("a finger judged at its own time, told %+g ms from the clock, judge offset %d, rate %g\n", -s_late, offset, rate);
  const double b = offset * rate, bad = BAD_MS * rate;
  open_with("1000,\n0000,", 0, offset, rate);
  at(b - 10 * rate, 0);
  finger_at(b + 6 * rate, 9);
  want("3 ms early, seen 6 ms late", round(p1->last_offset_ms * 100), round(-3 * rate * 100));
  want("the press before the frame's own time", p1->press_age_ms, 0);
  open_with("1000,\n0000,", 0, offset, rate);
  at(b + bad - 5, 0);
  finger_at(b + bad + 5, 10 / rate - 1);
  want("the note it still hit has not run out before it", state(0), 3);
  want("counted once", p1->bad, 1);
  open_with("1000,\n0000,", 0, offset, rate);
  at(b + 10, 0);
  finger_at(b + 20, 60);
  want("no earlier than the frame before", round(p1->last_offset_ms * 100), 1000);
  open_with("1000,\n0000,", 0, offset, rate);
  at(b - 700 * rate, 0);
  finger_at(b + 10, 8);
  want("after a stall: at the frame's", round(p1->last_offset_ms * 100), 1000);
}

int main(int argc, char** argv) {
  static const double LATE[3] = {0, -17, 17};
  if (argc < 2) return 2;
  s_dir = argv[1];
  for (int i = 0; i < 3; ++i) {
    s_late = LATE[i];
    cases(0, 1);
    cases(20, 1);
    cases(-20, 1);
    cases(20, 0.5);
    cases(-20, 1.5);
    fingers(0, 1);
    fingers(20, 0.5);
    fingers(-20, 1.5);

    // What a press 1 ms before a branch is decided does still counts for it, and one after does not.
    for (int out = 0; out < 2; ++out) {
      open_with("0000,\n1000,\n0001,\n#BRANCHSTART p,1,101\n#N\n1000,\n#E\n2000,\n#M\n3000,\n#BRANCHEND", 0, 0, 1);
      double decided = -1;
      for (int k = 0; k < p1->chart.event_count && decided < 0; ++k)
        if (p1->chart.events[k].kind == OTPV_EVENT_BRANCH) decided = p1->chart.events[k].time_ms;
      for (int k = 0; k < p1->chart.note_count; ++k)
        if (p1->chart.notes[k].branch < 0) p1->chart.notes[k].time_ms = decided;
      at(decided - 30, 0);
      at(decided + (out ? 1 : -1), DON);
      at(decided + 2, 0);
      want(out ? "a press after the decision" : "a press before the decision", p1->chart.branches[0].selected, !out);
    }

    // The delay of the settings is the clock's too: of 42 ms, two told frames (33 ms) after a press on time.
    open_with("1000,\n0000,", 0, 0, 1);
    p1->played.input_delay_ms = 42;
    s_late = 0;
    at(0, DON);
    at(16, 0);
    s_late = LATE[i];
    at(33 + s_late, 0);
    want("struck when it is due by the clock", state(0) != 0, s_late > 0);

    // AUTO goes by the told time, with its picture.
    open_with("0100,\n0000,", 1, 20, 1);
    const double note = p1->chart.notes[0].time_ms;
    at(note + s_late - 1, 0);
    want("auto before the note's picture", state(0), 0);
    at(note + s_late, 0);
    want("auto with it", state(0), 1);
  }
  game_fini(&g);
  printf("%s\n", s_fail ? "FAILED" : "PASSED");
  return s_fail;
}
