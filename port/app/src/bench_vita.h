// Runs nobody plays, for an emulator: a script presses the buttons, touches the panel and keeps the
// frames, and the speed of the CPU it runs on is measured against the console's. Only in builds with
// -DOTPV_BENCH=ON; otherwise nothing of it is there.
//
// Each line of bench.txt is a wait and an act:
//   <frames> press <button>...      left right up down circle cross square triangle l r start select,
//                                   ls-left ls-right ls-up ls-down, rs-... for the sticks
//   <frames> touch <x> <y> [<x2> <y2> <frames>]   a tap, or a drag, in design px
//   <frames> shot <name>            writes bench/<name>.bmp
//   <frames> still <n>              the game's time stands still for n frames
//   <frames> until <screen> <max>   waits on for OtpvScreen number <screen>
//   <frames> note <words>           to the log
//   <frames> quit
#ifndef OTPV_BENCH_VITA_H
#define OTPV_BENCH_VITA_H

#include <stdint.h>

#include "game.h"

#ifdef OTPV_BENCH
void bench_start(const char* data_dir);
uint32_t bench_input(OtpvGame* g, uint32_t* held);  // the OTPV_BTN_* that go down in this frame
int bench_still(void);  // whether this frame takes no time
void bench_frame_done(void);
// What a slow frame's time went to: from bench_us() to now was spent on one more of `what`.
enum { BENCH_GLYPH, BENCH_PICTURE, BENCH_TEXTURE, BENCH_KINDS };
uint64_t bench_us(void);
void bench_spent(int what, uint64_t since);
int bench_count(int what);  // this frame
void bench_slow(int screen, int phase, int update_us, int don_us, int render_us);
#else
static inline void bench_start(const char* data_dir) { (void)data_dir; }
static inline uint32_t bench_input(OtpvGame* g, uint32_t* held) { (void)g; (void)held; return 0; }
static inline int bench_still(void) { return 0; }
static inline void bench_frame_done(void) {}
#endif

#endif  // OTPV_BENCH_VITA_H
