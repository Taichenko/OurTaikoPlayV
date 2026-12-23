#include "draw_list.h"

#include <string.h>

static void flush_batch(OtDrawList* dl) {
  if (dl->nverts == 0) return;
  if (dl->backend && dl->backend->batch) {
    dl->backend->batch(dl->backend->user, dl->texture, dl->verts, dl->nverts);
    ++dl->draws;
  }
  dl->nverts = 0;
}

void ot_dl_begin(OtDrawList* dl, OtDrawBackend* backend) {
  dl->backend = backend;
  dl->nverts = 0;
  dl->texture = -1;
  dl->scissor_on = false;
  dl->scissor = (OtRect){0.0f, 0.0f, 0.0f, 0.0f};
  dl->draws = 0;
}

void ot_dl_flush(OtDrawList* dl) { flush_batch(dl); }

void ot_dl_scissor(OtDrawList* dl, bool on, OtRect rect) {
  // A scissor change breaks the batch: the backend clips per batch.
  flush_batch(dl);
  dl->scissor_on = on;
  dl->scissor = rect;
  if (dl->backend && dl->backend->set_scissor) dl->backend->set_scissor(dl->backend->user, on, rect);
}

void ot_dl_quad(OtDrawList* dl, int texture, OtRect src, OtRect dst, OtColor tint) {
  if (dst.w <= 0.0f || dst.h <= 0.0f) return;
  if (dl->nverts + 4 > OT_DL_MAX_VERTS) flush_batch(dl);
  if (dl->texture != texture) {
    flush_batch(dl);
    dl->texture = texture;
  }

  const uint32_t color = ot_pack(tint);
  const float u0 = src.x, v0 = src.y, u1 = src.x + src.w, v1 = src.y + src.h;
  const float x0 = dst.x, y0 = dst.y, x1 = dst.x + dst.w, y1 = dst.y + dst.h;

  OtVertex* v = &dl->verts[dl->nverts];
  v[0] = (OtVertex){x0, y0, u0, v0, color};
  v[1] = (OtVertex){x1, y0, u1, v0, color};
  v[2] = (OtVertex){x1, y1, u1, v1, color};
  v[3] = (OtVertex){x0, y1, u0, v1, color};
  dl->nverts += 4;
}

void ot_dl_rect(OtDrawList* dl, OtRect dst, OtColor tint) {
  // The white texture is 1x1, so a full-texture source is (0,0,1,1) in texels.
  const OtRect src = {0.0f, 0.0f, 1.0f, 1.0f};
  ot_dl_quad(dl, OT_TEX_WHITE, src, dst, tint);
}
