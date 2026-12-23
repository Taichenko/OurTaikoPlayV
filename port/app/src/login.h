// Entry's sign-in (LoginPanel, LoginPanelFlow): a guest, an account of this device, or a new one
// through the account centre, by a QR code for the player's phone.
#ifndef OTPV_LOGIN_H
#define OTPV_LOGIN_H

#include <stdint.h>

#include "online.h"
#include "qr.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { LOGIN_CHOOSE, LOGIN_WAITING, LOGIN_ASK_SAVE, LOGIN_WORKING } LoginStage;
enum { LOGIN_GUEST, LOGIN_NEW, LOGIN_ACCOUNTS };  // the ring's items; the QR method comes after it

typedef struct {
  int open;
  float shown_sec;
  int stage;
  int cursor;
  int save;
  OnlineAccount accounts[ONLINE_MAX_ACCOUNTS];
  int account_count;
  float turned;         // the item at the front of the ring, on its way to the cursor's
  int dragging;
  float drag_x, drag_speed;
  char message[160];
  OnlineLogin login;
  QrCode qr;
} LoginPanel;

typedef enum { LOGIN_NOTHING, LOGIN_KA, LOGIN_DON, LOGIN_CLOSED, LOGIN_JOINED } LoginAct;

void login_open(LoginPanel* p);
// Each frame; LOGIN_JOINED once somebody plays.
LoginAct login_update(LoginPanel* p, float dt_sec);
LoginAct login_input(LoginPanel* p, uint32_t pressed);
LoginAct login_tap(LoginPanel* p, int x, int y);
void login_drag(LoginPanel* p, float dx, float dt_sec);
LoginAct login_drag_end(LoginPanel* p);
void login_draw(const LoginPanel* p);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_LOGIN_H
