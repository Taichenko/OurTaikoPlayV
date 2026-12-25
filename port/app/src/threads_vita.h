// Which of the console's three cores for games does what, and what goes first where they meet (a lower number
// does; the main thread is born at 160). The game and its GPU work have one to themselves: nothing a helper
// does may take a frame's time, and nothing at all may be in the sound's way.
#ifndef OTPV_THREADS_VITA_H
#define OTPV_THREADS_VITA_H

#include <pthread.h>
#include <unistd.h>

#ifdef __vita__
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>

#include "locks_vita.h"

#define CORE_GAME SCE_KERNEL_CPU_MASK_USER_0
#define CORE_SOUND SCE_KERNEL_CPU_MASK_USER_1
#define CORE_HELPERS (SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2)

// A pthread_cond_t is for one waiting thread alone: where three waited for the same one, 2 or 3 of 100 broadcasts woke
// nobody who had to (measured in Vita3K, with VitaSDK's pthreads); with one waiting none was lost.

#define PRIORITY_SOUND 64       // mixes and hands out what is heard
#define PRIORITY_MUSIC 80       // decodes ahead of it
#define PRIORITY_TOUCH 96       // looks at the touch panel, for a moment every few ms
#define PRIORITY_LINE 100       // a live connection (grpc_line.c): two clocks are compared by when it looks
#define PRIORITY_ROOM 110       // what a live connection brought, put in order for the game: little work, and rarely
#define PRIORITY_DON 161        // its next poses: some ms of work a frame, until it is well ahead
#define PRIORITY_PICTURES 162   // a screen waits for them
#define PRIORITY_GLYPHS 164
#define PRIORITY_COVERS 175     // songs' covers and what is not waited for
#define PRIORITY_MEASURE 185    // a song's loudness: seconds of work, for when nothing else has any
#define PRIORITY_IDLE 190

static inline void thread_be(int priority, int cores) {
  const SceUID self = sceKernelGetThreadId();
  sceKernelChangeThreadPriority(self, priority);
  sceKernelChangeThreadCpuAffinityMask(self, cores);
}
#else
#define thread_be(priority, cores) ((void)0)
#define locks_name(lock, name) ((void)(name))
#endif

// VitaSDK makes a lock or a condition out of the kernel's semaphores (1 and 5 of them) when it is first used, and by
// then OpenSSL may have taken all there are. What the game and its threads share is therefore made before the network
// starts (sync_make). A wait on a condition that could not be made comes back at once and keeps the lock: in a loop it
// holds a core and that lock for ever, and the game with it. sync_wait lets go of the lock and looks again a little later.
static inline int sync_make_at(pthread_mutex_t* lock, pthread_cond_t* condition, const char* where) {
  if (lock) {
    locks_name(lock, where);
    if (pthread_mutex_lock(lock)) return 0;
    pthread_mutex_unlock(lock);
  }
  return !condition || !pthread_cond_init(condition, NULL);
}

#define SYNC_TEXT(x) #x
#define SYNC_LINE(x) SYNC_TEXT(x)
#ifdef __FILE_NAME__
#define sync_make(lock, condition) sync_make_at(lock, condition, __FILE_NAME__ ":" SYNC_LINE(__LINE__))
#else
#define sync_make(lock, condition) sync_make_at(lock, condition, "")
#endif

#define SYNC_LOOK_US 4000
static inline void sync_wait(pthread_cond_t* condition, pthread_mutex_t* lock) {
  if (!pthread_cond_wait(condition, lock)) return;
  pthread_mutex_unlock(lock);
  usleep(SYNC_LOOK_US);
  pthread_mutex_lock(lock);
}

#endif  // OTPV_THREADS_VITA_H
