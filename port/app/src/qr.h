// QrCode.cs: a QR code of bytes, versions 1 to 9 at error correction level M.
#ifndef OTPV_QR_H
#define OTPV_QR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QR_MAX_SIZE 53  // version 9

typedef struct {
  int size;                                   // modules a side, 0 for none
  uint8_t dark[QR_MAX_SIZE][QR_MAX_SIZE];     // [row][column]
} QrCode;

// Returns 0 when the text is too long (180 bytes fit).
int qr_encode(QrCode* qr, const char* text);

#ifdef __cplusplus
}
#endif

#endif  // OTPV_QR_H
