#include "touch_vita.h"

#include <psp2/kernel/processmgr.h>
#include <psp2/touch.h>
#include <string.h>

#include "log_vita.h"
#include "threads_vita.h"

// The panel is sampled 60 times a second, on a beat of its own. sceTouchPeek only ever gives the latest sample, and
// sceTouchRead, which gives those before it, waits when there is no new one, which the game's thread must not do.
#define LOOK_US 4000
#define STALE_US 100000  // what is older when a frame gets to it was meant for something else

static SceKernelLwMutexWork g_lock;  // also around the look itself: the samples stay in their order
static TouchSample g_kept[TOUCH_KEPT], g_last;
static uint64_t g_kept_us[TOUCH_KEPT];
static int g_count;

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
  return 1;
}

static int watch_thread(SceSize size, void* arg) {
  (void)size; (void)arg;
  for (;;) {
    TouchSample now;
    sceKernelLockLwMutex(&g_lock, 1, NULL);
    if (look(&now) && !touch_same_fingers(&now, &g_last)) {
      if (g_count == TOUCH_KEPT) {
        --g_count;
        memmove(g_kept, g_kept + 1, sizeof *g_kept * (size_t)g_count);
        memmove(g_kept_us, g_kept_us + 1, sizeof *g_kept_us * (size_t)g_count);
      }
      g_kept_us[g_count] = sceKernelGetProcessTimeWide();
      g_kept[g_count++] = g_last = now;
    }
    sceKernelUnlockLwMutex(&g_lock, 1);
    sceKernelDelayThread(LOOK_US);
  }
  return 0;
}

void touch_start(void) {
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  sceKernelCreateLwMutex(&g_lock, "otpv_touch", 0, 0, NULL);
  const SceUID thread = sceKernelCreateThread("otpv_touch", watch_thread, PRIORITY_TOUCH, 0x4000, 0, CORE_HELPERS, NULL);
  // Without it there is still the look of every frame.
  if (thread < 0 || sceKernelStartThread(thread, 0, NULL) < 0) log_line("touch: no thread to watch the panel (%08x)", (unsigned)thread);
}

int touch_take(TouchSample* out) {
  int count = 0;
  const uint64_t now_us = sceKernelGetProcessTimeWide();
  sceKernelLockLwMutex(&g_lock, 1, NULL);
  for (int i = 0; i < g_count; ++i)
    if (g_kept_us[i] + STALE_US > now_us) out[count++] = g_kept[i];
  g_count = 0;
  if (look(&out[count])) g_last = out[count++];
  sceKernelUnlockLwMutex(&g_lock, 1);
  return count;
}
