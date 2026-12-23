"""The song loading curtain's pictures (SongTransition.cs) at the size the Vita shows them.

Unity draws them in linear light, bilinear and without mipmaps. What never moves is sampled here just as
Unity samples it for a 960x540 view, so it lands on the screen texel for pixel:

  rainbow_bg.png       Rainbow      960x540
  glow.png             Glow         960x256   (1600x512 stretched to 1920x512)
  hint.png             Hint         its written part alone, HINT below
  stars.png            the eleven Stars, each where it is on the screen: a column of STAR x STAR cells
  band.png             TitleBand    800x128   (it widens; this is its size at rest)
  chara_left / right   Don, Katsu   280x280   (they move; at rest they lie on whole pixels)
  rainbow_bg_top.png   both curtains, 960x540 side by side (they stretch)

Straight alpha. Unity's importer (alphaIsTransparency) carries colour into the clear texels, so those
have no say in a mean's colour here.
"""
import argparse
import os
import numpy as np
from PIL import Image

STAR = 56  # curtain.c: STAR_CELL
HINT = (316, 80, 328, 78)  # curtain.c: HINT_*, in screen pixels of the 960x256 picture
# SongTransition.Stars: centre x, centre y, scale of 128
STARS = [(209.75, 542.55, 0.59998), (92.35, 283.00, 0.47829), (154.20, 330.75, 0.26784), (292.35, 246.35, 0.44998),
         (1259.00, 201.85, 0.78998), (1845.70, 228.45, 0.37422), (1791.70, 268.40, 0.24998), (1388.50, 664.80, 0.44713),
         (1821.20, 423.20, 0.56000), (1472.00, 607.70, 0.25038), (552.60, 628.95, 0.74998)]


def decode(v):
    v = v / 255.0
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)


def encode(v):
    v = np.clip(v, 0, 1)
    return np.where(v <= 0.0031308, v * 12.92, 1.055 * v ** (1 / 2.4) - 0.055) * 255.0


def load(path):
    """Linear RGB and alpha, 0..1."""
    a = np.asarray(Image.open(path).convert("RGBA")).astype(np.float64)
    return np.dstack([decode(a[..., :3]), a[..., 3:] / 255.0])


def sample(tex, u, v):
    """Bilinear, clamped, at texel coordinates u (columns) x v (rows)."""
    h, w = tex.shape[:2]
    rgb, weight = 0, 0
    alpha, plain = 0, 0
    fu, fv = u - 0.5, v - 0.5
    iu, iv = np.floor(fu).astype(int), np.floor(fv).astype(int)
    fu, fv = fu - iu, fv - iv
    for j in range(2):
        for i in range(2):
            t = tex[np.clip(iv + j, 0, h - 1)][:, np.clip(iu + i, 0, w - 1)]
            k = ((fv if j else 1 - fv)[:, None] * (fu if i else 1 - fu)[None, :])[..., None]
            seen = k * (t[..., 3:] > 0)
            rgb, weight = rgb + t[..., :3] * seen, weight + seen
            alpha, plain = alpha + t[..., 3:] * k, plain + k
    return np.dstack([rgb / np.maximum(weight, 1e-9), alpha / plain])


def place(tex, x, y, w, h, left, top, cols, rows):
    """What a w x h quad at (x, y) puts on the pixels from (left, top) on; clear outside of it."""
    px, py = left + np.arange(cols) + 0.5, top + np.arange(rows) + 0.5
    out = sample(tex, (px - x) / w * tex.shape[1], (py - y) / h * tex.shape[0])
    inside = ((py >= y) & (py < y + h))[:, None] & ((px >= x) & (px < x + w))[None, :]
    out[..., 3] *= inside
    return out


def save(path, tex):
    a = np.dstack([encode(tex[..., :3]), np.clip(tex[..., 3:], 0, 1) * 255.0])
    clear = a[..., 3] < 0.5
    a[clear] = 0
    # the edge's colour runs on a few texels, for the bilinear reads of what moves
    for _ in range(3):
        rgb, n = np.zeros(a.shape[:2] + (3,)), np.zeros(a.shape[:2] + (1,))
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            seen = ~np.roll(clear, (dy, dx), (0, 1))[..., None]
            rgb, n = rgb + np.roll(a[..., :3], (dy, dx), (0, 1)) * seen, n + seen
        grown = clear & (n[..., 0] > 0)
        a[grown, :3] = (rgb / np.maximum(n, 1))[grown]
        clear &= ~grown
    Image.fromarray((a + 0.5).astype(np.uint8)).save(path, optimize=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--skin", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    src = os.path.join(a.skin, "global", "rainbow_transition")
    dst = os.path.join(a.out, "skin", "global", "rainbow_transition")
    os.makedirs(dst, exist_ok=True)
    for name in os.listdir(dst):
        os.remove(os.path.join(dst, name))
    half = lambda t: place(t, 0, 0, t.shape[1] / 2, t.shape[0] / 2, 0, 0, t.shape[1] // 2, t.shape[0] // 2)
    rainbow = half(load(os.path.join(src, "rainbow_bg.png")))
    rainbow[..., 3] = 1  # 254 here and there; nothing lies behind it
    save(os.path.join(dst, "rainbow_bg.png"), rainbow)
    for name in ("rainbow_bg_top.png", "chara_left.png", "chara_right.png"):
        save(os.path.join(dst, name), half(load(os.path.join(src, name))))
    # rainbow_bg_bottom.png.meta: RainbowBand, RainbowGlow and RainbowStar, from the top here
    sheet = load(os.path.join(src, "rainbow_bg_bottom.png"))
    save(os.path.join(dst, "band.png"), half(sheet[0:256]))
    save(os.path.join(dst, "glow.png"), place(sheet[288:800], 0, 0, 960, 256, 0, 0, 960, 256))
    stars = []
    for x, y, scale in STARS:
        side = 64 * scale
        left, top = x / 2 - side / 2, y / 2 - side / 2
        stars.append(place(sheet[832:960, 0:128], left, top, side, side, int(np.floor(left)), int(np.floor(top)), STAR, STAR))
    save(os.path.join(dst, "stars.png"), np.vstack(stars))
    hint = half(load(os.path.join(src, "chara_center.png")))
    x, y, w, h = HINT
    rest = hint[..., 3].copy()
    rest[y:y + h, x:x + w] = 0
    assert rest.max() == 0, "the hint is written outside HINT"
    save(os.path.join(dst, "hint.png"), hint[y:y + h, x:x + w])
    print("wrote the loading curtain to", dst)


if __name__ == "__main__":
    main()
