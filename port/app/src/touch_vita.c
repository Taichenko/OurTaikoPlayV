#include "touch_vita.h"

#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>
#include <string.h>

#include "audio.h"
#include "bench_vita.h"
#include "frames_vita.h"
#include "log_vita.h"
#include "threads_vita.h"

// The panel is sampled 60 times a second, on a beat of its own. sceTouchPeek only ever gives the latest sample, and
// sceTouchRead, which gives those before it, waits when there is no new one, which the game's thread must not do.
#define LOOK_US 2000
#define STALE_US 100000  // what is older when a frame gets to it was meant for something else

static SceKernelLwMutexWork g_lock;  // also around the look itself: the samples stay in their order
static TouchSample g_kept[TOUCH_KEPT], g_last;
static uint64_t g_kept_us[TOUCH_KEPT];
static int g_count;
static int (*g_struck)(int x, int y);
static int g_told;       // what g_struck returned, until it is taken
static uint64_t g_told_us;
static struct { int strikes, us, most_us; } g_ahead, g_judged;  // of the frame that judges them; and until it had
static uint64_t g_taken_us;  // when the one at hand was seen, 0 without one

// The panel reports 1920x1088; the design canvas sits 2 screen px lower.
static int look(TouchSample* s) {
  SceTouchData touch;
  if (sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1) <= 0) return 0;
  s->count = touch.reportNum < TOUCH_FINGERS ? (int)touch.reportNum : TOUCH_FINGERS;
  for (int i = 0; i < s->count; ++i) {
    s->finger[i].id = touch.report[i].id;
    s->finger[i].x = touch.report[i].x;
    s->finger[i].y = touch.report[i].y - 4;
  }
  int x, y;
  const int id = bench_finger(&x, &y);
  if (id && s->count < TOUCH_FINGERS) {
    s->finger[s->count].id = 1000 + id;
    s->finger[s->count].x = x;
    s->finger[s->count++].y = y;
  }
  return 1;
}

static int watch_thread(SceSize size, void* arg) {
  (void)size; (void)arg;
  for (;;) {
    TouchSample now = {0};
    sceKernelLockLwMutex(&g_lock, 1, NULL);
    if (look(&now) && !touch_same_fingers(&now, &g_last)) {
      if (g_count == TOUCH_KEPT) {
        --g_count;
        memmove(g_kept, g_kept + 1, sizeof *g_kept * (size_t)g_count);
        memmove(g_kept_us, g_kept_us + 1, sizeof *g_kept_us * (size_t)g_count);
      }
      const uint64_t now_us = g_kept_us[g_count] = sceKernelGetProcessTimeWide();
      for (int i = 0; i < now.count && !g_told && g_struck; ++i) {
        int known = 0;
        while (known < g_last.count && g_last.finger[known].id != now.finger[i].id) ++known;
        if (known == g_last.count && (g_told = g_struck(now.finger[i].x, now.finger[i].y))) g_told_us = now_us;
      }
      g_kept[g_count++] = g_last = now;
    }
    sceKernelUnlockLwMutex(&g_lock, 1);
    sceKernelDelayThread(LOOK_US);
  }
  return 0;
}

void touch_start(int (*struck)(int x, int y)) {
  g_struck = struck;
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  sceKernelCreateLwMutex(&g_lock, "otpv_touch", 0, 0, NULL);
  const SceUID thread = sceKernelCreateThread("otpv_touch", watch_thread, PRIORITY_TOUCH, 0x4000, 0, CORE_HELPERS, NULL);
  // Without it there is still the look of every frame.
  if (thread < 0 || sceKernelStartThread(thread, 0, NULL) < 0) log_line("touch: no thread to watch the panel (%08x)", (unsigned)thread);
}

int touch_take(TouchSample* out, uint64_t now_us, int* struck) {
  int count = 0;
  sceKernelLockLwMutex(&g_lock, 1, NULL);
  for (int i = 0; i < g_count; ++i)
    if (g_kept_us[i] + STALE_US > now_us) {
      out[count] = g_kept[i];
      out[count++].age_ms = g_kept_us[i] < now_us ? (double)(now_us - g_kept_us[i]) / 1000.0 : 0.0;
    }
  g_count = 0;
  out[count].age_ms = 0;
  if (look(&out[count])) g_last = out[count++];
  if ((*struck = g_told)) {
    const int us = (int)(sceKernelGetProcessTimeWide() - g_told_us);
    ++g_ahead.strikes;
    g_ahead.us += us;
    if (us > g_ahead.most_us) g_ahead.most_us = us;
    frames_touched(g_taken_us = g_told_us);
  }
  g_told = 0;
  sceKernelUnlockLwMutex(&g_lock, 1);
  return count;
}

void touch_judged(void) {
  if (!g_taken_us) return;
  const int us = (int)(sceKernelGetProcessTimeWide() - g_taken_us);
  g_taken_us = 0;
  ++g_judged.strikes;
  g_judged.us += us;
  if (us > g_judged.most_us) g_judged.most_us = us;
}

void touch_tell(void) {
  int sounds, us, most_us, pictures, seen_us, most_seen_us;
  audio_hits_heard(&sounds, &us, &most_us);
  frames_touches_shown(&pictures, &seen_us, &most_seen_us);
  if (g_ahead.strikes && sounds)
    log_line("touch drum: %d strikes seen %d us before their frame took them, %d at most; the sound began %d us after they were seen, %d at most",
             g_ahead.strikes, g_ahead.us / g_ahead.strikes, g_ahead.most_us, us / sounds, most_us);
  if (g_judged.strikes && pictures)
    log_line("touch drum: us after they were seen %d were judged %d, %d at most, and %d on the display %d, %d at most", g_judged.strikes,
             g_judged.us / g_judged.strikes, g_judged.most_us, pictures, seen_us / pictures, most_seen_us);
  memset(&g_ahead, 0, sizeof g_ahead);
  memset(&g_judged, 0, sizeof g_judged);
}
