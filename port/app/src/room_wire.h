// What the messages of the room servers have in common (multi_wire.c, remote_wire.c). A field of another type than it
// should have is passed over, as one that is not known.
#ifndef OTPV_ROOM_WIRE_H
#define OTPV_ROOM_WIRE_H

#include "pb.h"

#ifdef __cplusplus
extern "C" {
#endif

int room_course(const char* name, size_t size);  // MultiDirector.DifficultyOf: OtpvCourseInfo.course_id, -1 for none
const char* room_course_name(int course);        // "" for -1

// One line of whole characters, as much as there is room for; what is none is U+FFFD, as .NET reads it.
void room_get_text(const PbField* f, char* out, size_t room);

static inline void get_int(const PbField* f, int* out) { if (f->wire == 0) *out = (int32_t)(uint32_t)f->number; }
static inline void get_long(const PbField* f, int64_t* out) { if (f->wire == 0) *out = (int64_t)f->number; }
static inline void get_bool(const PbField* f, int* out) { if (f->wire == 0) *out = f->number != 0; }
static inline void get_course(const PbField* f, int* out) {
  if (f->wire == 2) *out = room_course((const char*)f->bytes.at, (size_t)(f->bytes.end - f->bytes.at));
}
#define TEXT(f, out) room_get_text(f, out, sizeof out)
// One that is of no use cut short.
#define ADDRESS(f, out) ((f)->bytes.end - (f)->bytes.at < (ptrdiff_t)sizeof out ? TEXT(f, out) : (void)((out)[0] = 0))
#define WITHIN(f, read) if ((f).wire == 2 && !(read)) return 0

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOM_WIRE_H
