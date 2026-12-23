# SPDX-License-Identifier: Apache-2.0
# The pictures of the invented game "Lantern Harbor": flat poster art, drawn from shapes, so that the repository holds
# nothing from a real game. Run after a change:  uv run --no-project --with pillow samples/launcher/art/make_art.py
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

HERE = Path(__file__).resolve().parent
FONT = HERE.parents[2] / "third_party" / "archivo" / "archivo-black.ttf"
NIGHT, SEA, FOAM, ROCK = (16, 36, 58), (27, 74, 92), (86, 150, 150), (11, 22, 34)
CREAM, GOLD, CORAL, WHITE = (244, 234, 213), (255, 207, 92), (228, 87, 46), (255, 255, 255)


def title():
    w, h = 900, 1000
    img = Image.new("RGB", (w, h), NIGHT)
    d = ImageDraw.Draw(img)
    for i, shade in enumerate([(22, 48, 74), (29, 60, 88), (37, 73, 100)]):  # the sky towards the horizon
        d.rectangle([0, 380 + i * 80, w, 620], fill=shade)
    for x, y, r in [(90, 300, 4), (200, 250, 3), (330, 330, 3), (480, 240, 4), (610, 310, 3), (760, 260, 3),
                    (840, 380, 4), (140, 420, 3), (690, 450, 3)]:
        d.ellipse([x - r, y - r, x + r, y + r], fill=CREAM)
    d.ellipse([668, 290, 798, 420], fill=CREAM)
    d.ellipse([638, 276, 750, 388], fill=(22, 48, 74))  # the moon as a sickle
    d.polygon([(300, 470), (900, 360), (900, 540)], fill=(70, 100, 110))  # the beam
    d.polygon([(300, 470), (900, 410), (900, 490)], fill=(122, 143, 128))
    d.rectangle([0, 620, w, h], fill=SEA)
    for row, y in enumerate(range(660, 1000, 62)):
        for x in range(-60 + (row % 2) * 90, w, 180):
            d.arc([x, y, x + 90, y + 34], 200, 340, fill=FOAM, width=6)
    d.polygon([(40, 760), (130, 650), (240, 610), (360, 650), (440, 760)], fill=ROCK)
    d.polygon([(205, 620), (232, 470), (300, 470), (327, 620)], fill=CREAM)  # the tower
    d.polygon([(220, 535), (312, 535), (318, 575), (214, 575)], fill=CORAL)
    d.rectangle([228, 440, 304, 470], fill=GOLD)
    d.rectangle([220, 466, 312, 478], fill=ROCK)
    d.polygon([(224, 440), (266, 404), (308, 440)], fill=CORAL)
    d.polygon([(520, 780), (740, 780), (700, 830), (560, 830)], fill=ROCK)  # a boat
    d.rectangle([622, 640, 630, 780], fill=ROCK)
    d.polygon([(630, 648), (630, 764), (720, 764)], fill=CREAM)
    d.polygon([(616, 668), (616, 764), (548, 764)], fill=CORAL)
    d.ellipse([604, 744, 648, 788], fill=GOLD)  # its lantern
    img.save(HERE / "title.png", optimize=True)


def lettering():
    font = ImageFont.truetype(str(FONT), 130)
    img = Image.new("RGBA", (780, 300), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    for dy, text, color in [(0, "LANTERN", CREAM), (130, "HARBOR", GOLD)]:
        d.text((16, dy + 16), text, font=font, fill=(11, 22, 34, 255))
        d.text((8, dy + 8), text, font=font, fill=color + (255,))
    img.crop(img.getbbox()).save(HERE / "lettering.png", optimize=True)


def icon():
    s = 4
    img = Image.new("RGBA", (64 * s, 64 * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    def box(a, b, c, e):
        return [a * s, b * s, c * s, e * s]

    d.ellipse(box(2, 2, 62, 62), fill=(47, 125, 109))
    d.arc(box(22, 7, 42, 27), 180, 360, fill=CREAM, width=4 * s)
    d.rectangle(box(20, 17, 44, 23), fill=CREAM)
    d.rounded_rectangle(box(22, 23, 42, 47), radius=4 * s, fill=GOLD)
    d.ellipse(box(28, 29, 36, 43), fill=CORAL)
    d.rectangle(box(18, 47, 46, 53), fill=CREAM)
    img.resize((64, 64), Image.LANCZOS).save(HERE / "icon.png", optimize=True)


if __name__ == "__main__":
    title()
    lettering()
    icon()
