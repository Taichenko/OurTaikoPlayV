// De-risk spike: does the Rust judgment core build and run on a real Vita?
//
// It answers the only question both candidate architectures rest on — can `ourtaiko-play` +
// `ourtaiko-tjaparser` (Tier-3 `armv7-sony-vita-newlibeabihf`) parse a chart and judge a whole
// song on a Cortex-A9 at a sane speed? No rendering beyond a few lines of text, no audio.
//
// Put a chart at ux0:data/ourtaiko/chart.tja, build, install, run. Results are written to
// ux0:data/ourtaiko/selftest.txt and shown on screen. START exits.
//
// The numbers to look at:
//   parse    ms for the whole TJA -> chart (includes the content hash)
//   advance  µs per autoplay step (one per frame; must be far below 16 666)
//   judge    µs per ot_hit (a press must cost nothing)
//   notes/s  how many notes the chart has, to sanity-check against a desktop run

#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <vita2d.h>

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "ourtaiko_core.h"

#define CHART_PATH "ux0:data/ourtaiko/chart.tja"
#define OUT_PATH "ux0:data/ourtaiko/selftest.txt"
#define COURSE "Oni"
#define FRAME 0.016666666666666666

static char report[8192];
static int report_len;

static void out(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  const int n = vsnprintf(report + report_len, sizeof report - (size_t)report_len, fmt, ap);
  va_end(ap);
  if (n > 0) report_len += n;
  if (report_len > (int)sizeof report - 2) report_len = (int)sizeof report - 2;
}

static unsigned char chart_text[512 * 1024];
static size_t chart_len;

static size_t read_chart(void) {
  SceUID fd = sceIoOpen(CHART_PATH, SCE_O_RDONLY, 0);
  if (fd < 0) return 0;
  const int n = sceIoRead(fd, chart_text, sizeof chart_text);
  sceIoClose(fd);
  return n > 0 ? (size_t)n : 0;
}

static void write_report(void) {
  SceUID fd = sceIoOpen(OUT_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
  if (fd < 0) return;
  sceIoWrite(fd, report, (SceSize)report_len);
  sceIoClose(fd);
}

int main(void) {
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);

  report_len = 0;
  out("ourtaiko vita spike — %s\n", ot_version());
  out("core: travel=%.0f half_w=%.0f measure_w=%.0f\n", ot_travel_default(), ot_note_half_width(),
      ot_measure_width());

  chart_len = read_chart();
  if (chart_len == 0) {
    out("no chart at %s\n", CHART_PATH);
  } else {
    char* err = NULL;
    const uint64_t t0 = sceKernelGetProcessTimeWide();
    OtSong* song = ot_load((const char*)chart_text, chart_len, COURSE, &err);
    const uint64_t t1 = sceKernelGetProcessTimeWide();

    if (!song) {
      out("load failed: %s\n", err ? err : "(no message)");
      ot_string_free(err);
    } else {
      const int notes = (int)ot_note_count(song);
      out("title   : %s\n", ot_song_title(song));
      out("hash    : %s\n", ot_song_hash(song));
      out("level   : %d   notes: %d   chart: %.2f s\n", ot_song_level(song), notes,
          ot_song_duration(song));
      out("parse   : %.2f ms  (%d bytes)\n", (double)(t1 - t0) / 1000.0, (int)chart_len);

      err = NULL;
      OtSession* play = ot_play(song, OT_ROUTE_AUTO, 1.0, &err);
      if (!play) {
        out("play failed: %s\n", err ? err : "(no message)");
        ot_string_free(err);
      } else {
        const double duration = ot_song_duration(song);
        OtJudged buf[128];
        OtVisible visible[128];

        // Autoplay the whole song at 60 Hz, exactly as the renderer's loop will.
        unsigned counts[4] = {0, 0, 0, 0};
        unsigned total = 0, appears = 0;
        uint64_t step_ns = 0, worst_ns = 0;
        for (double t = 0.0; t < duration; t += FRAME) {
          const uint64_t a = sceKernelGetProcessTimeWide();
          const uint32_t n = ot_advance(play, t, true, buf, 128);
          const uint64_t b = sceKernelGetProcessTimeWide();
          step_ns += b - a;
          if (b - a > worst_ns) worst_ns = b - a;
          for (uint32_t i = 0; i < n; ++i) {
            if (buf[i].judgment >= 0 && buf[i].judgment < 4) ++counts[buf[i].judgment];
            ++total;
          }
          appears = ot_visible(play, t, ot_travel_default(), visible, 128);
          if (appears > 128) appears = 128;
        }
        const double frames = duration / FRAME;
        out("advance : %.1f us avg, %.1f us worst, %.0f frames\n", step_ns / 1000.0 / frames,
            worst_ns / 1000.0, frames);
        out("judged  : %u  good=%u ok=%u bad=%u roll=%u\n", total, counts[0], counts[1],
            counts[2], counts[3]);

        // A press must be free: hammer the hit path a few thousand times.
        const uint64_t h0 = sceKernelGetProcessTimeWide();
        int32_t j = -1;
        for (int i = 0; i < 5000; ++i) ot_hit(play, (i & 1) != 0, duration * 0.5, &j, buf, 128);
        const uint64_t h1 = sceKernelGetProcessTimeWide();
        out("hit     : %.2f us per press\n", (double)(h1 - h0) / 5000.0);

        OtSummary sum;
        ot_summary(play, &sum);
        out("summary : hits=%u early=%u late=%u", sum.hits, sum.early, sum.late);
        if (sum.has_mean) out(" mean=%.2f ms", sum.mean_ms);
        if (sum.has_deviation) out(" dev=%.2f ms", sum.deviation_ms);
        out("\n");

        ot_session_free(play);
      }
      ot_song_free(song);
    }
  }

  write_report();

  // ---- put the same report on screen
  vita2d_init();
  vita2d_set_clear_color(0xFF101018);
  vita2d_pvf* font = vita2d_load_default_pvf();

  int running = 1;
  while (running) {
    SceCtrlData pad;
    if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && (pad.buttons & SCE_CTRL_START)) running = 0;

    vita2d_start_drawing();
    vita2d_clear_screen();
    int y = 24;
    const char* p = report;
    while (*p && y < 540) {
      const char* nl = strchr(p, '\n');
      const int len = nl ? (int)(nl - p) : (int)strlen(p);
      char line[160];
      const int cut = len < (int)sizeof line - 1 ? len : (int)sizeof line - 1;
      memcpy(line, p, (size_t)cut);
      line[cut] = 0;
      vita2d_pvf_draw_text(font, 10, y, 0xFFFFFFFF, 1.0f, line);
      y += 18;
      if (!nl) break;
      p = nl + 1;
    }
    vita2d_end_drawing();
    vita2d_swap_buffers();
  }

  vita2d_free_pvf(font);
  vita2d_fini();
  sceKernelExitProcess(0);
  return 0;
}
