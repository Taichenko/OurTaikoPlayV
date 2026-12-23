// A song file's text as UTF-8 (LocalSongScanner.ReadText): by its byte order mark, else UTF-8 where it is
// that, else code page 932.
#ifndef OTPV_CHARSET_H
#define OTPV_CHARSET_H

#include <string>

std::string text_as_utf8(const std::string& bytes);

#endif  // OTPV_CHARSET_H
