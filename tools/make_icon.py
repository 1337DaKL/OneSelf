"""Generate OneSelf app icon: rounded-square gradient tile, ring of 4 module
segments around a central 'self' dot. Writes multi-size .ico + preview PNG."""
import sys
from PIL import Image, ImageDraw, ImageFilter

S = 1024  # supersample canvas

def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

def tile(size, radius_frac=0.22):
    top, bottom = (40, 44, 120), (12, 140, 160)  # indigo -> teal
    grad = Image.new("RGB", (size, size))
    d = ImageDraw.Draw(grad)
    for y in range(size):
        d.line([(0, y), (size, y)], fill=lerp(top, bottom, y / (size - 1)))
    # soft diagonal highlight
    hl = Image.new("L", (size, size), 0)
    ImageDraw.Draw(hl).ellipse([-size * 0.4, -size * 0.7, size * 1.0, size * 0.55], fill=38)
    hl = hl.filter(ImageFilter.GaussianBlur(size * 0.06))
    grad = Image.composite(Image.new("RGB", (size, size), (255, 255, 255)), grad, hl)
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, size - 1, size - 1], radius=int(size * radius_frac), fill=255)
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    out.paste(grad, (0, 0), mask)
    return out

SEG_COLORS = [(66, 165, 245), (102, 187, 106), (255, 167, 38), (171, 120, 255)]  # plan, finance, study, notes

def render_full(size):
    img = tile(S)
    d = ImageDraw.Draw(img)
    c = S / 2
    r_out, width = S * 0.34, int(S * 0.115)
    box = [c - r_out, c - r_out, c + r_out, c + r_out]
    gap = 9  # degrees
    for i, col in enumerate(SEG_COLORS):
        start = -90 + i * 90 + gap / 2
        d.arc(box, start, start + 90 - gap, fill=col + (255,), width=width)
    # round caps
    import math
    rm = r_out - width / 2
    for i, col in enumerate(SEG_COLORS):
        for ang in (-90 + i * 90 + gap / 2, -90 + (i + 1) * 90 - gap / 2):
            x, y = c + rm * math.cos(math.radians(ang)), c + rm * math.sin(math.radians(ang))
            d.ellipse([x - width / 2, y - width / 2, x + width / 2, y + width / 2], fill=col + (255,))
    # central self dot with subtle shadow
    rd = S * 0.115
    sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([c - rd, c - rd + S * 0.012, c + rd, c + rd + S * 0.012], fill=(0, 0, 0, 90))
    sh = sh.filter(ImageFilter.GaussianBlur(S * 0.012))
    img = Image.alpha_composite(img, sh)
    ImageDraw.Draw(img).ellipse([c - rd, c - rd, c + rd, c + rd], fill=(255, 255, 255, 255))
    return img.resize((size, size), Image.LANCZOS)

def render_small(size):
    """16/24 px: no gaps, thick white ring + dot for legibility."""
    img = tile(S, radius_frac=0.18)
    d = ImageDraw.Draw(img)
    c = S / 2
    r_out, width = S * 0.36, int(S * 0.15)
    d.ellipse([c - r_out, c - r_out, c + r_out, c + r_out], outline=(255, 255, 255, 255), width=width)
    rd = S * 0.11
    d.ellipse([c - rd, c - rd, c + rd, c + rd], fill=(255, 196, 64, 255))
    return img.resize((size, size), Image.LANCZOS)

def main(ico_path, preview_path):
    sizes = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
    frames = [render_small(s) if s <= 24 else render_full(s) for s in sizes]
    big = frames[-1]
    big.save(ico_path, format="ICO", sizes=[(s, s) for s in sizes], append_images=frames[:-1])
    # preview strip
    strip = Image.new("RGBA", (sum(sizes) + 10 * len(sizes) + 10, 276), (245, 245, 245, 255))
    x = 10
    for f in frames:
        strip.alpha_composite(f, (x, 10))
        x += f.width + 10
    strip.save(preview_path)

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
