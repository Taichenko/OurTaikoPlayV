// OpenSSL's locks without the system's. Its own are pthread_rwlock_t, and VitaSDK makes each of 7 semaphores. A
// certificate has a lock, its key two more, and cacert.pem 136 certificates: on the console OpenSSL soon said
// "malloc failure", which is also what it says when it gets no lock. Here a lock is two numbers, and who has to
// wait looks again after a sleep. (CMakeLists.txt: --wrap=CRYPTO_THREAD_*)
#include <stdatomic.h>
#include <stdlib.h>

#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#define nap(us) sceKernelDelayThread(us)
#else
#include <unistd.h>
#define nap(us) usleep(us)
#endif

#define LOOKS 100   // before the first sleep, a few microseconds: most are held for less
#define PATIENCE 8  // sleeps, 4 ms in all, for which a reader lets a waiting writer go first

typedef struct {
  atomic_int held;     // by so many readers, or -1 by a writer
  atomic_int writers;  // that wait
} Lock;

// Always a sleep, never a yield: the holder may have a lower priority and the same core.
static void wait_turn(int turn) {
  if (turn >= LOOKS) nap(50u << (turn - LOOKS < 4 ? turn - LOOKS : 4));
}

void* __wrap_CRYPTO_THREAD_lock_new(void) { return calloc(1, sizeof(Lock)); }

void __wrap_CRYPTO_THREAD_lock_free(void* lock) { free(lock); }

// Without a lock these say no, as OpenSSL's own do.
int __wrap_CRYPTO_THREAD_read_lock(void* lock) {
  Lock* l = (Lock*)lock;
  if (!l) return 0;
  for (int turn = 0;; turn += turn < LOOKS + PATIENCE) {
    // Not for ever: a thread that reads already may ask again, and the writer waits for that very thread.
    if (turn >= LOOKS + PATIENCE || !atomic_load_explicit(&l->writers, memory_order_relaxed)) {
      int held = atomic_load_explicit(&l->held, memory_order_relaxed);
      while (held >= 0)
        if (atomic_compare_exchange_weak_explicit(&l->held, &held, held + 1, memory_order_acquire, memory_order_relaxed)) return 1;
    }
    wait_turn(turn);
  }
}

int __wrap_CRYPTO_THREAD_write_lock(void* lock) {
  Lock* l = (Lock*)lock;
  if (!l) return 0;
  int none = 0;
  if (atomic_compare_exchange_strong_explicit(&l->held, &none, -1, memory_order_acquire, memory_order_relaxed)) return 1;
  atomic_fetch_add_explicit(&l->writers, 1, memory_order_relaxed);
  for (int turn = 0;; turn += turn < LOOKS + PATIENCE) {
    none = 0;
    if (!atomic_load_explicit(&l->held, memory_order_relaxed) &&
        atomic_compare_exchange_strong_explicit(&l->held, &none, -1, memory_order_acquire, memory_order_relaxed)) break;
    wait_turn(turn);
  }
  atomic_fetch_sub_explicit(&l->writers, 1, memory_order_relaxed);
  return 1;
}

int __wrap_CRYPTO_THREAD_unlock(void* lock) {
  Lock* l = (Lock*)lock;
  if (!l) return 0;
  // Nobody else changes it while a writer has it, and of readers each takes itself off.
  if (atomic_load_explicit(&l->held, memory_order_relaxed) < 0) atomic_store_explicit(&l->held, 0, memory_order_release);
  else atomic_fetch_sub_explicit(&l->held, 1, memory_order_release);
  return 1;
}
