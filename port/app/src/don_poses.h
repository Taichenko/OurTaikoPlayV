// The 3D Don's poses, made ahead of when they are shown: making one is the most that a frame asks of the CPU, and
// its motions come round again. A second thread makes those that come next, and what was made is kept.
#ifndef OTPV_DON_POSES_H
#define OTPV_DON_POSES_H

typedef struct {
  int anim, frame, face, tint;
  float scale, turn;
} DonPose;

#define POSES_MOST 256
#define POSES_WANTED 72
// The GPU is this many frames behind at most: so long a pose stays what it is after it was shown.
#define POSES_KEEP 5

void poses_prepare(void);  // its locks; before the network starts (threads_vita.h)
// Room for `n` poses. `make` makes one in a place, by == 1 on the second thread, which there is if `ahead`.
void poses_start(int n, void (*make)(int by, int place, const DonPose* pose), int ahead);
void poses_stop(void);
void poses_frame(void);  // once a frame
// Where the pose is, for this frame; made here if nobody has. With `can_wait`, -1 while it is not there: it would
// hold up the frame. `next` are those that come after it, the first first.
int poses_get(const DonPose* pose, const DonPose* next, int nexts, int can_wait);
int poses_made(int by);  // so far

#endif  // OTPV_DON_POSES_H
