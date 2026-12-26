// The Don's poses are foreseen: with a thread that makes no more than one a refresh, those of GOGO TIME's beginning and
// end are there when they are shown, at any tempo, and they are the frames that upstream's formula gives.
//   don_ahead_test <skin>
#include "../src/don3d.c"

#include <assert.h>

enum { ROOM = 160 };  // the console's
static struct { DonPose pose; int used; } g_have[ROOM];
static int g_haves;

static int have(const DonPose* pose, int now) {
  for (int i = 0; i < g_haves; ++i)
    if (same_pose(&g_have[i].pose, pose)) { g_have[i].used = now; return 1; }
  return 0;
}
static void keep(const DonPose* pose, int now) {
  int at = 0;
  if (g_haves < ROOM) at = g_haves++;
  else for (int i = 1; i < ROOM; ++i) if (g_have[i].used < g_have[at].used) at = i;
  g_have[at].pose = *pose;
  g_have[at].used = now;
}

// Chara3D.Update: a loop stands where the beat does (ms per frame = beats x beat / frames).
static int loop_frame(int anim, double beats, double beat) {
  const int frames = don3d_frames(anim);
  return (int)floor(fmod(beat, beats) / beats * frames + 1e-6) % frames;
}

// Forty beats with GOGO TIME from the 16th to the 32nd; returns how many refreshes had to make their own pose.
static int play(double bpm, double uneven_ms, int* in_gogo_start) {
  const double beat_ms = 60000.0 / bpm;
  int late = 0, start_frames = 0;
  g_haves = *in_gogo_start = 0;
  don3d_reset();
  srand(5);
  for (int i = 0; ; ++i) {
    const double now = i * 1000.0 / 60.0 + uneven_ms * (rand() % 201 - 100) / 100.0, beat = now / beat_ms;
    if (beat > 40) break;
    const double change = beat < 16 ? 16 : beat < 32 ? 32 : -1;
    don3d_expect_gogo(change < 0 ? -1 : (change - beat) * beat_ms);
    don3d_drive(1000 + now, bpm, beat, beat >= 16 && beat < 32, 0, 0, 0, 0, 0);
    const DonPose pose = pose_now();
    if (pose.anim == DON_ANIM_SABI_START) ++start_frames;
    // From a beat into it the loop goes by the chart's beat (its first frame is shown once as it takes over).
    if (beat > 17.5 && beat < 32) assert(pose.anim == DON_ANIM_SABI && abs(pose.frame - loop_frame(DON_ANIM_SABI, 8, beat)) <= 1);
    if (beat > 33 || (beat > 4 && beat < 16)) assert(pose.anim == DON_ANIM_NORMAL && abs(pose.frame - loop_frame(DON_ANIM_NORMAL, 4, beat)) <= 1);
    if (!have(&pose, i)) {
      keep(&pose, i);
      if (i > 60) {
        ++late;
        *in_gogo_start += beat >= 16 && beat < 18;
      }
    }
    DonPose next[POSES_WANTED];
    const int n = coming(next);
    for (int j = 0; j < n; ++j) {  // one a refresh: the first that is not there
      if (have(&next[j], i)) continue;
      keep(&next[j], i);
      break;
    }
  }
  assert(fabs(start_frames - beat_ms * 60 / 1000) <= 2);  // SabiStart lasts a beat
  return late;
}

static void nothing(int by, int place, const DonPose* pose) { (void)by; (void)place; (void)pose; }

// A costume with room for 34 poses, one of which takes the thread more than a refresh: no more than 36 a second are
// asked of it, at any tempo, and none again and again.
static void few(double bpm) {
  s_few = 1;
  don3d_reset();
  poses_start(34, nothing, 1);
  const int before = poses_made(1), own = poses_made(0);
  for (int i = 0; i < 1200; ++i) {
    const double now = i * 1000.0 / 60.0, beat = now * bpm / 60000.0;
    don3d_expect_gogo(beat < 16 ? (16 - beat) * 60000.0 / bpm : -1);
    don3d_drive(1000 + now, bpm, beat, beat >= 16, 0, 0, 0, 0, 0);
    const DonPose pose = pose_now();
    DonPose next[POSES_WANTED];
    const int n = coming(next);
    poses_frame();
    poses_ask(&pose, next, n);
    usleep(300);
  }
  const double made = (poses_made(1) - before) / 20.0;
  printf("BPM %3.0f with few places: %.1f poses a second\n", bpm, made);
  assert(made <= 36 && poses_made(0) == own);
  poses_stop();
  s_few = 0;
}

// Turned on in the settings: the pictures' thread reads its files, and it then moves as was asked meanwhile.
static void turned_on(const char* root) {
  don3d_set_root(root);
  don3d_place(225, 925, 1, DON_ANIM_SELECT_LOOP);
  int frames = 0;
  while (!don3d_ready() && ++frames < 20000) usleep(500);
  assert(don3d_ready() && don3d_anim() == DON_ANIM_SELECT_LOOP);
  don3d_shutdown();
  // left while they are read
  for (int i = 0; i < 6; ++i) {
    don3d_place(225, 925, 1, DON_ANIM_SELECT_LOOP);
    usleep((unsigned)i * 700);
    don3d_shutdown();
    assert(!g_loaded && !g_bin);
  }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  skin_set_root(argv[1]);
  turned_on(argv[1]);
  don3d_set_root(argv[1]);
  don3d_read();
  assert(don3d_ready());
  static const double BPMS[] = {80, 100, 128, 150, 175, 200, 240, 300};
  for (unsigned i = 0; i < sizeof BPMS / sizeof *BPMS; ++i) {
    int start, start_uneven;
    const int late = play(BPMS[i], 0, &start), uneven = play(BPMS[i], 0.3, &start_uneven);
    printf("BPM %3.0f: %d refreshes made their own pose, %d of them as GOGO TIME began; %d and %d with a clock 0.3 ms uneven\n",
           BPMS[i], late, start, uneven, start_uneven);
    assert(start == 0 && late <= 1);
  }
  for (unsigned i = 0; i < sizeof BPMS / sizeof *BPMS; ++i) few(BPMS[i]);
  pictures_stop();
  return 0;
}
