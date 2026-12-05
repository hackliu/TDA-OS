#!/usr/bin/env python3
"""Regenerate the three built-in logos as clean RGBA PNGs.

The visual masters live in assets/source/:

  Logo.svg          vector master for the default warning logo
  Login.svg         vector master for the login-page / warning logo
  GB-master.png     high-resolution master of the GB 46864 badge
  *-master.png      rendered 4096 px working masters

Exports in assets/ are sRGB 8-bit RGBA, have a transparent background,
4% transparent safe margin, and a 2048 px long edge.  Transparent pixels
are colour-bled from the nearest opaque pixel so the framebuffer scaler
cannot produce a white halo around a logo.

Requires: python3-gi (Rsvg), Pillow, numpy, scipy, fontTools.
"""
import math
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "assets" / "source"
ASSETS = ROOT / "assets"

# Optional directory with cairosvg/cairocffi installed via pip --target.
if os.environ.get("TDA_LOGO_TOOLS"):
    sys.path.insert(0, os.environ["TDA_LOGO_TOOLS"])

FONT = "/usr/share/fonts/opentype/noto/NotoSansCJK-Black.ttc"
FONT_FACE = 2  # Noto Sans CJK SC Black

LONG_EDGE = 2048
MASTER_EDGE = 4096
PAD = 0.04


# --------------------------------------------------------------------------
# SVG helpers
# --------------------------------------------------------------------------

def glyph_paths(text, font_path=FONT, face=FONT_FACE, size=260,
                baseline=0, center_x=800, letter_spacing=8):
    """Return SVG <path> elements for text converted to outlines."""
    from fontTools.ttLib import TTFont
    from fontTools.pens.svgPathPen import SVGPathPen

    font = TTFont(font_path, fontNumber=face)
    upem = font["head"].unitsPerEm
    cmap = font.getBestCmap()
    glyph_set = font.getGlyphSet()
    hmtx = font["hmtx"]
    scale = size / upem

    # Measure first so the string can be centred.
    total = 0.0
    glyphs = []
    for ch in text:
        name = cmap.get(ord(ch))
        if not name:
            raise SystemExit(f"font has no glyph for {ch!r}")
        adv = hmtx[name][0] * scale
        glyphs.append((name, total))
        total += adv + letter_spacing
    total -= letter_spacing
    x = center_x - total / 2.0

    parts = []
    for name, _ in glyphs:
        pen = SVGPathPen(glyph_set, ntos=lambda v: f"{v:.2f}")
        glyph_set[name].draw(pen)
        d = pen.getCommands()
        parts.append(
            f'<path d="{d}" transform="translate({x:.2f},{baseline:.2f}) '
            f'scale({scale:.6f},{-scale:.6f})"/>'
        )
        x += hmtx[name][0] * scale + letter_spacing
    return "\n".join(parts), total


def gear_path(cx, cy, outer, root, hole, teeth=8):
    """A gear silhouette with a concentric hole, as one even-odd path."""
    pts = []
    step = 2 * math.pi / teeth
    for i in range(teeth):
        a = i * step - math.pi / 2
        # root -> shoulder -> two outer corners -> root
        for frac, rad in ((-0.30, root), (-0.19, root), (-0.13, outer),
                          (0.13, outer), (0.19, root), (0.30, root)):
            ang = a + frac * step
            pts.append((cx + rad * math.cos(ang), cy + rad * math.sin(ang)))
    d = "M " + " L ".join(f"{x:.2f},{y:.2f}" for x, y in pts) + " Z"
    # Hole as a second subpath (opposite winding is unnecessary with evenodd).
    d += (f" M {cx - hole:.2f},{cy:.2f}"
          f" a {hole:.2f},{hole:.2f} 0 1,0 {2 * hole:.2f},0"
          f" a {hole:.2f},{hole:.2f} 0 1,0 {-2 * hole:.2f},0 Z")
    return d


def write_logo_svg():
    text, _ = glyph_paths("禁止使用", size=360, baseline=1820,
                          center_x=800, letter_spacing=10)
    keys = []
    # Four rows of key caps on the keyboard.
    for row, y in enumerate((1058, 1094, 1130, 1166)):
        x = 342
        widths = (34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34, 34)
        if row == 3:
            widths = (52, 34, 34, 34, 34, 34, 34, 34, 34, 34, 52)
        for w in widths:
            keys.append(
                f'<rect x="{x}" y="{y}" width="{w}" height="24" rx="6" '
                f'fill="#6E777E"/>'
            )
            x += w + 8
    svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="1600" height="2000"
     viewBox="0 0 1600 2000">
  <title>TDA-OS default warning logo</title>
  <defs>
    <clipPath id="sign-inner">
      <circle cx="800" cy="790" r="680"/>
    </clipPath>
    <linearGradient id="screen" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#8D979E"/>
      <stop offset="1" stop-color="#6E787F"/>
    </linearGradient>
  </defs>

  <!-- computer -->
  <g>
    <rect x="410" y="500" width="650" height="440" rx="34"
          fill="#4E575D" stroke="#333B41" stroke-width="14"/>
    <rect x="452" y="542" width="566" height="330" rx="16"
          fill="url(#screen)"/>
    <path d="M452 560 L1018 542 L1018 590 L452 620 Z" fill="#A7B0B6"
          opacity="0.28"/>
    <path d="M700 940 L900 940 L942 1012 L658 1012 Z" fill="#3F474D"/>
    <rect x="630" y="1012" width="340" height="26" rx="13" fill="#333B41"/>

    <rect x="1080" y="620" width="180" height="430" rx="24"
          fill="#4E575D" stroke="#333B41" stroke-width="14"/>
    <rect x="1110" y="704" width="120" height="12" rx="6" fill="#333B41"/>
    <rect x="1110" y="766" width="120" height="12" rx="6" fill="#333B41"/>
    <rect x="1110" y="828" width="120" height="12" rx="6" fill="#333B41"/>
    <circle cx="1170" cy="1000" r="13" fill="#333B41"/>

    <rect x="320" y="1040" width="660" height="150" rx="18"
          fill="#4E575D" stroke="#333B41" stroke-width="12"/>
    {''.join(keys)}
  </g>

  <!-- prohibition sign -->
  <g clip-path="url(#sign-inner)">
    <line x1="380" y1="370" x2="1220" y2="1210" stroke="#D71920"
          stroke-width="150"/>
  </g>
  <circle cx="800" cy="790" r="680" fill="none" stroke="#D71920"
          stroke-width="150"/>

  <!-- title -->
  <g fill="#D71920">
    {text}
  </g>
</svg>
'''
    (SOURCE / "Logo.svg").write_text(svg, encoding="utf-8")


def write_login_svg():
    gear = gear_path(800, 562, 142, 108, 50, teeth=8)
    svg = f'''<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="832"
     viewBox="0 0 1024 832">
  <title>TDA-OS login logo</title>
  <!-- browser window -->
  <rect x="18" y="18" width="988" height="796" rx="60" fill="none"
        stroke="#B60106" stroke-width="26"/>
  <line x1="18" y1="142" x2="1006" y2="142" stroke="#B60106"
        stroke-width="26"/>
  <circle cx="86" cy="80" r="16" fill="#C81A16"/>
  <circle cx="142" cy="80" r="16" fill="#C81A16"/>
  <circle cx="198" cy="80" r="16" fill="#C81A16"/>
  <!-- content lines -->
  <g stroke="#B60106" stroke-width="24" stroke-linecap="round">
    <line x1="110" y1="274" x2="790" y2="274"/>
    <line x1="110" y1="392" x2="520" y2="392"/>
    <line x1="110" y1="510" x2="450" y2="510"/>
  </g>
  <!-- settings gear -->
  <path d="{gear}" fill="#C81A16" stroke="#9C0004" stroke-width="9"
        stroke-linejoin="round" fill-rule="evenodd"/>
</svg>
'''
    (SOURCE / "Login.svg").write_text(svg, encoding="utf-8")


# --------------------------------------------------------------------------
# Raster helpers
# --------------------------------------------------------------------------

def render_svg(svg_path, png_path, long_edge=MASTER_EDGE):
    import xml.etree.ElementTree as ET

    root = ET.parse(svg_path).getroot()
    dim_w = float(root.get("width", "1024"))
    dim_h = float(root.get("height", "1024"))
    k = long_edge / max(dim_w, dim_h)
    w = max(1, int(round(dim_w * k)))
    h = max(1, int(round(dim_h * k)))

    try:
        import cairosvg
        cairosvg.svg2png(url=str(svg_path), write_to=str(png_path),
                         output_width=w, output_height=h)
    except ImportError:
        # Fall back to librsvg when the GI cairo bindings are present.
        import cairo
        import gi
        gi.require_version("Rsvg", "2.0")
        from gi.repository import Rsvg
        handle = Rsvg.Handle.new_from_file(str(svg_path))
        surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, w, h)
        ctx = cairo.Context(surface)
        ctx.scale(k, k)
        handle.render_cairo(ctx)
        surface.write_to_png(str(png_path))
    print(f"rendered {svg_path.name} -> {png_path.name} ({w}x{h})")


def bleed_colours(rgba):
    """Give every pixel the colour of its nearest opaque neighbour."""
    alpha = rgba[:, :, 3]
    opaque = alpha >= 250
    if not opaque.any():
        return rgba
    idx = ndimage.distance_transform_edt(
        ~opaque, return_distances=False, return_indices=True)
    nearest = rgba[idx[0], idx[1], :3]
    out = rgba.copy()
    for c in range(3):
        out[:, :, c] = np.where(opaque, out[:, :, c], nearest[:, :, c])
    return out


def clean_alpha(rgba, min_component=4):
    alpha = rgba[:, :, 3].astype(np.int16)
    alpha[alpha < 10] = 0
    # Remove isolated alpha specks left by JPEG/compression noise.
    mask = alpha > 0
    lab, n = ndimage.label(mask)
    if n:
        sizes = ndimage.sum(mask, lab, range(1, n + 1))
        for i, size in enumerate(sizes, 1):
            if size < min_component:
                alpha[lab == i] = 0
    rgba[:, :, 3] = np.clip(alpha, 0, 255).astype(np.uint8)
    return rgba


def drop_white_specks(rgba, max_size=60):
    """Remove tiny opaque near-white blobs that are not part of the art."""
    r, g, b, a = (rgba[:, :, i] for i in range(4))
    white = (a >= 200) & (r > 240) & (g > 240) & (b > 240)
    lab, n = ndimage.label(white)
    if not n:
        return rgba
    sizes = ndimage.sum(white, lab, range(1, n + 1))
    for i, size in enumerate(sizes, 1):
        if size <= max_size:
            rgba[lab == i, 3] = 0
    return rgba


def normalise(src, master_path, export_path):
    im = Image.open(src).convert("RGBA")
    rgba = np.array(im)
    rgba = clean_alpha(rgba)
    rgba = drop_white_specks(rgba)
    im = Image.fromarray(rgba, "RGBA")

    bbox = im.getchannel("A").getbbox()
    if bbox:
        im = im.crop(bbox)
    w, h = im.size
    p = int(round(max(w, h) * PAD))
    canvas = Image.new("RGBA", (w + 2 * p, h + 2 * p), (0, 0, 0, 0))
    canvas.alpha_composite(im, (p, p))

    # Working master, then the shipped export.
    def resize_to(img, edge):
        w, h = img.size
        k = edge / max(w, h)
        return img.resize((max(1, round(w * k)), max(1, round(h * k))),
                          Image.LANCZOS)

    master = resize_to(canvas, MASTER_EDGE)
    m = bleed_colours(np.array(master))
    Image.fromarray(m, "RGBA").save(master_path, optimize=True)

    export = resize_to(canvas, LONG_EDGE)
    e = bleed_colours(np.array(export))
    e[e[:, :, 3] == 0, 3] = 0
    Image.fromarray(e, "RGBA").save(export_path, optimize=True)
    print(f"export {export_path.name}: {export.width}x{export.height}")


def main():
    SOURCE.mkdir(parents=True, exist_ok=True)
    write_logo_svg()
    write_login_svg()

    # GB is an official raster mark; keep its artwork, clean the edges.
    gb_src = SOURCE / "GB-original.png"
    if not gb_src.exists():
        raise SystemExit(f"missing {gb_src}")
    normalise(gb_src, SOURCE / "GB-master.png", ASSETS / "GB.png")

    for name in ("Logo", "Login"):
        svg = SOURCE / f"{name}.svg"
        raw = SOURCE / f"{name}-render.png"
        render_svg(svg, raw)
        normalise(raw, SOURCE / f"{name}-master.png", ASSETS / f"{name}.png")


if __name__ == "__main__":
    main()
