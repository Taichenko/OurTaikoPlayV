// What the game's own thread waits for when another one has the lock it needs. Neither pthread's locks nor the C
// library's over malloc lend the thread that has one the priority of the thread that waits for it: a helper that is
// interrupted with such a lock by two others that decode for a tenth of a second keeps the game waiting as long. So
// whoever is waited for by the game's thread goes before all helpers until it lets go, and the log says what it was.
// The linker puts these in the place of the library's (--wrap in CMakeLists.txt).
#ifndef OTPV_LOCKS_VITA_H
#define OTPV_LOCKS_VITA_H

#ifdef __cplusplus
extern "C" {
#endif

void locks_name(const void* lock, const char* name);  // for the log; `name` stays
void locks_frame(void);                                // a frame begins, with work_frame
// "the longest for text.c:278, pthread0003 at 164 had it": the longest wait of a millisecond or more in this frame, or "".
const char* locks_told(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_LOCKS_VITA_H
