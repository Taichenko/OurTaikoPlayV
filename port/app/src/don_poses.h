// The 3D Don's poses, made ahead of when they are shown: making one is the most that a frame asks of the CPU, and
// its motions come round again. A second thread makes those that come next, and what was made is kept.
#ifndef OTPV_DON_POSES_H
#define OTPV_DON_POSES_H

typedef struct {
  int anim, frame, face, tint;
  float scale, turn;
  int who;  // which Don's
  int mirror;  // the motion the other way round: don3d_mirror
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
// Where the pose is, for this frame; made here if nobody has, some 4 ms of the console's (-1: no place is free). `next`
// are those that come after it, the first first.
int poses_get(const DonPose* pose, const DonPose* next, int nexts);
int poses_made(int by);  // so far
// The same, but the second thread makes it, if there is one: -1 until then. `next` as above.
int poses_ask(const DonPose* pose, const DonPose* next, int nexts);
// Another model: the thread is to stop, which it does after the pose it is at. 1 when it has.
int poses_quiet(void);
// And then: none of what was made is right any more, and there is room for `n`.
void poses_again(int n);

#endif  // OTPV_DON_POSES_H
