#include "frames_vita.h"

#include <psp2/display.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "don3d.h"
#include "don_poses.h"
#include "gfx.h"
#include "log_vita.h"
#include "pace.h"
#include "threads_vita.h"
#include "work.h"

#define LATE_US 25000  // half a refresh over one: the picture before stayed for a second one
#define SO_FAR_US 30000000u
#define HELD_US 40000   // a frame that long, or a picture that stays for HELD_REPEATS more refreshes, gets a line
#define HELD_REPEATS 2
#define HELD_LINES 200  // of one run
#define HELD_AROUND 3   // frames before and after it that are looked at: it shows in the display's part before the CPU's
#define KEPT 32

// ---------------------------------------------------------------- what the display does
// vita2d's display callback, on a thread of GXM's own: SetFrameBuf once the GPU is through with a picture, then a wait
// for the refresh that brings it. Both are wrapped at link time.
typedef struct {
  unsigned at;                         // the refresh the picture comes on with
  int waited_us, set_us, blank_us;     // for the picture since the last refresh; to set it; for the refresh
} Shown;
static Shown g_shown[KEPT];
static PaceDisplay g_display;
static volatile unsigned g_display_turn;  // odd while it is written
static uint64_t g_called_back;            // when the callback before ended
static volatile int g_display_priority, g_display_cores;

int __real_sceDisplaySetFrameBuf(const SceDisplayFrameBuf* fb, SceDisplaySetBufSync sync);
int __real_sceDisplayWaitVblankStart(void);

static void display_write(const PaceDisplay* d) {
  ++g_display_turn;
  __sync_synchronize();
  g_display = *d;
  __sync_synchronize();
  ++g_display_turn;
}

static PaceDisplay display_read(void) {
  PaceDisplay d;
  unsigned turn;
  do {
    turn = g_display_turn;
    __sync_synchronize();
    d = g_display;
    __sync_synchronize();
  } while ((turn & 1) || turn != g_display_turn);
  return d;
}

int __wrap_sceDisplaySetFrameBuf(const SceDisplayFrameBuf* fb, SceDisplaySetBufSync sync) {
  if (!fb) return __real_sceDisplaySetFrameBuf(fb, sync);
  if (!g_display_priority) {
    SceKernelThreadInfo me = {0};
    me.size = sizeof me;
    sceKernelGetThreadInfo(sceKernelGetThreadId(), &me);
    g_display_cores = me.currentCpuAffinityMask;
    g_display_priority = me.currentPriority ? me.currentPriority : -1;
    // Nothing a helper does may keep a finished picture from the display.
    if (me.currentPriority > PRIORITY_MUSIC) sceKernelChangeThreadPriority(sceKernelGetThreadId(), PRIORITY_MUSIC);
  }
  gfx_vita_shown(fb->base);
  const uint64_t since = sceKernelGetProcessTimeWide();
  const int result = __real_sceDisplaySetFrameBuf(fb, sync);
  PaceDisplay d = g_display;
  ++d.shown;
  d.shown_at = (unsigned)sceDisplayGetVcount() + 1;
  g_shown[d.shown % KEPT] = (Shown){d.shown_at, g_called_back ? (int)(since - g_called_back) : 0,
                                    (int)(sceKernelGetProcessTimeWide() - since), 0};
  display_write(&d);
  return result;
}

int __wrap_sceDisplayWaitVblankStart(void) {
  const uint64_t since = sceKernelGetProcessTimeWide();
  const int result = __real_sceDisplayWaitVblankStart();
  PaceDisplay d = g_display;
  d.blank = (unsigned)sceDisplayGetVcount();
  d.blank_us = g_called_back = sceKernelGetProcessTimeWide();
  g_shown[d.shown % KEPT].blank_us = (int)(d.blank_us - since);
  display_write(&d);
  return result;
}

// ---------------------------------------------------------------- the frames
typedef struct {
  int screen, unseen, whole, us[FRAME_PARTS], fence_us;
  int ran_us;                  // the thread's own, of the frame's time
  unsigned preempted, began;   // times; and the refresh in which it was begun
  uint64_t done, told_us;
  uint64_t touched_us;         // when the stroke it shows was seen, 0 without one
} Frame;
static Frame g_frames[KEPT];
#define WORK_US 20000            // what a frame that long went to is kept, for the line about it
static char g_work[KEPT][200];
static unsigned g_handed, g_counted, g_began;
static uint64_t g_told_us, g_last;
static Pace g_pace;
static int g_gpu_us;           // what it usually takes
static uint64_t g_touched_us;  // the frame at hand's
static struct { int count, us, most_us; } g_touches;

static struct {
  int frames, late, late_unseen;
  int slowest[5], slowest_unseen;  // the frame's whole time, its three parts and the GPU's
  int gpu_most, cpu_most;
  int repeats, repeats_most, repeats_unseen, uneven;  // refreshes without a new picture; steps told unlike shown
  int way, way_most;           // refreshes from the buttons to the picture
  int else_most;               // us of the CPU beside the three parts
  int poses[2];                // the Don's when this screen began: made in their own frame, and before
  uint64_t begun, told, last, cpu_us, gpu_us;
} g_here;
static int g_screen = -1;

static void tell(const char* what) {
  const int n = g_here.frames ? g_here.frames : 1, s = (int)((g_here.last - g_here.begun) / 1000000);
  if (!g_here.frames) return;
  log_line("screen %d %s %d s: %d frames, %d late, and %d behind the cover | us, CPU %d and %d at most, GPU %d and %d at most | "
           "slowest %d: update %d don %d render %d, GPU %d; behind the cover %d",
           g_screen, what, s, g_here.frames, g_here.late, g_here.late_unseen, (int)(g_here.cpu_us / (unsigned)n), g_here.cpu_most,
           (int)(g_here.gpu_us / (unsigned)n), g_here.gpu_most, g_here.slowest[0], g_here.slowest[1], g_here.slowest[2], g_here.slowest[3],
           g_here.slowest[4], g_here.slowest_unseen);
  const int way10 = g_here.way * 10 / n;
  log_line("screen %d: %d of the Don's poses made in their own frame, %d before", g_screen, poses_made(0) - g_here.poses[0],
           poses_made(1) - g_here.poses[1]);
  don3d_tell();
  log_line("screen %d on the display: %d refreshes repeated a picture, %d in a row at most, and %d behind the cover; %d steps told "
           "unlike shown | %d.%d refreshes from the buttons to the picture, %d at most | us beside the CPU's three parts, %d at most",
           g_screen, g_here.repeats, g_here.repeats_most, g_here.repeats_unseen, g_here.uneven, way10 / 10, way10 % 10, g_here.way_most,
           g_here.else_most);
}

void frames_clocks(char* out, int size) {
  uint32_t a = 1;
  int least = 1 << 30;
  for (int i = 0; i < 2; ++i) {
    const uint64_t since = sceKernelGetProcessTimeWide();
    // Each add waits for the one before: a cycle each. An interrupt only makes it longer.
    for (int k = 320; k > 0; --k) __asm__ volatile(".rept 64\n add %0, %0, %0\n .endr\n" : "+r"(a));
    const int us = (int)(sceKernelGetProcessTimeWide() - since);
    if (us < least) least = us;
  }
  snprintf(out, (size_t)size, "clocks %d/%d/%d/%d, CPU by a loop %d", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(),
           scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency(), 320 * 64 / (least > 0 ? least : 1));
}

// Something outside the game may set others while it runs, and the picture stops for some refreshes then.
static void watch_clocks(void) {
  static int was;
  const int now = scePowerGetArmClockFrequency() * 1000 + scePowerGetGpuClockFrequency();
  if (was && now != was) {
    char clocks[80];
    frames_clocks(clocks, sizeof clocks);
    log_line("other %s; the CPU was at %d, the GPU at %d", clocks, was / 1000, was % 1000);
  }
  was = now;
}

const char* frames_told(void) {
  static char text[200];
  const char *work = work_told(), *locks = locks_told();
  snprintf(text, sizeof text, "%s%s%s", work, *work && *locks ? "; " : "", locks);
  return text;
}

// The frames around `n`, of which one was held up.
static void tell_held(unsigned n) {
  static int lines;
  const Frame* f = &g_frames[n % KEPT];
  Shown most = {0};
  int repeats = 0;
  if (++lines > HELD_LINES) return;
  for (unsigned k = n - HELD_AROUND; k != n + HELD_AROUND + 1; ++k) {
    const Shown* s = &g_shown[k % KEPT];
    if (g_frames[k % KEPT].whole > f->whole) f = &g_frames[k % KEPT];
    repeats += (int)(s->at - g_shown[(k - 1) % KEPT].at) - 1;
    if (s->waited_us > most.waited_us) most.waited_us = s->waited_us;
    if (s->set_us > most.set_us) most.set_us = s->set_us;
    if (s->blank_us > most.blank_us) most.blank_us = s->blank_us;
  }
  const char* const work = g_work[(f - g_frames) % KEPT];
  log_line("held up, screen %d%s: %d ms, %d refreshes repeated | us: top %d input %d update %d don %d render %d (GPU's fence %d) end %d swap %d; "
           "the thread ran %d, preempted %u times | the display: %d for a picture, %d to set it, %d for the refresh | clocks %d/%d%s%s",
           f->screen, f->unseen ? " behind the cover" : "", f->whole / 1000, repeats, f->us[FRAME_TOP], f->us[FRAME_INPUT],
           f->us[FRAME_UPDATE], f->us[FRAME_DON], f->us[FRAME_RENDER], f->fence_us, f->us[FRAME_END], f->us[FRAME_SWAP], f->ran_us,
           f->preempted, most.waited_us, most.set_us, most.blank_us, scePowerGetArmClockFrequency(), scePowerGetGpuClockFrequency(), *work ? " | work: " : "", work);
}

// A frame is counted when its picture is on the display and the GPU's time for it is known.
static void count(unsigned n, int shown) {
  static unsigned held;
  const Frame *f = &g_frames[n % KEPT], *before = &g_frames[(n - 1) % KEPT];
  const int cpu = f->us[FRAME_UPDATE] + f->us[FRAME_DON] + f->us[FRAME_RENDER], gpu = gfx_vita_gpu_us(n);
  const int beside = f->us[FRAME_TOP] + f->us[FRAME_INPUT] + f->us[FRAME_END];
  if (f->screen != g_screen) {
    tell("left after");
    memset(&g_here, 0, sizeof g_here);
    g_screen = f->screen;
    g_here.begun = g_here.told = f->done;
    for (int by = 0; by < 2; ++by) g_here.poses[by] = poses_made(by);
  }
  g_gpu_us += (gpu - g_gpu_us) / 8;
  g_here.last = f->done;
  ++g_here.frames;
  if (f->unseen) {
    g_here.late_unseen += f->whole > LATE_US;
    if (f->whole > g_here.slowest_unseen) g_here.slowest_unseen = f->whole;
  } else {
    g_here.late += f->whole > LATE_US;
    if (cpu > g_here.cpu_most) g_here.cpu_most = cpu;
    if (gpu > g_here.gpu_most) g_here.gpu_most = gpu;
    if (beside > g_here.else_most) g_here.else_most = beside;
    if (f->whole > g_here.slowest[0])
      memcpy(g_here.slowest, (int[5]){f->whole, f->us[FRAME_UPDATE], f->us[FRAME_DON], f->us[FRAME_RENDER], gpu}, sizeof g_here.slowest);
  }
  g_here.cpu_us += (unsigned)cpu;
  g_here.gpu_us += (unsigned)gpu;
  int repeats = 0;
  if (shown && f->touched_us) {
    const PaceDisplay d = display_read();
    const int us = (int)((double)(int64_t)(d.blank_us - f->touched_us) + (int)(g_shown[n % KEPT].at - d.blank) * PACE_REFRESH_US);
    ++g_touches.count;
    g_touches.us += us;
    if (us > g_touches.most_us) g_touches.most_us = us;
  }
  if (shown && n > 1) {
    const int came = (int)(g_shown[n % KEPT].at - g_shown[(n - 1) % KEPT].at), way = (int)(g_shown[n % KEPT].at - f->began);
    repeats = came > 1 ? came - 1 : 0;
    if (f->unseen) g_here.repeats_unseen += repeats;
    else {
      g_here.repeats += repeats;
      if (repeats > g_here.repeats_most) g_here.repeats_most = repeats;
      g_here.uneven += (int)lround((double)(f->told_us - before->told_us) / PACE_REFRESH_US) != came;
    }
    g_here.way += way;
    if (way > g_here.way_most) g_here.way_most = way;
  }
#ifdef OTPV_BENCH
  static int trace;
  if (f->whole > 60000) {
    sceClibPrintf("OTPV_PACE before: frame %u began %u on %u told %u\n", n - 1, before->began, g_shown[(n - 1) % KEPT].at, (unsigned)before->told_us);
    trace = 12;
  }
  if (trace && trace--)
    sceClibPrintf("OTPV_PACE frame %u began %u on %u: shown after %d us, told after %d us, the clock's %d us\n", n, f->began, g_shown[n % KEPT].at,
                  (int)((g_shown[n % KEPT].at - g_shown[(n - 1) % KEPT].at) * PACE_REFRESH_US), (int)(f->told_us - before->told_us),
                  (int)(f->done - f->whole - before->done + before->whole));
#endif
  if (!held && n > HELD_AROUND && (f->whole > HELD_US || repeats >= HELD_REPEATS)) held = n;
  if (held && n - held >= HELD_AROUND) {
    tell_held(held);
    held = 0;
  }
  if (f->done - g_here.told < SO_FAR_US) return;
  g_here.told = f->done;
  tell("so far,");
}

void frames_touched(uint64_t seen_us) { g_touched_us = seen_us; }

void frames_touches_shown(int* count, int* us, int* most_us) {
  *count = g_touches.count;
  *us = g_touches.us;
  *most_us = g_touches.most_us;
  memset(&g_touches, 0, sizeof g_touches);
}

uint64_t frames_begin(uint64_t now_us) {
  g_began = (unsigned)sceDisplayGetVcount();
  const PaceDisplay d = display_read();
  return g_told_us = pace_begin(&g_pace, now_us, g_began, &d, g_handed, g_last, g_gpu_us);
}

void frames_done(int screen, int unseen, const int us[FRAME_PARTS]) {
  static SceKernelThreadInfo was;
  const uint64_t now = sceKernelGetProcessTimeWide();
  SceKernelThreadInfo me = {0};
  me.size = sizeof me;
  sceKernelGetThreadInfo(sceKernelGetThreadId(), &me);
  Frame* f = &g_frames[++g_handed % KEPT];
  *f = (Frame){.screen = screen, .unseen = unseen, .whole = g_last ? (int)(now - g_last) : 0, .fence_us = gfx_vita_fence_us(),
               .ran_us = (int)(me.runClocks - was.runClocks), .preempted = me.threadPreemptCount - was.threadPreemptCount,
               .began = g_began, .done = now, .told_us = g_told_us, .touched_us = g_touched_us};
  g_touched_us = 0;
  memcpy(f->us, us, sizeof f->us);
  char* const work = g_work[g_handed % KEPT];
  work[0] = 0;
  if (f->whole > WORK_US) snprintf(work, sizeof g_work[0], "%s", frames_told());
  was = me;
  g_last = now;
  // The next picture's place is still needed by the display's thread, and the GPU's time for one comes with the next.
  while (g_counted != g_handed) {
    const int shown = (int)(display_read().shown - g_counted) >= 2;
    if (!shown && g_handed - g_counted < KEPT - 2 * HELD_AROUND) break;
    ++g_counted;
    count(g_counted, shown);
  }
  if (g_handed % 8 == 0) watch_clocks();
  if (g_handed == 240)
    log_line("display: its thread has priority %d and cores %x; a frame is shown %d refreshes after it begins", g_display_priority,
             (unsigned)g_display_cores, g_pace.depth);
}
