// The looks that accounts chose for their Don on the site (DonDownloads.cs): what its answer says, and the last one of
// each account, kept in don-looks.json for when the site does not answer. Asking and downloading are online.cpp's.
#ifndef OTPV_DON_LOOKS_H
#define OTPV_DON_LOOKS_H

#include <functional>
#include <string>
#include <vector>

#include "don_outfit.h"
#include "json.h"

struct DonFile {
  std::string kind;
  int id = 0;
  const Json* json = nullptr;  // in the answer
};

// DonDownloads.LookFrom: colours that are not three "#RRGGBB" are the seat's.
DonLook don_look_from(const Json& look);
std::vector<DonFile> don_look_files(const Json& answer);
// What to wear by an answer whose files are here: `path_of` one of them, "" where it is not. False if one is not.
bool don_look_dress(const Json& answer, const std::function<std::string(const Json& file)>& path_of, DonDress* out);

// {account: the site's answer}. On any thread.
void don_looks_prepare(void);  // its lock (threads_vita.h)
bool don_looks_remember(const std::string& path, const std::string& account, const Json& answer);
Json don_looks_recall(const std::string& path, const std::string& account);  // NONE without one

#endif  // OTPV_DON_LOOKS_H
