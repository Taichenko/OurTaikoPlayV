// Entry's sign-in (LoginPanel, LoginPanelFlow): a guest, an account of this device, or a new one by its
// username and password (OnlineManager.LoginAsync), which the system's keyboard takes.
#ifndef OTPV_LOGIN_H
#define OTPV_LOGIN_H

#include <stdint.h>

#include "online.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { LOGIN_CHOOSE, LOGIN_TYPING, LOGIN_WAITING, LOGIN_ASK_SAVE, LOGIN_WORKING } LoginStage;
enum { LOGIN_GUEST, LOGIN_NEW, LOGIN_ACCOUNTS };  // the ring's items; the form comes after it
enum { LOGIN_FIELD_NAME, LOGIN_FIELD_PASSWORD, LOGIN_FIELD_SUBMIT, LOGIN_FIELDS };
#define LOGIN_TEXT_BYTES 256

typedef struct {
  int open;
  float shown_sec;
  int stage;
  int cursor;
  int save;
  OnlineAccount accounts[ONLINE_MAX_ACCOUNTS];
  int account_count;
  int discs;            // on the pedestals, instead of Dons
  float turned;         // the item at the front of the ring, on its way to the cursor's
  int dragging;
  float drag_x, drag_speed;
  char message[160];
  OnlineLogin login;
  int typing;           // the field the keyboard is up for
  char name[LOGIN_TEXT_BYTES];
  char password[LOGIN_TEXT_BYTES];  // until it is handed over or the panel is left; never written anywhere
} LoginPanel;

// LOGIN_GUEST_JOINED: at once, on the press. LOGIN_TYPE: the keyboard is wanted for p->typing.
typedef enum { LOGIN_NOTHING, LOGIN_KA, LOGIN_DON, LOGIN_CLOSED, LOGIN_JOINED, LOGIN_GUEST_JOINED, LOGIN_TYPE } LoginAct;

void login_open(LoginPanel* p);
void login_close(LoginPanel* p);
// The keyboard is gone; NULL leaves the field as it was.
LoginAct login_typed(LoginPanel* p, const char* text);
// Each frame; LOGIN_JOINED once somebody plays.
LoginAct login_update(LoginPanel* p, float dt_sec);
LoginAct login_input(LoginPanel* p, uint32_t pressed);
LoginAct login_tap(LoginPanel* p, int x, int y);
LoginAct login_drag(LoginPanel* p, float dx, float dt_sec);
LoginAct login_drag_end(LoginPanel* p);
// LoginPanel.LeavePedestal: where the Don of whoever just joined stood, and how large; 0 when it was not one
// of the ring's.
int login_leaves_ring(const LoginPanel* p, float* x, float* y, float* scale);
// Each frame: asks for the ring's Dons, which come one by one. Without `dons` (3D角色 is off) discs stand there.
void login_stills(LoginPanel* p, int dons);
void login_draw(const LoginPanel* p);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_LOGIN_H
