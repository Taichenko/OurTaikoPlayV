#include "don_model.h"

#include <stdlib.h>
#include <string.h>

int don_model_hold(DonModel* m, void* p) {
  if (!p) return 0;
  if (m->nheld == (int)(sizeof m->held / sizeof *m->held)) {
    free(p);
    return 0;
  }
  m->held[m->nheld++] = p;
  return 1;
}

#if DON_NEON
static uint32_t bits(float f) {
  uint32_t u;
  memcpy(&u, &f, sizeof u);
  return u;
}

static int same_binding(const DonSet* a, const DonVertex* b) {
  return !memcmp(a->j, b->j, sizeof a->j) && !memcmp(a->w, b->w, sizeof a->w);
}

// An outfit has up to 230 sets, so they are found by a hash of what they are.
static int make_sets(DonModel* m) {
  int posed = 0, room = 256, fours = 0, ok = 0;
  for (int i = 0; i < m->nprim; ++i) posed += m->prim[i].vcount - m->prim[i].mids;
  enum { SLOTS = 4096 };
  int* const slot = (int*)malloc(SLOTS * sizeof *slot);  // the last set of that hash
  int* before = (int*)malloc((size_t)room * sizeof *before);  // and the one before it of the same
  uint16_t* const of = (uint16_t*)malloc((size_t)(posed + 1) * sizeof *of);
  m->sets = (DonSet*)malloc((size_t)room * sizeof *m->sets);
  if (!slot || !before || !of || !m->sets) goto done;
  memset(slot, 0xFF, SLOTS * sizeof *slot);
  for (int i = 0, n = 0; i < m->nprim; ++i)
    for (int k = 0; k < m->prim[i].vcount - m->prim[i].mids; ++k, ++n) {
      const DonVertex* v = &m->prim[i].verts[k];
      uint32_t hash = v->j[0] | (uint32_t)v->j[1] << 8 | (uint32_t)v->j[2] << 16 | (uint32_t)v->j[3] << 24;
      for (int c = 0; c < 4; ++c) hash = hash * 16777619u ^ bits(v->w[c]);
      hash = (hash ^ hash >> 15) % SLOTS;
      int s = slot[hash];
      while (s >= 0 && !same_binding(&m->sets[s], v)) s = before[s];
      if (s < 0) {
        if (m->nset == room) {
          DonSet* sets = (DonSet*)realloc(m->sets, 2 * (size_t)room * sizeof *sets);
          if (sets) m->sets = sets;
          int* more = (int*)realloc(before, 2 * (size_t)room * sizeof *more);
          if (more) before = more;
          if (!sets || !more) goto done;
          room *= 2;
        }
        s = m->nset++;
        memcpy(m->sets[s].j, v->j, sizeof v->j);
        memcpy(m->sets[s].w, v->w, sizeof v->w);
        m->sets[s].count = 0;
        before[s] = slot[hash];
        slot[hash] = s;
      }
      ++m->sets[s].count;
      of[n] = (uint16_t)s;
    }
  for (int s = 0; s < m->nset; ++s) {
    m->sets[s].four = fours;
    fours += (m->sets[s].count + 3) / 4;
    m->sets[s].count = 0;
  }
  m->fours = (DonFour*)calloc((size_t)fours + 1, sizeof *m->fours);
  if (!m->fours) goto done;
  for (int i = 0, n = 0; i < m->nprim; ++i)
    for (int k = 0; k < m->prim[i].vcount - m->prim[i].mids; ++k, ++n) {
      const DonVertex* v = &m->prim[i].verts[k];
      DonSet* set = &m->sets[of[n]];
      DonFour* f = &m->fours[set->four + set->count / 4];
      const int c = set->count++ % 4;
      f->at[c] = (uint16_t)(m->prim[i].base + k);
      f->px[c] = v->px;
      f->py[c] = v->py;
      f->pz[c] = v->pz;
      f->nx[c] = v->nx;
      f->ny[c] = v->ny;
      f->nz[c] = v->nz;
      f->thick[c] = v->thick;
    }
  ok = 1;
done:
  free(slot);
  free(before);
  free(of);
  return ok;
}
#endif

int don_model_finish(DonModel* m) {
  m->verts = m->corners = 0;
  for (int i = 0; i < m->nprim; ++i) {
    m->prim[i].base = m->verts;
    m->verts += m->prim[i].vcount;
    m->corners += m->prim[i].icount;
  }
  m->uv = (float(*)[2])malloc((size_t)(m->verts + 1) * sizeof *m->uv);
  if (!m->uv) return 0;
  for (int i = 0; i < m->nprim; ++i) {
    const DonPrim* p = &m->prim[i];
    float(*uv)[2] = m->uv + p->base;
    const int posed = p->vcount - p->mids;
    for (int k = 0; k < posed; ++k) {
      uv[k][0] = p->verts[k].u;
      uv[k][1] = p->verts[k].v;
    }
    for (int k = 0; k < p->mids; ++k)
      for (int c = 0; c < 2; ++c) uv[posed + k][c] = (uv[p->mid[k][0]][c] + uv[p->mid[k][1]][c]) * 0.5f;
  }
#if DON_NEON
  if (!make_sets(m)) return 0;
  if (m->own) {  // they are in the fours now
    for (int i = 0; i < m->nprim; ++i) m->prim[i].verts = NULL;
    free(m->own);
    m->own = NULL;
  }
  return 1;
#else
  return 1;
#endif
}

int don_model_textures(DonModel* m, int most) {
  int made = 0;
  for (int i = 0; i < m->nsheet * 3; ++i) {
    DonSheet* s = &m->sheet[i / 3];
    if (s->tex[i % 3]) continue;
    if (most && made == most) return 0;
    if (!s->px[i % 3]) {
      if (i % 3) continue;  // what is never tinted has the first alone
      return -1;
    }
    s->tex[i % 3] = gfx_texture_create(s->px[i % 3], s->w, s->h);
    if (!s->tex[i % 3]) return -1;
    free(s->px[i % 3]);
    s->px[i % 3] = NULL;
    ++made;
  }
  for (int i = 0; i < m->nsheet * 3; ++i)
    if (m->sheet[i / 3].opaque && m->sheet[i / 3].tex[i % 3]) gfx_texture_opaque(m->sheet[i / 3].tex[i % 3]);
  return 1;
}

void don_model_free(DonModel* m) {
  for (int i = 0; i < m->nsheet * 3; ++i) {
    free(m->sheet[i / 3].px[i % 3]);
    if (m->sheet[i / 3].tex[i % 3]) gfx_texture_free(m->sheet[i / 3].tex[i % 3]);
  }
  for (int i = 0; i < m->nheld; ++i) free(m->held[i]);
  free(m->own);
  free(m->uv);
#if DON_NEON
  free(m->fours);
  free(m->sets);
#endif
  memset(m, 0, sizeof *m);
}

unsigned don_model_texture_bytes(const DonModel* m) {
  unsigned n = 0;
  for (int i = 0; i < m->nsheet; ++i)
    for (int t = 0; t < 3; ++t)  // a background has one of each
      if (m->sheet[i].tex[t] || m->sheet[i].px[t]) n += 4u * (unsigned)(m->sheet[i].w * m->sheet[i].h);
  return n;
}
