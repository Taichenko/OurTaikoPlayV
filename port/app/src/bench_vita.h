// Runs nobody plays, for an emulator: a script presses the buttons, touches the panel and keeps the
// frames, and the speed of the CPU it runs on is measured against the console's. Only in builds with
// -DOTPV_BENCH=ON; otherwise nothing of it is there.
//
// Each line of bench.txt is a wait and an act. The wait is in frames or, as in "500ms", in the game's time,
// which no frame takes further than 50 ms: that comes to the same where frames are slow.
//   <frames> press <button>...      left right up down circle cross square triangle l r start select,
//                                   ls-left ls-right ls-up ls-down, rs-... for the sticks
//   <frames> touch <x> <y> [<x2> <y2> <frames>]   a tap, or a drag, in design px
//   <frames> finger <x> <y> <n> <ms>   a finger on the panel itself, n times, one every ms
//   <frames> slide <x> <y> <x2> <y2> <ms> <stays>   likewise one that goes from here to there in ms, and is lifted `stays` ms later
//   <frames> where                  practice's start, the lane, the music and what was counted, to the log
//   <frames> shot <name>            writes bench/<name>.bmp
//   <frames> still <n>              the game's time stands still for n frames
//   <frames> stall <ms>             the frame is held up for so long
//   <frames> until <screen> <max>   waits on for OtpvScreen number <screen>
//   <frames> song <ms>              waits on for the song to be there, or the play screen left
//   <frames> ask                    Result's question about a chart comes up, which needs an account otherwise
//   <frames> gallery [<page> <state> <language>]   the rooms' parts instead of the game (room_gallery.h); without a page the
//                                   game again. The presses and touches after it are theirs.
//   <frames> ghost [<score> <score>]   ghost_select.h's screen; with the scores, on its result
//   <frames> battle                     there: a battle on the first song, against a made-up record
//   <frames> second ghost|partner [below]   on song select, with the course chosen: the next song has a second lane, of
//                                   a made-up record or of a partner made of it (second_demo.h); below: the player's is the lower
//   <frames> note <words>           to the log; run-vita3k.sh takes "xdotool ..." for an order on Linux
//   <frames> line <port> <TLS port>  tries grpc_line.c on app/tests/grpc_server.py's ports of this very machine; its
//                                   ca.pem is bench_grpc.pem beside bench.txt
//   <frames> room <port>             a room of grpc_server.py's (multi.cpp): joined, lost, left, and what it takes
//   <frames> duel <port> <number>    three songs in a room of two there (remote.cpp), against remote_server_test partner
//   <frames> remote <port> <number> <course> <song>   on song select: the game plays in such a room by itself, on that
//                                   course (0 to 4) and, where it chooses, that chart of Fanmade's, against
//                                   remote_play_server_test partner; what the clocks say goes to the log
//   <frames> duo <port> [board]     from Entry into the screens of such a room, where the script does what a player would and
//                                   only the drum is struck by itself; <port> board: the script goes in by Entry's board
//   <frames> plate <key>            presses that plate of theirs: "join", "key:4", "ready", "again"
//   <frames> rooms [<port> [board]]   the rooms' screen (room_screen.h) from Entry, signed in as far as it is concerned, with
//                                   grpc_server.py's rooms on that port; without one with the site's, which take an account.
//                                   board: it is left to the script to open them from Entry's board
//   <frames> files <n>             four threads open, read and close n files each at once, and what went wrong
//   <frames> quit
#ifndef OTPV_BENCH_VITA_H
#define OTPV_BENCH_VITA_H

#include <stdint.h>

#include "game.h"

#ifdef OTPV_BENCH
void bench_start(const char* data_dir);
void bench_line(const char* args);  // bench_line.c
void bench_room(const char* args);  // likewise
void bench_duel(const char* args);
void bench_remote(const char* args);
void bench_duo(OtpvGame* g, const char* args);
int bench_partner(void);  // whether there is one in the remote room
void bench_plate(OtpvGame* g, const char* key);
uint32_t bench_remote_frame(OtpvGame* g);  // what the player of that strikes in this frame
void bench_rooms(const char* args);  // likewise
uint32_t bench_input(OtpvGame* g, uint32_t* held);  // the OTPV_BTN_* that go down in this frame
int bench_finger(int* x, int* y);  // its id while there is one, 0 without
int bench_still(void);  // whether this frame takes no time
int bench_draw(void);  // 1: something else is on the screen than the game
void bench_frame_done(void);
// What a slow frame's time went to: from bench_us() to now was spent on one more of `what`.
enum { BENCH_GLYPH, BENCH_PICTURE, BENCH_TEXTURE, BENCH_KINDS };
uint64_t bench_us(void);
void bench_spent(int what, uint64_t since);
int bench_count(int what);  // this frame
void bench_slow(int screen, int phase, int update_us, int don_us, int render_us);
#else
static inline void bench_start(const char* data_dir) { (void)data_dir; }
static inline uint32_t bench_input(OtpvGame* g, uint32_t* held) { (void)g; (void)held; return 0; }
static inline int bench_finger(int* x, int* y) { (void)x; (void)y; return 0; }
static inline int bench_still(void) { return 0; }
static inline int bench_draw(void) { return 0; }
static inline void bench_frame_done(void) {}
#endif

#endif  // OTPV_BENCH_VITA_H
