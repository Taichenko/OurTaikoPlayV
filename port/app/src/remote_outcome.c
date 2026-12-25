#include "remote_outcome.h"

#include "room_screen.h"  // OTPV_ROOMS

#ifdef OTPV_ROOMS

#include <stdio.h>

static RemoteOutcome g_outcome;
static int g_there;

const RemoteOutcome* remote_outcome(void) { return g_there ? &g_outcome : NULL; }

void remote_outcome_say(const RemoteOutcome* o) {
  g_there = o != NULL;
  if (o && o != &g_outcome) g_outcome = *o;
}

int remote_differences(const RemoteStats* theirs, const RemoteStats* ours, char* out, size_t size) {
  const struct { const char* name; double a, b; } all[] = {
      {"Score", theirs->score, ours->score}, {"Good", theirs->good, ours->good}, {"Ok", theirs->ok, ours->ok}, {"Bad", theirs->bad, ours->bad},
      {"MaxCombo", theirs->max_combo, ours->max_combo}, {"Rolls", theirs->rolls, ours->rolls}, {"AdLibGood", theirs->ad_lib_good, ours->ad_lib_good},
      {"AdLibOk", theirs->ad_lib_ok, ours->ad_lib_ok}, {"Mines", theirs->mines, ours->mines}, {"GaugePoints", theirs->gauge, ours->gauge},
      {"IsClear", theirs->cleared, ours->cleared}, {"Crown", theirs->crown, ours->crown}};
  int count = 0;
  size_t at = 0;
  if (size) out[0] = 0;
  for (int i = 0; i < (int)(sizeof all / sizeof *all); ++i) {
    if (all[i].a == all[i].b) continue;
    if (at < size) at += (size_t)snprintf(out + at, size - at, "%s%s %.10g/%.10g", count ? ", " : "", all[i].name, all[i].a, all[i].b);
    ++count;
  }
  return count;
}

#endif  // OTPV_ROOMS
