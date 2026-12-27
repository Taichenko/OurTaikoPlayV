// A song of remote two-player play while it is loaded and played (RemoteMode.cs, RemotePairMode.cs, RemoteHudView.cs, and
// SongLoadingScene.LoadRemote): the second seat (second_seat.h) that a player at another console sits at, between the
// room's session (remote.h) and the game. The song begins when the two have agreed, is never stopped, and goes on alone
// when the partner or the connection is gone.
//
//   where the players wait for each other, every frame after remote_look:  if (remote_play_launch(g, state)) return;
// From its first 1 on the song is on its way: the curtain closes over that screen, and nothing more is to be done until
// `back` has opened again. Meanwhile the play calls remote_look, once a frame. How the song ended is remote_outcome.h's.
#ifndef OTPV_REMOTE_PLAY_H
#define OTPV_REMOTE_PLAY_H

#include "game.h"
#include "remote.h"

#ifdef OTPV_ROOMS

#ifdef __cplusplus
extern "C" {
#endif

// RemoteDirector.Launch: 1 from when the room has begun to load a song that was not played yet until its curtain closes.
// The room is told of a song that this game does not have.
int remote_play_launch(OtpvGame* g, const RemoteState* now, OtpvScreen back);
int remote_play_on(void);                 // from then until `back` is there
const RemoteState* remote_play_now(void);  // what the play has seen of the session in this frame

// Where the song has to be, by the session's clock, as game_update takes a clock from outside: for a console whose sound
// says nothing of it. NAN while no song runs.
double remote_play_clock_ms(const OtpvGame* g);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ROOMS
#endif  // OTPV_REMOTE_PLAY_H
