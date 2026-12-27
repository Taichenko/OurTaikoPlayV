// The nameplate set as the site gives it, and what of it a player's plate is made of
// (NameplateDownloads.Read, PlateComposition.Catalog, StateFor, Worn, RankAsset, ProfileNameplate).
#ifndef OTPV_PLATE_SET_H
#define OTPV_PLATE_SET_H

#include <map>
#include <string>

#include "json.h"
#include "online.h"

struct PlateSet {
  struct Title {
    std::string band, effect, icon;  // ids, "" for none
    bool over = false;
  };
  Json states;
  std::map<std::string, std::string> files;  // an item's hash by its id
  std::map<std::string, Title> titles;

  // `set` is the answer of /api/v2/nameplate/set, `items` that of /api/v2/title/items. False, and nothing
  // changed, when they are not what this game reads.
  bool read(const Json& set, const Json& items);
};

// `profile` is the site's answer about the player's nameplate, NONE for a guest or while there is none. The
// title is in the interface's language where the site has it.
// `side`: 0 for 1P's, 1 for 2P's.
// Files are given by their hashes; "" where the plate wears nothing.
void plate_compose(const PlateSet& set, const Json& profile, int side, OnlinePlate* out);

#endif  // OTPV_PLATE_SET_H
