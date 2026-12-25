// Where no condition can be made (threads_vita.h): VitaSDK's wait then comes back at once and keeps the lock. The game
// must still get at the lock, and the threads must still do what they are asked for and end.
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

static int g_failed;
static int no_init(pthread_cond_t* c, const pthread_condattr_t* a) { (void)c; (void)a; return 28; }
static int no_wait(pthread_cond_t* c, pthread_mutex_t* m) {
  (void)c; (void)m;
  __atomic_add_fetch(&g_failed, 1, __ATOMIC_RELAXED);
  return 22;
}
static int no_signal(pthread_cond_t* c) { (void)c; return 22; }
#define pthread_cond_init no_init
#define pthread_cond_wait no_wait
#define pthread_cond_signal no_signal
#include "../src/don_poses.c"

static void make_slowly(int by, int place, const DonPose* pose) {
  (void)by; (void)place; (void)pose;
  usleep(3000);
}

int main(void) {
  alarm(20);  // it hangs otherwise
  poses_prepare();
  poses_start(32, make_slowly, 1);
  int here = 0;
  for (int i = 0; i < 200; ++i) {
    const DonPose pose = {1, i % 20, 0, 0, 1.0f, 0.0f}, next = {1, (i + 1) % 20, 0, 0, 1.0f, 0.0f};
    poses_frame();
    here += poses_get(&pose, &next, 1, i % 2) >= 0;
    usleep(1000);
  }
  poses_stop();
  printf("%d of 200 there, %d made ahead, %d waits failed\n", here, poses_made(1), g_failed);
  assert(here >= 150 && poses_made(1) > 0 && g_failed > 0);
  return 0;
}
