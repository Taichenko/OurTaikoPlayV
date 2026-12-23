// EntryAbout.cs: the version at Entry's top left; at its top right the feedback and GitHub buttons, with the
// repository's stars on a pill below them.
#ifndef OTPV_ABOUT_H
#define OTPV_ABOUT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { ABOUT_NONE, ABOUT_FEEDBACK, ABOUT_GITHUB, ABOUT_STARS } AboutPart;

// `stars`: -1 while the count is not known.
AboutPart about_at(int x, int y, int stars);
// A count as it is shown: 19, 1.2k, 34.5k, 1.2M.
void about_abbreviate(int count, char out[16]);
const char* about_url(AboutPart part);
void about_draw(int stars, AboutPart held);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_ABOUT_H
