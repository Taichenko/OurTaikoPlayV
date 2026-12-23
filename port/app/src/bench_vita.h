// Runs nobody plays, for an emulator: a script presses the buttons, touches the panel and keeps the
// frames, and the speed of the CPU it runs on is measured against the console's. Only in builds with
// -DOTPV_BENCH=ON; otherwise nothing of it is there.
//
// Each line of bench.txt is a wait and an act:
//   <frames> press <button>...      left right up down circle cross square triangle l r start select
//   <frames> touch <x> <y> [<x2> <y2> <frames>]   a tap, or a drag, in design px
//   <frames> shot <name>            writes bench/<name>.bmp
//   <frames> still <n>              the game's time stands still for n frames
//   <frames> until <screen> <max>   waits on for OtpvScreen number <screen>
//   <frames> note <words>           to the log
//   <frames> quit
#ifndef OTPV_BENCH_VITA_H
#define OTPV_BENCH_VITA_H

#include "game.h"

#ifdef OTPV_BENCH
void bench_start(const char* data_dir);
uint32_t bench_input(OtpvGame* g, uint32_t* held);  // the buttons that go down in this frame
int bench_still(void);  // whether this frame takes no time
void bench_frame_done(void);
#else
static inline void bench_start(const char* data_dir) { (void)data_dir; }
static inline uint32_t bench_input(OtpvGame* g, uint32_t* held) { (void)g; (void)held; return 0; }
static inline int bench_still(void) { return 0; }
static inline void bench_frame_done(void) {}
#endif

#endif  // OTPV_BENCH_VITA_H
