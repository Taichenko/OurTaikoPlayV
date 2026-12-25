#include "frames_vita.h"

#include <psp2/kernel/processmgr.h>
#include <stdint.h>
#include <string.h>

#include "gfx.h"
#include "log_vita.h"

#define LATE_US 25000  // half a refresh over one: the picture before stayed for a second one
#define SO_FAR_US 30000000u

static struct {
  int frames, late, late_unseen;
  int slowest[5], slowest_unseen;  // the frame's whole time, its three parts and the GPU's
  int gpu_most, cpu_most;
  uint64_t begun, told, cpu_us, gpu_us;
} g_here;
static int g_screen = -1;
static uint64_t g_last;

static void tell(const char* what) {
  const int n = g_here.frames ? g_here.frames : 1, s = (int)((g_last - g_here.begun) / 1000000);
  if (!g_here.frames) return;
  log_line("screen %d %s %d s: %d frames, %d late, and %d behind the cover | us, CPU %d and %d at most, GPU %d and %d at most | "
           "slowest %d: update %d don %d render %d, GPU %d; behind the cover %d",
           g_screen, what, s, g_here.frames, g_here.late, g_here.late_unseen, (int)(g_here.cpu_us / (unsigned)n), g_here.cpu_most,
           (int)(g_here.gpu_us / (unsigned)n), g_here.gpu_most, g_here.slowest[0], g_here.slowest[1], g_here.slowest[2], g_here.slowest[3],
           g_here.slowest[4], g_here.slowest_unseen);
}

void frames_done(int screen, int unseen, int update_us, int don_us, int render_us) {
  const uint64_t now = sceKernelGetProcessTimeWide();
  const int whole = g_last ? (int)(now - g_last) : 0, cpu = update_us + don_us + render_us, gpu = gfx_vita_gpu_us();
  if (screen != g_screen) {
    tell("left after");
    memset(&g_here, 0, sizeof g_here);
    g_screen = screen;
    g_here.begun = g_here.told = now;
  }
  g_last = now;
  ++g_here.frames;
  if (unseen) {
    g_here.late_unseen += whole > LATE_US;
    if (whole > g_here.slowest_unseen) g_here.slowest_unseen = whole;
  } else {
    g_here.late += whole > LATE_US;
    if (cpu > g_here.cpu_most) g_here.cpu_most = cpu;
    if (gpu > g_here.gpu_most) g_here.gpu_most = gpu;
    if (whole > g_here.slowest[0]) memcpy(g_here.slowest, (int[5]){whole, update_us, don_us, render_us, gpu}, sizeof g_here.slowest);
  }
  g_here.cpu_us += (unsigned)cpu;
  g_here.gpu_us += (unsigned)gpu;
  if (now - g_here.told < SO_FAR_US) return;
  g_here.told = now;
  tell("so far,");
}
