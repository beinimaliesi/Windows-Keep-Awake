#!/usr/bin/env python3
"""生成 Keep Awake 的 Windows 多尺寸图标。

用法：
    uv run --with pillow --python 3.12 tools/generate_icon.py
    uv run --with pillow --python 3.12 tools/generate_icon.py --preview-dir agent-work

输出：
    assets/app.ico                 16~256 多尺寸图标（<=128 使用 BMP+AND 掩码，256 使用 PNG）
"""

from __future__ import annotations

import argparse
import io
import struct
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZES = (16, 20, 24, 28, 32, 40, 48, 56, 64, 128, 256)

# 暖琥珀色系
BG_TOP = (255, 201, 120)
BG_BOTTOM = (217, 123, 43)
CUP = (255, 255, 255, 255)
COFFEE = (43, 26, 16, 255)
STEAM_ALPHA = 200


def gradient(size: int, top: tuple[int, int, int], bottom: tuple[int, int, int]) -> Image.Image:
    image = Image.new("RGBA", (size, size))
    draw = ImageDraw.Draw(image)
    for y in range(size):
        t = y / max(1, size - 1)
        t = t * t * (3.0 - 2.0 * t)
        color = tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3))
        draw.line([(0, y), (size, y)], fill=(*color, 255))
    return image


def over_masked(base: Image.Image, layer: Image.Image, mask: Image.Image) -> Image.Image:
    alpha = ImageChops.multiply(layer.getchannel("A"), mask)
    layer.putalpha(alpha)
    return Image.alpha_composite(base, layer)


def bezier(
    p0: tuple[float, float],
    p1: tuple[float, float],
    p2: tuple[float, float],
    p3: tuple[float, float],
    canvas: int,
    steps: int = 32,
) -> list[tuple[float, float]]:
    points: list[tuple[float, float]] = []
    for i in range(steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = mt**3 * p0[0] + 3 * mt * mt * t * p1[0] + 3 * mt * t * t * p2[0] + t**3 * p3[0]
        y = mt**3 * p0[1] + 3 * mt * mt * t * p1[1] + 3 * mt * t * t * p2[1] + t**3 * p3[1]
        points.append((x * canvas, y * canvas))
    return points


def render_icon(size: int) -> Image.Image:
    """以归一化坐标绘制暖琥珀咖啡杯，按尺寸做 4x/8x 超采样后缩小。"""
    supersample = 8 if size <= 32 else 4
    canvas = size * supersample
    small = size <= 24
    detailed = size >= 48

    mask = Image.new("L", (canvas, canvas), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        [0.055 * canvas, 0.055 * canvas, 0.945 * canvas, 0.945 * canvas],
        radius=0.21 * canvas,
        fill=255,
    )

    image = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
    image.paste(gradient(canvas, BG_TOP, BG_BOTTOM), (0, 0), mask)

    # 左上柔和高光
    layer = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
    ImageDraw.Draw(layer).ellipse(
        [-0.35 * canvas, -0.55 * canvas, 0.95 * canvas, 0.60 * canvas],
        fill=(255, 255, 255, 34),
    )
    layer = layer.filter(ImageFilter.GaussianBlur(canvas * 0.09))
    image = over_masked(image, layer, mask)

    # 杯下柔影
    layer = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
    ImageDraw.Draw(layer).ellipse(
        [0.275 * canvas, 0.700 * canvas, 0.725 * canvas, 0.760 * canvas],
        fill=(20, 10, 5, 70),
    )
    layer = layer.filter(ImageFilter.GaussianBlur(canvas * 0.018))
    image = over_masked(image, layer, mask)

    draw = ImageDraw.Draw(image, "RGBA")

    # 杯柄（先画，杯身覆盖左侧）
    handle_width = 0.056 if small else 0.050
    draw.ellipse(
        [0.610 * canvas, 0.458 * canvas, 0.815 * canvas, 0.663 * canvas],
        outline=CUP,
        width=max(1, int(handle_width * canvas)),
    )

    # 杯身
    draw.rounded_rectangle(
        [0.315 * canvas, 0.440 * canvas, 0.685 * canvas, 0.720 * canvas],
        radius=0.060 * canvas,
        fill=CUP,
    )

    # 杯沿与咖啡液面
    draw.ellipse([0.295 * canvas, 0.360 * canvas, 0.705 * canvas, 0.490 * canvas], fill=CUP)
    draw.ellipse([0.335 * canvas, 0.390 * canvas, 0.665 * canvas, 0.458 * canvas], fill=COFFEE)

    # 蒸汽
    if detailed:
        layer = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
        steam = ImageDraw.Draw(layer)
        width = max(1, int(0.027 * canvas))
        cap = 0.013 * canvas
        color = (*CUP[:3], STEAM_ALPHA)
        for p0, p1, p2, p3 in (
            ((0.430, 0.330), (0.385, 0.278), (0.475, 0.242), (0.428, 0.176)),
            ((0.570, 0.330), (0.525, 0.278), (0.615, 0.242), (0.568, 0.176)),
        ):
            points = bezier(p0, p1, p2, p3, canvas)
            steam.line(points, fill=color, width=width, joint="curve")
            for x, y in (points[0], points[-1]):
                steam.ellipse([x - cap / 2, y - cap / 2, x + cap / 2, y + cap / 2], fill=color)
        image = over_masked(image, layer, mask)

    return image.resize((size, size), Image.Resampling.LANCZOS)


def bmp_entry(image: Image.Image) -> bytes:
    """写入 ICO 使用的 32 位 BMP（DIB）条目，附带 1bpp AND 掩码。"""
    width, height = image.size
    pixels = image.load()
    xor_rows = []
    for y in range(height - 1, -1, -1):
        row = bytearray()
        for x in range(width):
            r, g, b, a = pixels[x, y]
            row += bytes((b, g, r, a))
        xor_rows.append(bytes(row))
    xor_size = width * 4 * height

    mask_row_bytes = ((width + 31) // 32) * 4
    mask_rows = []
    for y in range(height - 1, -1, -1):
        bits = bytearray(mask_row_bytes)
        for x in range(width):
            if pixels[x, y][3] == 0:
                bits[x >> 3] |= 0x80 >> (x & 7)
        mask_rows.append(bytes(bits))
    mask = b"".join(mask_rows)

    header = struct.pack(
        "<IiiHHIIiiII",
        40,
        width,
        height * 2,
        1,
        32,
        0,
        xor_size + len(mask),
        0,
        0,
        0,
        0,
    )
    return header + b"".join(xor_rows) + mask


def png_entry(image: Image.Image) -> bytes:
    buffer = io.BytesIO()
    image.save(buffer, format="PNG", optimize=True)
    return buffer.getvalue()


def write_ico(images: dict[int, Image.Image], path: Path) -> None:
    entries: list[tuple[int, bytes]] = []
    for size in SIZES:
        image = images[size]
        data = png_entry(image) if size >= 256 else bmp_entry(image)
        entries.append((size, data))

    offset = 6 + 16 * len(entries)
    output = bytearray(struct.pack("<HHH", 0, 1, len(entries)))
    for size, data in entries:
        dimension = 0 if size >= 256 else size
        output += struct.pack(
            "<BBBBHHII", dimension, dimension, 0, 0, 1, 32, len(data), offset
        )
        offset += len(data)
    for _, data in entries:
        output += data

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(output)


def make_previews(images: dict[int, Image.Image], out_dir: Path) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)

    sheet = Image.new("RGB", (720, 330), (243, 243, 243))
    draw = ImageDraw.Draw(sheet)
    draw.rectangle([360, 0, 720, 330], fill=(27, 27, 27))
    draw.text((52, 10), "Light", fill=(70, 70, 70))
    draw.text((412, 10), "Dark", fill=(210, 210, 210))
    sheet.paste(images[256], (52, 36), images[256])
    sheet.paste(images[256], (412, 36), images[256])
    sheet.save(out_dir / "icon-preview-256.png")

    zoom = 5
    sizes = (16, 24, 32, 48)
    gap = 14
    width = sum(size * zoom for size in sizes) + gap * (len(sizes) - 1) + 40
    row_height = max(size * zoom for size in sizes) + 46
    zoom_sheet = Image.new("RGB", (width, row_height * 2), (243, 243, 243))
    zoom_draw = ImageDraw.Draw(zoom_sheet)
    zoom_draw.rectangle([0, row_height, width, row_height * 2], fill=(27, 27, 27))

    for row, background in ((0, "light"), (1, "dark")):
        x = 20
        y = row * row_height + 34
        label_color = (70, 70, 70) if background == "light" else (210, 210, 210)
        for size in sizes:
            scaled = images[size].resize((size * zoom, size * zoom), Image.Resampling.NEAREST)
            zoom_draw.text((x, row * row_height + 10), f"{size}px ({zoom}x)", fill=label_color)
            zoom_sheet.paste(scaled, (x, y), scaled)
            x += size * zoom + gap
    zoom_sheet.save(out_dir / "icon-preview-zoom.png")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="assets/app.ico")
    parser.add_argument("--preview-dir", default=None)
    args = parser.parse_args()

    images = {size: render_icon(size) for size in SIZES}
    output = Path(args.output)
    write_ico(images, output)
    print(f"wrote {output} ({output.stat().st_size} bytes)")

    if args.preview_dir:
        make_previews(images, Path(args.preview_dir))
        print(f"wrote previews to {args.preview_dir}")


if __name__ == "__main__":
    main()
