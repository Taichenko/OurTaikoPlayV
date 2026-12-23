// OurTaikoPlay → PS Vita: platform bring-up / timing harness.
//
// This is step M0–M2 of docs/PSVITA_FEASIBILITY.md:
//   1. prove VitaSDK + vita2d give a 960x544 60 Hz surface,
//   2. prove the *audio* sample counter is a usable song clock (the only clock a rhythm game
//      may judge against),
//   3. measure real input→audio-clock latency with sceCtrlPeek at a fast poll rate,
//   4. parse a TJA file from ux0:data/ourtaiko/ with the portable core and list its courses.
//
// Run it on hardware, then trust the numbers it prints more than anything in the design doc.

#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/touch.h>
#include <vita2d.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "tja.hpp"

// ---------------------------------------------------------------- audio clock
// sceAudioOutOutput blocks until the previous buffer is consumed, so N successful outputs
// == N * SAMPLES_PER_BUF samples have been handed to the hardware. That count *is* the clock.
namespace {

constexpr int SAMPLE_RATE = 48000;
constexpr int SAMPLES_PER_BUF = 512;  // ~10.7 ms per buffer: 2 buffers ≈ 21 ms latency
constexpr int CHANNELS = 2;

struct AudioClock {
  int port = -1;
  int16_t buf[SAMPLES_PER_BUF * CHANNELS];
  std::uint64_t samples_out = 0;

  bool open() {
    port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, SAMPLES_PER_BUF, SAMPLE_RATE,
                               SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) return false;
    std::memset(buf, 0, sizeof buf);
    for (int i = 0; i < 3; ++i) {  // pre-fill the ring so the clock starts immediately
      if (sceAudioOutOutput(port, buf) < 0) return false;
      samples_out += SAMPLES_PER_BUF;
    }
    return true;
  }

  // Push one silent buffer and advance the clock. Call once per frame (60 Hz → 800 samples
  // per frame at 48 kHz, so one 512-sample buffer per frame would starve; push two).
  void pump(int buffers = 2) {
    for (int i = 0; i < buffers; ++i) {
      if (sceAudioOutOutput(port, buf) < 0) return;
      samples_out += SAMPLES_PER_BUF;
    }
  }

  // Song time in milliseconds. Everything that judges notes reads THIS, never a wall clock.
  double ms() const { return (double)samples_out * 1000.0 / (double)SAMPLE_RATE; }

  void close() {
    if (port >= 0) sceAudioOutReleasePort(port);
    port = -1;
  }
};

// ---------------------------------------------------------------- input

struct InputStats {
  std::uint32_t last_buttons = 0;
  int presses = 0;
  // press offset against the audio clock at the most recent edge, in ms
  std::vector<double> deltas;
};

// ---------------------------------------------------------------- TJA from ux0
std::string read_ux0(const char* path) {
  std::string out;
  SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
  if (fd < 0) return out;
  char buf[4096];
  int n;
  while ((n = sceIoRead(fd, buf, sizeof buf)) > 0) out.append(buf, (std::size_t)n);
  sceIoClose(fd);
  return out;
}

void draw_log(vita2d_pvf* font, int* y, const char* fmt, ...) {
  char line[256];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  vita2d_pvf_draw_text(font, 12, *y, 0xFFFFFFFF, 1.0f, line);
  *y += 20;
}

}  // namespace

int main() {
  scePowerSetArmClockFrequency(444);
  scePowerSetBusClockFrequency(222);
  scePowerSetGpuClockFrequency(222);
  scePowerSetGpuXbarClockFrequency(166);

  vita2d_init();
  vita2d_set_clear_color(0xFF101018);
  vita2d_pvf* font = vita2d_load_default_pvf();

  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);

  AudioClock audio;
  const bool audio_ok = audio.open();

  // Song clock origin: aligned with the first pumped buffer.
  const double origin = audio.ms();

  // Load a chart if the user dropped one on the memory card.
  std::vector<std::string> course_lines;
  {
    const std::string text = read_ux0("ux0:data/ourtaiko/chart.tja");
    if (!text.empty()) {
      ot::tja::ParseResult r = ot::tja::parse(text);
      char b[160];
      std::snprintf(b, sizeof b, "tja: %s (%zu courses)", r.ok ? r.song.title.c_str() : "FAILED",
                    r.song.courses.size());
      course_lines.push_back(b);
      for (const auto& c : r.song.courses) {
        std::snprintf(b, sizeof b, "  %-6s Lv%-5g notes=%d dur=%.0fms", ot::tja::course_name(c.course),
                      c.level, (int)c.notes.size(), c.duration_ms);
        course_lines.push_back(b);
      }
    } else {
      course_lines.push_back("tja: put a chart at ux0:data/ourtaiko/chart.tja");
    }
  }

  InputStats in;
  std::uint64_t frame = 0;
  double fps = 0.0;
  std::uint64_t fps_t0 = sceKernelGetProcessTimeWide();
  int fps_frames = 0;

  for (;;) {
    SceCtrlData pad;
    if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0) {
      const std::uint32_t pressed = pad.buttons & ~in.last_buttons;
      if (pressed) {
        ++in.presses;
        if (in.deltas.size() < 4096) in.deltas.push_back(audio.ms() - origin);
      }
      in.last_buttons = pad.buttons;
      if (pad.buttons & SCE_CTRL_START) break;  // start exits the harness
    }

    if (audio_ok) audio.pump(2);

    vita2d_start_drawing();
    vita2d_clear_screen();

    int y = 30;
    draw_log(font, &y, "OurTaikoPlay / Vita timing harness  build %s %s", __DATE__, __TIME__);
    draw_log(font, &y, "audio: %s  port=%d  %d Hz  buf=%d  clock=%.2f ms", audio_ok ? "ok" : "FAILED",
             audio.port, SAMPLE_RATE, SAMPLES_PER_BUF, audio.ms() - origin);
    draw_log(font, &y, "frame=%llu  fps=%.1f  presses=%d", (unsigned long long)frame, fps, in.presses);

    // Input edge vs audio clock: the distribution is the real latency budget answer.
    if (!in.deltas.empty()) {
      const double last = in.deltas.back();
      double mind = 1e9, maxd = -1e9, sum = 0;
      for (double d : in.deltas) {
        if (d < mind) mind = d;
        if (d > maxd) maxd = d;
        sum += d;
      }
      draw_log(font, &y, "press edge: last=%.2f ms  min=%.2f  max=%.2f  avg=%.2f", last, mind, maxd,
               sum / (double)in.deltas.size());
    } else {
      draw_log(font, &y, "press edge: press a button to measure (START exits)");
    }

    y += 10;
    for (const std::string& l : course_lines) draw_log(font, &y, "%s", l.c_str());

    // Scroll test: 60 bars, so a slow frame is visible as a jump.
    for (int i = 0; i < 60; ++i) {
      const float x = (float)((frame * 3 + i * 16) % (960 + 120)) - 120.0f;
      vita2d_draw_rectangle(x, 420.0f + (float)(i % 3) * 30.0f, 14.0f, 14.0f,
                            i % 2 ? 0xFFFF5050 : 0xFF50C0FF);
    }

    vita2d_end_drawing();
    vita2d_swap_buffers();

    ++frame;
    ++fps_frames;
    const std::uint64_t now = sceKernelGetProcessTimeWide();
    if (now - fps_t0 >= 1000000ull) {
      fps = (double)fps_frames * 1000000.0 / (double)(now - fps_t0);
      fps_t0 = now;
      fps_frames = 0;
    }
  }

  audio.close();
  vita2d_free_pvf(font);
  vita2d_fini();
  sceKernelExitProcess(0);
  return 0;
}
