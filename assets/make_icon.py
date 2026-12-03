# 아이콘 만들기: 1024px로 그린 뒤 줄여서 .ico (16~256)로 저장해요.
import sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter

S = 1024
FONT = '/usr/share/fonts/opentype/noto/NotoSansCJK-Black.ttc'

def base(top, bottom):
    img = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    grad = Image.new('RGBA', (S, S))
    gd = ImageDraw.Draw(grad)
    for y in range(S):
        t = y / (S - 1)
        gd.line([(0, y), (S, y)], fill=tuple(int(top[i] * (1 - t) + bottom[i] * t) for i in range(3)) + (255,))
    mask = Image.new('L', (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([40, 40, S - 40, S - 40], radius=210, fill=255)
    img.paste(grad, (0, 0), mask)
    # 위쪽 살짝 밝게
    hl = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(hl).rounded_rectangle([40, 40, S - 40, S // 2], radius=210, fill=(255, 255, 255, 28))
    img = Image.alpha_composite(img, Image.composite(hl, Image.new('RGBA', (S, S), (0, 0, 0, 0)), mask))
    return img

def shadow(layer, offset=14, blur=18, alpha=70):
    a = layer.split()[3].point(lambda v: v * alpha // 255)
    sh = Image.new('RGBA', layer.size, (0, 0, 0, 0))
    sh.putalpha(a)
    sh = sh.filter(ImageFilter.GaussianBlur(blur))
    out = Image.new('RGBA', layer.size, (0, 0, 0, 0))
    out.paste(sh, (0, offset), sh)
    return Image.alpha_composite(out, layer)

def transfer():
    img = base((38, 179, 120), (14, 118, 80))
    fg = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(fg)
    # ₩ 글자
    font = ImageFont.truetype(FONT, 560)
    box = d.textbbox((0, 0), '₩', font=font)
    w, h = box[2] - box[0], box[3] - box[1]
    d.text(((S - w) / 2 - box[0], 150 - box[1]), '₩', font=font, fill='white')
    # 아래 보내기 화살표
    y = 790
    d.rounded_rectangle([250, y - 34, 690, y + 34], radius=34, fill='white')
    d.polygon([(660, y - 110), (800, y), (660, y + 110)], fill='white')
    return Image.alpha_composite(img, shadow(fg))

def delivery():
    img = base((66, 133, 244), (26, 82, 196))
    fg = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(fg)
    white = (255, 255, 255, 255)
    # 차체 + 지붕
    d.rounded_rectangle([150, 470, 874, 690], radius=90, fill=white)
    d.polygon([(290, 490), (385, 330), (655, 330), (775, 490)], fill=white)
    for cx, cy in ((400, 345), (640, 345)):
        d.ellipse([cx - 30, cy - 30, cx + 30, cy + 30], fill=white)
    d.rectangle([400, 315, 640, 345], fill=white)
    # 창문
    blue = (40, 98, 214, 255)
    d.polygon([(345, 475), (415, 370), (505, 370), (505, 475)], fill=blue)
    d.polygon([(535, 475), (535, 370), (635, 370), (715, 475)], fill=blue)
    # 바퀴
    for cx in (320, 704):
        d.ellipse([cx - 105, 610, cx + 105, 820], fill=(30, 41, 59, 255))
        d.ellipse([cx - 45, 670, cx + 45, 760], fill=(203, 213, 225, 255))
    img = Image.alpha_composite(img, shadow(fg))
    # 오른쪽 위 확인 배지
    badge = Image.new('RGBA', (S, S), (0, 0, 0, 0))
    b = ImageDraw.Draw(badge)
    cx, cy, r = 770, 250, 165
    b.ellipse([cx - r - 22, cy - r - 22, cx + r + 22, cy + r + 22], fill=white)
    b.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(22, 163, 74, 255))
    b.line([(cx - 80, cy + 5), (cx - 20, cy + 70), (cx + 90, cy - 60)], fill=white, width=58, joint='curve')
    return Image.alpha_composite(img, shadow(badge, 8, 12, 60))

def save(img, path):
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    img.save(path, format='ICO', sizes=[(s, s) for s in sizes])
    img.resize((256, 256), Image.LANCZOS).save(path.replace('.ico', '.png'))

which = sys.argv[1]
save(transfer() if which == 'transfer' else delivery(), sys.argv[2])
