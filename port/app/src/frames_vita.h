// How well the console keeps up, screen by screen, for log.txt: what a frame took of the CPU and of the GPU, and how
// many came late. A line when a screen is left, and one every half a minute in it.
#ifndef OTPV_FRAMES_VITA_H
#define OTPV_FRAMES_VITA_H

// At the end of a frame, once it is handed over. `unseen`: the cover is shut in front of it.
void frames_done(int screen, int unseen, int update_us, int don_us, int render_us);

#endif  // OTPV_FRAMES_VITA_H
