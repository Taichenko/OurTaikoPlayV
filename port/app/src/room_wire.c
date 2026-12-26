#include "room_wire.h"

#include "songlib.h"

static const char* const COURSES[OTPV_MAX_COURSES] = {"Easy", "Normal", "Hard", "Oni", "Edit"};

int room_course(const char* name, size_t size) {
  for (int i = 0; i < OTPV_MAX_COURSES; ++i)
    if (strlen(COURSES[i]) == size && !memcmp(COURSES[i], name, size)) return i;
  return -1;
}
const char* room_course_name(int course) { return course >= 0 && course < OTPV_MAX_COURSES ? COURSES[course] : ""; }

// How long the character is that begins here, 0 where there is none.
static size_t character(const uint8_t* s, size_t left) {
  static const uint32_t LEAST[5] = {0, 0, 0x80, 0x800, 0x10000};
  const size_t size = s[0] < 0x80 ? 1 : s[0] < 0xC2 ? 0 : s[0] < 0xE0 ? 2 : s[0] < 0xF0 ? 3 : s[0] < 0xF5 ? 4 : 0;
  if (!size || size > left) return 0;
  uint32_t code = size == 1 ? s[0] : s[0] & (0x7Fu >> size);
  for (size_t i = 1; i < size; ++i) {
    if ((s[i] & 0xC0) != 0x80) return 0;
    code = code << 6 | (s[i] & 0x3F);
  }
  return code < LEAST[size] || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000) ? 0 : size;
}

void room_get_text(const PbField* f, char* out, size_t room) {
  if (f->wire != 2) return;
  size_t n = 0;
  for (const uint8_t* s = f->bytes.at; s < f->bytes.end;) {
    const size_t size = character(s, (size_t)(f->bytes.end - s));
    const void* from = size ? (const void*)s : "\xEF\xBF\xBD";
    const size_t takes = size ? size : 3;
    if (*s >= ' ' && *s != 0x7F) {
      if (n + takes >= room) break;
      memcpy(out + n, from, takes);
      n += takes;
    }
    s += size ? size : 1;
  }
  out[n] = 0;
}
