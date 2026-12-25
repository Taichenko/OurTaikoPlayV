// A song's lyrics over the play screen (LyricsView).
#ifndef OTPV_LYRICS_H
#define OTPV_LYRICS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Lyrics Lyrics;
// The files at `paths`, one to a line, played together; their extensions say what they are. NULL when none
// of them gives a line. Any thread, one at a time; what was made for another's looks is to be forgotten before it is
// drawn (text_looks_forget).
Lyrics* lyrics_load(const char* paths);
void lyrics_free(Lyrics* l);
// `seconds`: where the music is.
void lyrics_draw(Lyrics* l, double seconds);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_LYRICS_H
