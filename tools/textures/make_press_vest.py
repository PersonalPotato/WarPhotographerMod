"""Builds the PRESS vest textures from the vanilla PASGT vest.

The PASGT model is already fitted and skinned to the character, so the press vest reuses it and only swaps the
colour textures (BaseLoadoutClothComponent WornMaterialsOverride / ItemMaterialsOverride in WP_PressVest.et).

What it does to each texture:
  * removes the woodland camo (keeps only the fine fabric and stitching detail: a clamped high-pass of the luminance;
    the folds come from the vanilla normal map, which is kept)
  * recolours it navy, like the reference press vests
  * worn texture only: paints a white-on-navy PRESS patch on the chest and a bigger PRESS on the upper back

Usage (Python 3 with Pillow):
  python make_press_vest.py <worn PASGT BCR .png> <item PASGT BCR .png> <output folder>
The vanilla .edds textures can be turned into .png with edds_to_png() below.
Patch positions are in texture pixels (2048 x 2048) and were found with a labelled grid texture in game.
"""

import io
import struct
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

NAVY = (25, 30, 58)  # albedo; reads as the reference navy under game lighting
PATCH_NAVY = (19, 23, 45)
WHITE = (226, 228, 230)

# Chest: the larger front half (texture grid columns 10-12, rows D-E). Back: upper back (columns 1-6, rows J-K).
FRONT_PATCH = (1325, 400, 1690, 535)  # left, top, right, bottom
BACK_PATCH = (150, 1200, 760, 1390)


def edds_to_png(src, dst):
    """Decode an uncompressed-container Enfusion .edds (DDS header + COPY mip blocks) to .png."""
    d = open(src, "rb").read()
    mips = struct.unpack("<I", d[28:32])[0]
    pos = 0x94
    sizes = []
    for _ in range(mips):
        sizes.append(struct.unpack("<I", d[pos + 4:pos + 8])[0])
        pos += 8
    blocks = []
    for size in sizes:
        blocks.append(d[pos:pos + size])
        pos += size
    header = bytearray(d[:0x94])
    struct.pack_into("<I", header, 28, 1)
    Image.open(io.BytesIO(bytes(header) + max(blocks, key=len))).save(dst)


def recolour(src):
    """Navy fabric that keeps the source's fine detail and its roughness (alpha)."""
    rgba = src.convert("RGBA")
    roughness = rgba.getchannel("A")
    lum = rgba.convert("L")
    low = lum.filter(ImageFilter.GaussianBlur(5))
    # Fine detail only: lum - low, clamped so the strong camo edges drop out and the weave and stitching stay.
    detail = ImageChops.subtract(lum, low, 1, 128)
    detail = detail.point(lambda v: 128 + 2 * max(-11, min(11, v - 128)))
    out = Image.new("RGB", rgba.size, NAVY)
    # overlay-style: multiply navy by (detail / 128)
    channels = []
    for i, c in enumerate(out.split()):
        base = NAVY[i]
        channels.append(detail.point(lambda v, b=base: max(0, min(255, int(b * v / 128.0)))))
    out = Image.merge("RGB", channels)
    out.putalpha(roughness)
    return out, detail


def font(size):
    for name in ("arialbd.ttf", "DejaVuSans-Bold.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def patch(img, detail, box, border):
    """A darker navy patch with a pale edge and white PRESS letters, shaded with the fabric detail."""
    left, top, right, bottom = box
    w, h = right - left, bottom - top
    layer = Image.new("RGB", (w, h), PATCH_NAVY)
    draw = ImageDraw.Draw(layer)
    draw.rectangle([border // 2, border // 2, w - 1 - border // 2, h - 1 - border // 2], outline=(52, 58, 96), width=border)

    size = int(h * 0.8)
    f = font(size)
    while f.getbbox("PRESS")[2] - f.getbbox("PRESS")[0] > w * 0.86:
        size -= 2
        f = font(size)
    bb = f.getbbox("PRESS")
    tx = (w - (bb[2] - bb[0])) // 2 - bb[0]
    ty = (h - (bb[3] - bb[1])) // 2 - bb[1]
    draw.text((tx, ty), "PRESS", font=f, fill=WHITE)

    # shade with the vest's wrinkles so the patch sits on the fabric
    shade = detail.crop(box)
    channels = []
    for c in layer.split():
        channels.append(ImageChops.multiply(c, shade.point(lambda v: max(0, min(255, int(v * 1.6))))).point(lambda v: min(255, int(v * 1.25))))
    layer = Image.merge("RGB", channels)

    rough = img.getchannel("A").crop(box)
    layer.putalpha(rough.point(lambda v: min(255, v + 20)))  # the patch is matt
    img.paste(layer, (left, top))


def main():
    worn_src, item_src, out_dir = sys.argv[1], sys.argv[2], sys.argv[3]

    worn, detail = recolour(Image.open(worn_src))
    patch(worn, detail, FRONT_PATCH, 8)
    patch(worn, detail, BACK_PATCH, 12)
    worn.save(out_dir + "/WP_PressVest_BCR.png")

    item, _ = recolour(Image.open(item_src))
    item.save(out_dir + "/WP_PressVest_item_BCR.png")


if __name__ == "__main__":
    main()
