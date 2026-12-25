#include "log_vita.h"

#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "threads_vita.h"

#define ROOM 16384
#define MOST (512 * 1024)  // of one run
static char g_texts[2][ROOM], *g_text = g_texts[0];
static int g_len, g_open, g_written;
static char g_path[160];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

void log_line(const char* format, ...) {
  char line[512];
  const uint64_t ms = sceKernelGetProcessTimeWide() / 1000;
  int n = snprintf(line, sizeof line, "%5u.%03u ", (unsigned)(ms / 1000), (unsigned)(ms % 1000));
  va_list args;
  va_start(args, format);
  const int k = vsnprintf(line + n, sizeof line - (size_t)n - 1, format, args);
  va_end(args);
  n += k < 0 ? 0 : k > (int)sizeof line - n - 2 ? (int)sizeof line - n - 2 : k;
  line[n] = 0;
  sceClibPrintf("OTPV_LOG %s\n", line);
  line[n++] = '\n';
  pthread_mutex_lock(&g_lock);
  if (g_len + n <= ROOM) {  // without room it is lost
    memcpy(g_text + g_len, line, (size_t)n);
    g_len += n;
  }
  pthread_mutex_unlock(&g_lock);
}

static int log_thread(SceSize size, void* arg) {
  (void)size; (void)arg;
  while (g_open && g_written < MOST) {
    sceKernelDelayThread(500 * 1000);
    pthread_mutex_lock(&g_lock);
    // Only taken here, and not copied: this thread comes last, and the game's would wait for the lock with it.
    const char* const copy = g_text;
    const int n = g_len;
    g_text = g_texts[copy == g_texts[0]];
    g_len = 0;
    pthread_mutex_unlock(&g_lock);
    if (!n) continue;
    // Opened anew each time, so that a run that ends in a crash leaves its lines.
    const SceUID f = sceIoOpen(g_path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (f < 0) continue;
    sceIoWrite(f, copy, (SceSize)n);
    sceIoClose(f);
    g_written += n;
  }
  return 0;
}

void log_open(const char* dir) {
  char old[160];
  snprintf(g_path, sizeof g_path, "%s/log.txt", dir);
  snprintf(old, sizeof old, "%s/log_old.txt", dir);
  sceIoRemove(old);
  sceIoRename(g_path, old);
  g_open = 1;
  const SceUID thread = sceKernelCreateThread("otpv_log", log_thread, PRIORITY_IDLE, 0x4000, 0, CORE_HELPERS, NULL);
  if (thread >= 0) sceKernelStartThread(thread, 0, NULL);
}
