#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Append missing GB2312 Chinese 1-bit bitmap glyphs into WeatherClock font C files.
Preserves all existing hand-tuned glyphs verbatim and writes back in CP936 (GB2312).
"""

import os
import re
from PIL import Image, ImageDraw, ImageFont

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT_TTF = r"C:\Windows\Fonts\msyhbd.ttc"

UI_CHARS = (
    "三日预报今明后天系统状态网络已未连接信号名称地址传感温湿背光自动手动"
    "常亮息屏时钟运行内存空闲最低配置默认保存正在刷新等待更新离线未知页秒分小时"
)
WEATHER_CHARS = (
    "晴多云阴阵雷小中大雨暴雨夹雪冰雹雾霾沙尘风热冷少强特冻浮扬龙卷"
)
CITY_CHARS = (
    "福州市厦门泉漳宁德莆田南平龙岩三明广深杭苏锡常武长株潭成渝西安郑济青"
    "石家庄太原沈大哈长春兰银西宁乌鲁木齐呼和浩特昆明贵阳南宁海口拉萨港澳台"
    "珠东莞佛山温宁波嘉兴绍兴金华台州合肥芜湖赣南昌九江柳桂林绵阳洛阳烟台"
    "潍坊唐山保定包头汉都重庆岛津尔滨℃"
)

ALL_NEEDED = UI_CHARS + WEATHER_CHARS + CITY_CHARS

TARGETS = [
    ("app/font/font20_maple_bold.c", 20, 16, 115, UI_CHARS + WEATHER_CHARS + "℃"),
    ("app/font/font24_maple_bold.c", 24, 19, 115, ALL_NEEDED),
    ("app/font/font24_maple_semibold.c", 24, 19, 115, CITY_CHARS + "室内环境℃"),
]


def unique_chars(text: str):
    seen = set()
    out = []
    for ch in text:
        if ch.isspace() or ch in seen:
            continue
        # Ensure character is representable as 2-byte GB2312/CP936
        raw = ch.encode("cp936")
        if len(raw) != 2 or not (0xA1 <= raw[0] <= 0xF7):
            print(f"[SKIP] '{ch}' not in 0xA1..0xF7 GB2312 range: {raw.hex()}")
            continue
        seen.add(ch)
        out.append(ch)
    return out


def render_glyph(ch: str, size: int, pt: int, threshold: int) -> list[int]:
    font = ImageFont.truetype(FONT_TTF, pt)
    canvas = Image.new("L", (size * 2, size * 2), 0)
    draw = ImageDraw.Draw(canvas)
    draw.text((size // 2, size // 2), ch, fill=255, font=font)
    bbox = canvas.getbbox()

    out_img = Image.new("L", (size, size), 0)
    if bbox:
        crop = canvas.crop(bbox)
        cw, ch_h = crop.size
        # Keep 1px margin where possible so adjacent characters do not touch
        max_dim = size - 2
        if cw > max_dim or ch_h > max_dim:
            scale = min(max_dim / cw, max_dim / ch_h)
            crop = crop.resize(
                (max(1, int(round(cw * scale))), max(1, int(round(ch_h * scale)))),
                Image.Resampling.BILINEAR,
            )
            cw, ch_h = crop.size
        ox = (size - cw) // 2
        oy = (size - ch_h) // 2
        out_img.paste(crop, (ox, oy))

    bytes_per_row = (size + 7) // 8
    data = []
    px = out_img.load()
    for row in range(size):
        for b_idx in range(bytes_per_row):
            val = 0
            for bit in range(8):
                col = b_idx * 8 + bit
                if col < size and px[col, row] >= threshold:
                    val |= 1 << (7 - bit)
            data.append(val)
    return data


def format_entry(ch: str, data: list[int]) -> str:
    lines = [
        "    {",
        f'        .name = "{ch}",',
        "        .model = (const uint8_t[]) {",
    ]
    for i in range(0, len(data), 16):
        chunk = data[i : i + 16]
        lines.append("            " + ",".join(f"0x{b:02X}" for b in chunk) + ",")
    lines.append("        }")
    lines.append("    },")
    return "\n".join(lines) + "\n"


def update_font_file(rel_path: str, size: int, pt: int, threshold: int, chars_str: str):
    full_path = os.path.join(REPO_ROOT, rel_path)
    with open(full_path, "r", encoding="cp936") as f:
        content = f.read()

    existing = set(re.findall(r'\.name\s*=\s*"([^"]+)"', content))
    needed = unique_chars(chars_str)
    missing = [ch for ch in needed if ch not in existing]

    if not missing:
        print(f"[OK] {rel_path}: already has all {len(needed)} glyphs (total {len(existing)})")
        return

    marker_pattern = re.compile(r"(\r?\n[ \t]*\{\}[ \t]*\r?\n\};)")
    m = marker_pattern.search(content)
    if not m:
        raise RuntimeError(f"Could not find terminator '{{}}\\n}};' in {rel_path}")

    newline = "\r\n" if "\r\n" in content else "\n"
    additions = []
    for ch in missing:
        data = render_glyph(ch, size, pt, threshold)
        additions.append(format_entry(ch, data).replace("\n", newline))

    new_content = content[: m.start()] + newline + "".join(additions).rstrip(newline) + content[m.start() :]
    with open(full_path, "w", encoding="cp936", newline="") as f:
        f.write(new_content)

    print(
        f"[UPDATED] {rel_path}: +{len(missing)} glyphs (total {len(existing) + len(missing)}, "
        f"+{len(missing) * size * ((size + 7) // 8)} B)"
    )


def main():
    if not os.path.exists(FONT_TTF):
        raise FileNotFoundError(f"Font not found: {FONT_TTF}")
    for rel_path, size, pt, threshold, chars_str in TARGETS:
        update_font_file(rel_path, size, pt, threshold, chars_str)


if __name__ == "__main__":
    main()
