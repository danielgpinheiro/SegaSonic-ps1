#!/usr/bin/env python3
"""The loading picture and the memory card's icon, from pictures of your own in art/ (never in git: they show the game's characters):
  art/loading.*    an animation on one plain colour (that colour goes, from the edges in): 80 x 48 pixels, 15 colours
  art/card_icon.*  a picture, best with a clear ground: 16 x 16, 15 colours
art.inc for ports/ps1/platform/art.cpp. Without a picture the program draws its own: turning dots, a ring. Needs Pillow when there is one.
A frame of the animation is what changed since the one before, in runs over its bytes (two pixels each): how many stay as they are, how
many follow, then these; 0, 0 is its end. The first is made from the last one, but for the very first time: from nothing."""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
ART = ROOT / "art"
WIDTH, HEIGHT, COLOURS = 80, 48, 15
CLEAR = (255, 0, 255)


def picture(name):
    return next(iter(sorted(ART.glob(f"{name}.*"))), None) if ART.exists() else None


def pillow():
    try:
        import PIL
    except ImportError:
        sys.exit("art/ has a picture, and Python's Pillow is not there: python3 -m pip install pillow (or take the picture away)")
    return PIL


def colour(rgb):
    """the GPU's, never the clear one's 0"""
    r, g, b = (min(31, (one * 31 + 127) // 255) for one in rgb)
    return r | g << 5 | b << 10 or 0x8000


def pens(images, alphas):
    """a palette for them all, and each one's numbers: 0 is clear"""
    from PIL import Image
    solid = [pixel for image, alpha in zip(images, alphas) for pixel, a in zip(image.get_flattened_data(), alpha) if a]
    strip = Image.new("RGB", (len(solid), 1))
    strip.putdata(solid)
    made = strip.quantize(COLOURS, method=Image.Quantize.MEDIANCUT, kmeans=4)
    palette = made.getpalette()[:3 * COLOURS]
    palette = [tuple(palette[i:i + 3]) for i in range(0, len(palette), 3)]
    numbers = iter(made.get_flattened_data())
    return [0] + [colour(one) for one in palette], [[next(numbers) + 1 if a else 0 for a in alpha] for alpha in alphas]


def packed(numbers):
    return bytes(numbers[i] | numbers[i + 1] << 4 for i in range(0, len(numbers), 2))


def changes(before, after):
    out, at = bytearray(), 0
    while True:
        same = at
        while same < len(after) and after[same] == before[same]:
            same += 1
        if same == len(after):
            return bytes(out) + b"\0\0"
        end = same
        while end < len(after) and after[end:end + 2] != before[end:end + 2]:    # (one byte alone the same is not worth a run)
            end += 1
        end = min(end, len(after))
        while same - at > 255:
            out += b"\xff\0"
            at += 255
        out += bytes((same - at,))
        first = True
        while end - same > 255:
            out += bytes((255,)) + after[same:same + 255] + b"\0"
            same += 255
        out += bytes((end - same,)) + after[same:end]
        at = end


def loading(path):
    pillow()
    from PIL import Image, ImageChops, ImageDraw
    opened, frames, fields = Image.open(path), [], []
    for number in range(opened.n_frames):
        opened.seek(number)
        frame = opened.convert("RGB")
        ground = frame.getpixel((0, 0))
        for x in range(0, frame.width, 16):
            for y in (0, frame.height - 1):
                if frame.getpixel((x, y)) == ground:
                    ImageDraw.floodfill(frame, (x, y), CLEAR, thresh=12)
        frames.append(frame)
        fields.append(max(1, round(opened.info.get("duration", 60) * 60 / 1000)))
    boxes = [ImageChops.difference(frame, Image.new("RGB", frame.size, CLEAR)).getbbox() for frame in frames]
    box = [min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes), max(b[3] for b in boxes)]
    scale = max((box[2] - box[0]) / WIDTH, (box[3] - box[1]) / HEIGHT)
    left, top = (box[0] + box[2] - WIDTH * scale) / 2, (box[1] + box[3] - HEIGHT * scale) / 2
    images, alphas = [], []
    for frame in frames:
        mask = Image.new("L", frame.size, 255)
        mask.putdata([0 if pixel == CLEAR else 255 for pixel in frame.get_flattened_data()])
        dark = Image.composite(frame, Image.new("RGB", frame.size), mask)
        where = (left, top, left + WIDTH * scale, top + HEIGHT * scale)
        # (the pictures are black while it is seen: a border's pixel is mixed with black)
        images.append(dark.resize((WIDTH, HEIGHT), Image.Resampling.BOX, where))
        alphas.append([a >= 64 for a in mask.resize((WIDTH, HEIGHT), Image.Resampling.BOX, where).get_flattened_data()])
    palette, numbers = pens(images, alphas)
    whole = [packed(one) for one in numbers]
    first = changes(bytes(len(whole[0])), whole[0])
    return palette, fields, [first] + [changes(whole[i - 1], whole[i]) for i in range(1, len(whole))] + [changes(whole[-1], whole[0])], numbers


def icon(path):
    pillow()
    from PIL import Image
    image = Image.open(path).convert("RGBA")
    box = image.getchannel("A").point(lambda a: 255 if a > 127 else 0).getbbox()
    side = max(box[2] - box[0], box[3] - box[1])
    left, top = (box[0] + box[2] - side) / 2, (box[1] + box[3] - side) / 2
    ground = Image.new("RGBA", image.size)
    image = Image.composite(image, ground, image.getchannel("A").point(lambda a: 255 if a > 127 else 0))
    # (nearest: the picture is pixels already, enlarged)
    small = image.resize((16, 16), Image.Resampling.NEAREST, (max(0, left), max(0, top), min(image.width, left + side), min(image.height, top + side)))
    alpha = [a >= 128 for a in small.getchannel("A").get_flattened_data()]
    pixels = [colour(pixel) if a else 0 for pixel, a in zip(small.convert("RGB").get_flattened_data(), alpha)]
    # (few colours: the two nearest become the more frequent one until there are 15)
    apart = lambda one, other: sum(((one >> shift & 31) - (other >> shift & 31)) ** 2 for shift in (0, 5, 10))
    while len(kinds := sorted(set(pixels) - {0})) > COLOURS:
        one, other = min(((a, b) for i, a in enumerate(kinds) for b in kinds[i + 1:]), key=lambda pair: apart(*pair))
        if pixels.count(one) > pixels.count(other):
            one, other = other, one
        pixels = [other if pixel == one else pixel for pixel in pixels]
    return ([0] + kinds + [0] * COLOURS)[:COLOURS + 1], [([0] + kinds).index(pixel) for pixel in pixels]


def table(kind, name, numbers):
    return f"alignas(4) const {kind} {name}[] = {{{', '.join(map(str, numbers))}}};\n"


def make(out):
    """(again only when the pictures or this program are newer: the animation takes 10 seconds)"""
    pictures = [path for name in ("loading", "card_icon") if (path := picture(name))]
    said = " ".join(f"{path.name} {path.stat().st_size} {path.stat().st_mtime_ns}" for path in [*pictures, Path(__file__)])
    stamp = out.with_suffix(".stamp")
    if out.exists() and stamp.exists() and stamp.read_text() == said:
        return
    text = "/* made by tools/ps1/pack/art.py */\n"
    if path := picture("loading"):
        palette, fields, frames, _ = loading(path)
        starts = [0]
        for frame in frames:
            starts.append(starts[-1] + len(frame))
        text += f"#define ART_LOADING\nconstexpr uint32_t kLoadingWidth = {WIDTH}, kLoadingHeight = {HEIGHT}, kLoadingFrames = {len(fields)};\n"
        text += table("uint16_t", "s_loadingColours", palette) + table("uint8_t", "s_loadingFields", fields)
        text += table("uint16_t", "s_loadingStarts", starts) + table("uint8_t", "s_loading", b"".join(frames))
    if path := picture("card_icon"):
        palette, numbers = icon(path)
        text += "#define ART_ICON\n" + table("uint16_t", "s_iconColours", palette) + table("uint8_t", "s_icon", packed(numbers))
    if not out.exists() or out.read_text() != text:
        out.write_text(text)
    stamp.write_text(said)


if __name__ == "__main__":
    make(Path(sys.argv[1]))
