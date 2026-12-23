// The system's keyboard (the IME dialog) for one line of text. It is drawn over the game's frames
// (gfx_vita_end), which go on meanwhile.
#ifndef OTPV_KEYBOARD_VITA_H
#define OTPV_KEYBOARD_VITA_H

int keyboard_open(const char* title, const char* text);  // both UTF-8; 0 when it does not come up
int keyboard_up(void);
// Once a frame: 1 when it has just been closed. `*text` is then what was typed, NULL if cancelled.
int keyboard_poll(const char** text);

#endif  // OTPV_KEYBOARD_VITA_H
