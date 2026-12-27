// StageLibrary.cs: the backdrops' files and their catalog are in three places laid out the same way (catalog.json and
// <part>/<name>.otanim), and the first that has a file is the one drawn: the player's own, those stage_downloads.h
// fetched (packed: stage_pack.h), and the few the game carries. Everything here reads the card; from any thread.
#ifndef OTPV_STAGE_LIBRARY_H
#define OTPV_STAGE_LIBRARY_H

#include <memory>
#include <string>
#include <vector>

#include "stage_catalog.h"
#include "stage_plan.h"

namespace stage {

void make_locks();  // stage_downloads.cpp's
void use_folders(const std::string& player, const std::string& fetched);
std::string fetched_folder();
std::string player_file(Part part, const std::string& name);  // "" for a name that would leave the folder
std::string fetched_file(Part part, const std::string& name);

// The one that was fetched, which has the game's sets too, else the game's, and the player's added to it. Read again
// when one of them has changed.
std::shared_ptr<const Catalog> catalog();
bool carries(Part part, const std::string& set);
bool has_outside(Part part, const std::string& name);
bool has(Part part, const std::string& set);

unsigned random_below(unsigned n);
// StageDraw: what a play's backdrop is drawn with. A room's seed has everybody in it draw the same, each time from the
// draw's beginning; so it is out of the sets everybody has. 0: the game's own choice.
Catalog::Random draw_of(uint32_t seed);
std::shared_ptr<const Catalog> pool_of(uint32_t seed);
void plan_of(const Catalog& catalog, const Choice& choice, StagePlan* out);
Mode mode_of(int stage_mode);
// To the log: the backdrop, and by which rule it is this one: the mode's own, the chart's (the first of the presets), a
// folder's, or drawn.
void say_choice(const Catalog& catalog, const std::vector<std::string>& presets, int stage_mode, const Choice& choice, const StagePlan& plan);

long long file_size(const std::string& path);  // -1 for none
bool read_file(const std::string& path, std::string* out, size_t most);
bool make_folders(const std::string& path);    // all of them
bool replace_with(const std::string& next, const std::string& path);

}  // namespace stage

#endif  // OTPV_STAGE_LIBRARY_H
