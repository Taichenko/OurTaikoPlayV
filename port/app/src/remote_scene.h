// Remote two-player play in the game: which of its screens is up, and what they need of the others (RemoteDirector.cs,
// SongSelectManager.Remote.cs, ResultScene.Remote.cs, RemotePlayers.cs). remote_scene.c has it, game_parts.h its
// functions, which game.c calls:
//
//   Entry -> OTPV_SCREEN_REMOTE (remote_screen.h) -> song select, when it is this player's turn to choose, and back
//   -> both are ready: remote_play_launch (remote_play.h), every frame until it answers 0 or its curtain has closed
//   -> the loading, over whose curtain the two players stand (remote_load.h), and the play
//   -> OTPV_SCREEN_RESULT, on which remote_outcome's two rows stand (remote_result.h) as long as there is one; or, when
//      the song came to nothing or was left, OTPV_SCREEN_REMOTE at once
//
// The session is looked at once a frame, by the play while that has a round (remote_play_on) and else by
// remote_screen.c, and followed by this on every screen from the way in to the way out.
#ifndef OTPV_REMOTE_SCENE_H
#define OTPV_REMOTE_SCENE_H

#include "don_look.h"
#include "online.h"
#include "remote_result.h"
#include "remote_screen.h"

#ifdef OTPV_ROOMS

typedef struct {
  int on;               // from Entry until back there
  RemoteScreen screen;
  int pick;             // SceneSwitcher.RemotePick: song select is open for the room
  int opened;           // selectPrepared: it was, since the player came from Entry
  int picked_server;    // remotePicked, where the wheel stands again
  char picked[64];

  Plates result;
  int details;          // the own result: 1 its pictures and characters are coming, 2 it is up instead of the two rows
  float details_sec;    // since that was asked for
  int leaving;          // the result, for good
  int next;             // what the player was about to do when they were asked how the chart was

  int side, partner;    // whose colours the nameplate has, and whether somebody stands on the other: -1 not said yet
  int dons_at[2];       // where the player's Don and the partner's were placed last
  // Whoever sits down is seen once all of them is there: the Don in its look, the plate and the name (REMOTE_OWN,
  // REMOTE_OTHER, bits). For so long each has been waited for; the partner is not dressed before their look is known.
  int there;
  float hidden_sec[2], look_waits;
  int dressed;
  DonDress own_don;     // online_don's, once don_version says so
  int don_side;         // whose colours it has where the account has none

  // RemotePartner: whose look was asked for and in which phase of the room, and what of it has come (ONLINE_PARTNER_*).
  char look_of[REMOTE_ID];
  int look_phase, look_has, look_version;
  OnlinePlate look_plate;
  DonDress look_don;
} RemoteScene;

#endif  // OTPV_ROOMS
#endif  // OTPV_REMOTE_SCENE_H
