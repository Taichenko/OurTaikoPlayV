// What the game's own thread spends a frame on, in a few coarse kinds, so that the log can say where a long one
// went. Any thread may call this, for the same code runs on several: only the game's is counted.
#ifndef OTPV_WORK_H
#define OTPV_WORK_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { WORK_ELSE, WORK_FILES, WORK_DECODE, WORK_TEXTURES, WORK_GLYPHS, WORK_CHART, WORK_MODEL, WORK_FREE, WORK_WAIT, WORK_LISTS, WORK_LOCKS, WORK_KINDS };

uint64_t work_clock(void);  // microseconds
void work_frame(void);  // a frame begins, on the thread that is to be counted
// The time from now on is this kind's, until it is told another. Returns the kind until now, to go back to.
int work_on(int kind);
int work_counted(void);  // whether this thread is the one
// From here on the frame is at this part of it. The one it was at for longest is told of too, so that a time none of the
// kinds has can be placed. Returns the part until now.
const char* work_at(const char* part);
void work_did(int kind, size_t bytes);  // one more of them
int work_count(int kind);               // in this frame
size_t work_bytes(int kind);
// "files 12 ms in 3 (200 KB), ..., longest in the cover 20 ms": the kinds that took a millisecond or more, and the
// part if it took ten; "" without any.
const char* work_told(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_WORK_H
