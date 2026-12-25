// StageDownloads.cs: the backdrops the game does not carry, from the distribution root. Upstream takes them as bundles
// built for each of Unity's platforms; the console has none, and takes the files these are made from:
//   stage/bundle/2/catalog.json   every set and preset
//   stage/otanim/index.json       each file's name ("header/miku"), where it is, its size and SHA-256
// Both are read once a launch, and the catalog is kept beside the fetched files. A play's own come as the play is
// prepared, each packed on its way (stage_pack.h), and files.json remembers which version of each is here. Nothing here
// keeps a play from starting: what cannot be had is passed over for what can.
#ifndef OTPV_STAGE_DOWNLOADS_H
#define OTPV_STAGE_DOWNLOADS_H

#include "stage_plan.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STAGE_ASKED 9  // the chart's preset and those of the folders around it
typedef struct {
  char presets[STAGE_ASKED][48];  // the one that counts most first
  int count;
  int mode;                       // STAGE_SINGLE ...
  uint32_t seed;                  // a room's, whose players all come to the same (StageDraw); 0: any
} StageAsk;

// Has a thread choose a play's backdrop and fetch what it needs.
void stage_choose_begin(const StageAsk* ask);
int stage_choosing(void);              // between stage_choose_begin and stage_choose_done's 1
int stage_choose_done(StagePlan* out); // 1 once it is chosen, and all of it is here
void stage_choose_give_up(void);       // it is made out of what is here instead, which takes a moment more
void stage_choose_progress(long long* received, long long* expected);  // 0, 0 when nothing is downloaded
void stage_choose_stop(void);          // before the network stops

#ifdef __cplusplus
}

#include <atomic>
#include <string>

#include "stage_library.h"

class NetClient;

namespace stage {

// Reads the published catalog and index, unless this launch has them.
void refresh(NetClient& net, const std::atomic<bool>& cancel);
bool has_index();
void forget();  // what was read, as the next launch finds things
// `draw` begins the draw anew for each choice; `pool`: Catalog::choose's.
Choice resolve(const std::vector<std::string>& presets, Mode mode, const std::function<Catalog::Random()>& draw, const std::atomic<bool>& cancel, const Catalog* pool = nullptr);

}  // namespace stage

// online.cpp's: Distribution.RootAsync, and the canonical one to fall back on
std::string online_distribution_root(NetClient& net, const std::atomic<bool>& cancel);
extern const char* const ONLINE_DISTRIBUTION;
#endif

#endif  // OTPV_STAGE_DOWNLOADS_H
