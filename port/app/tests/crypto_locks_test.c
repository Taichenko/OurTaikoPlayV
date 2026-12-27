// OpenSSL's locks: a writer is alone, readers are not, one who reads may ask again while a writer waits, writers
// get their turn among readers who never stop, and waiting takes no processor time.
#include <assert.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "../src/crypto_locks.c"

#define read_lock __wrap_CRYPTO_THREAD_read_lock
#define write_lock __wrap_CRYPTO_THREAD_write_lock
#define unlock __wrap_CRYPTO_THREAD_unlock

enum { THREADS = 12, ROUNDS = 20000, WRITES = 200 };

static void* g_lock;
static long g_a, g_b;  // plain, so that ThreadSanitizer sees a lock that does not order them
static atomic_int g_in, g_stop;

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void* write_once(void* unused) {
  assert(write_lock(g_lock));
  ++g_a, ++g_b;
  atomic_store(&g_in, 1);
  assert(unlock(g_lock));
  return unused;
}

static void* read_once(void* unused) {
  assert(read_lock(g_lock));
  assert(g_a == g_b);
  atomic_store(&g_in, 1);
  assert(unlock(g_lock));
  return unused;
}

static void* hammer(void* seed) {
  uint32_t r = (uint32_t)(uintptr_t)seed;
  long wrote = 0;
  for (int i = 0; i < ROUNDS; ++i) {
    r = r * 1664525u + 1013904223u;
    const uint32_t dice = r >> 24;
    if (dice < 64) {
      assert(write_lock(g_lock));
      const long a = ++g_a;
      if (dice < 2) usleep(20);
      assert(g_b == a - 1);
      g_b = a;
      ++wrote;
    } else {
      assert(read_lock(g_lock));
      const long a = g_a;
      if (dice < 66) usleep(20);
      if (dice < 96) {
        assert(read_lock(g_lock));
        assert(g_a == a);
        assert(unlock(g_lock));
      }
      assert(g_a == a && g_b == a);
    }
    assert(unlock(g_lock));
  }
  return (void*)(intptr_t)wrote;
}

static void* read_on(void* unused) {
  while (!atomic_load(&g_stop)) {
    assert(read_lock(g_lock));
    assert(g_a == g_b);
    usleep(100);  // with so many of them somebody always has it
    assert(unlock(g_lock));
  }
  return unused;
}

int main(void) {
  alarm(100);  // a deadlock ends the test
  pthread_t t[THREADS];
  __wrap_CRYPTO_THREAD_lock_free(NULL);
  g_lock = __wrap_CRYPTO_THREAD_lock_new();
  assert(g_lock);

  // A writer waits for a reader, who asks again meanwhile and is let in.
  assert(read_lock(g_lock));
  pthread_create(&t[0], NULL, write_once, NULL);
  while (!atomic_load(&((Lock*)g_lock)->writers)) usleep(100);
  const double asked = now();
  assert(read_lock(g_lock));
  const double again = now() - asked;
  assert(unlock(g_lock));
  usleep(20000);
  assert(!atomic_load(&g_in));
  assert(unlock(g_lock));
  pthread_join(t[0], NULL);
  assert(g_a == 1 && g_b == 1);

  // Nobody gets past a writer, and those who wait sleep.
  atomic_store(&g_in, 0);
  assert(write_lock(g_lock));
  for (int i = 0; i < THREADS; ++i) pthread_create(&t[i], NULL, i & 1 ? read_once : write_once, NULL);
  usleep(50000);
  const clock_t worked = clock();
  usleep(500000);
  const double busy = (double)(clock() - worked) / CLOCKS_PER_SEC;
  assert(!atomic_load(&g_in));
  assert(unlock(g_lock));
  for (int i = 0; i < THREADS; ++i) pthread_join(t[i], NULL);
  assert(g_a == 1 + THREADS / 2 && busy < 0.25);  // of the 6 s that 12 would spin away

  long wrote = g_a;
  for (int i = 0; i < THREADS; ++i) pthread_create(&t[i], NULL, hammer, (void*)(uintptr_t)(i + 1));
  for (int i = 0; i < THREADS; ++i) {
    void* n;
    pthread_join(t[i], &n);
    wrote += (long)(intptr_t)n;
  }
  assert(g_a == wrote && g_b == wrote);

  double longest = 0;
  for (int i = 0; i < THREADS; ++i) pthread_create(&t[i], NULL, read_on, NULL);
  usleep(20000);
  for (int i = 0; i < WRITES; ++i) {
    const double from = now();
    write_once(NULL);
    if (now() - from > longest) longest = now() - from;
  }
  atomic_store(&g_stop, 1);
  for (int i = 0; i < THREADS; ++i) pthread_join(t[i], NULL);
  assert(longest < 2);

  const Lock* l = (Lock*)g_lock;
  assert(!atomic_load(&l->held) && !atomic_load(&l->writers));
  __wrap_CRYPTO_THREAD_lock_free(g_lock);
  printf("crypto_locks: OK (%ld writes; asked again in %.1f ms, 12 waiting took %.0f ms of 500, a writer waited %.1f ms at most)\n",
         wrote, again * 1e3, busy * 1e3, longest * 1e3);
  return 0;
}
