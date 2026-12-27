// The player's nameplate (NameplateView, PlateComposition, NameplateLayers): the pictures of the site's set in
// the order its layout says, the title and the name between them. Only the name before any set is here.
#ifndef OTPV_PLATE_H
#define OTPV_PLATE_H

#include "online.h"

#ifdef __cplusplus
extern "C" {
#endif

// Once a frame. `scene`: another one than the frame before starts the plate's clips again.
void plate_update(float dt_sec, int scene);
// Its canvas of 408 x 96 with the top left at (x, y), in design pixels.
void plate_draw(const char* name, float x, float y, float alpha);
// Wears this one instead of what online_plate says (tests).
void plate_wear(const OnlinePlate* plate);
// The side the player's plate is on, whose colours and badge it has: 0 1P's, 1 2P's.
void plate_side(int side);
// The other seat's in a play of two: what it wears, read on the pictures' thread (NULL: it goes), and with whose name.
// Until it is there only the name is.
void plate_wear_other(const OnlinePlate* plate);
void plate_draw_other(const char* name, float x, float y, float alpha);
// Whether the player's plate (0) or the other seat's (1) is there as it was last asked for, its texts too, which this
// has made.
int plate_there(int who, const char* name);
// PlateComposition.PlayRank: the rank-up effect from its start, its clip "<rank>/rankup_start" (it stays on its
// last picture) or "<rank>/rankup_end", <rank> as "5kyuu" .. "14dan". 0 when the plate has no place for it or
// there is no such clip. Only 段位道場's result plays it upstream.
int plate_play_rank(const char* clip);
void plate_free(void);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_PLATE_H
