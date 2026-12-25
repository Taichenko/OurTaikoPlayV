// Which of the console's three cores for games does what, and what goes first where they meet (a lower number
// does; the main thread is born at 160). The game and its GPU work have one to themselves: nothing a helper
// does may take a frame's time, and nothing at all may be in the sound's way.
#ifndef OTPV_THREADS_VITA_H
#define OTPV_THREADS_VITA_H

#ifdef __vita__
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>

#define CORE_GAME SCE_KERNEL_CPU_MASK_USER_0
#define CORE_SOUND SCE_KERNEL_CPU_MASK_USER_1
#define CORE_HELPERS (SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2)

// A pthread_cond_t is for one waiting thread alone: where three waited for the same one, 2 or 3 of 100 broadcasts woke
// nobody who had to (measured in Vita3K, with VitaSDK's pthreads); with one waiting none was lost.

#define PRIORITY_SOUND 64       // mixes and hands out what is heard
#define PRIORITY_MUSIC 80       // decodes ahead of it
#define PRIORITY_TOUCH 96       // looks at the touch panel, for a moment every few ms
#define PRIORITY_DON 161        // its next poses: some ms of work a frame, until it is well ahead
#define PRIORITY_PICTURES 162   // a screen waits for them
#define PRIORITY_GLYPHS 164
#define PRIORITY_COVERS 175     // songs' covers and what is not waited for
#define PRIORITY_IDLE 190

static inline void thread_be(int priority, int cores) {
  const SceUID self = sceKernelGetThreadId();
  sceKernelChangeThreadPriority(self, priority);
  sceKernelChangeThreadCpuAffinityMask(self, cores);
}
#else
#define thread_be(priority, cores) ((void)0)
#endif

#endif  // OTPV_THREADS_VITA_H
