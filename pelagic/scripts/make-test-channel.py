#!/usr/bin/env python3
"""Transforma uma copia do Pelagic.app em "Pelagic Test.app": icone/imagens e cores em VERMELHO,
nome "Pelagic Test". Uso: make-test-channel.py <bundle.app>. So mexe na copia indicada."""
import os, re, sys, subprocess, tempfile, shutil
import numpy as np
from PIL import Image, ImageDraw, ImageFont

app = sys.argv[1]
res = os.path.join(app, 'Contents', 'Resources')

# 1) cores hexadecimais (mesmos papeis da paleta, em vermelho)
MAP = {'5BE6D6': 'FF6A5C', '0F9BB0': 'D13B30', '0B7F92': 'A82A21', '04141D': '1D0708', '0B3B4D': '4D120B', '0A222E': '2E1010',
       '143C4B': '4B1A14', '9FD9D3': 'D9A39F', '84B4BA': 'BA8884', 'F2FFFD': 'FFF2F0'}
rx = re.compile('|'.join(MAP), re.I)
def sub(m): return MAP[m.group(0).upper()]
n_text = 0
for sub_dir in ('web', 'pelagic', 'images', 'tooltip'):
    for root, _, files in os.walk(os.path.join(res, sub_dir)):
        for f in files:
            if not f.lower().endswith(('.css', '.js', '.html', '.svg')): continue
            p = os.path.join(root, f)
            try: t = open(p, encoding='utf-8').read()
            except Exception: continue
            t2 = rx.sub(lambda m: sub(m), t)
            if t2 != t: open(p, 'w', encoding='utf-8').write(t2); n_text += 1

# 2) imagens (rotaciona o matiz: ciano/azul -> vermelho)
SHIFT = 170 / 360.0
def hue_shift(img):
    a = np.asarray(img.convert('RGBA')).astype(np.float32) / 255
    hsv = np.asarray(Image.fromarray((a[..., :3] * 255).astype(np.uint8)).convert('HSV')).astype(np.float32)
    hsv[..., 0] = (hsv[..., 0] + SHIFT * 255) % 255
    rgb = np.asarray(Image.fromarray(hsv.astype(np.uint8), 'HSV').convert('RGB'))
    out = np.dstack([rgb, (a[..., 3] * 255).astype(np.uint8)])
    return Image.fromarray(out, 'RGBA')
def stamp(img):
    img = img.copy(); w, h = img.size
    d = ImageDraw.Draw(img); bh = int(h * .2)
    d.rounded_rectangle((int(w * .12), h - bh - int(h * .08), int(w * .88), h - int(h * .08)), radius=int(h * .05), fill=(255, 255, 255, 235))
    try: font = ImageFont.truetype('/System/Library/Fonts/Helvetica.ttc', int(bh * .78), index=1)
    except Exception: font = ImageFont.load_default()
    d.text((w // 2, h - int(h * .08) - bh // 2), 'TESTE', fill=(200, 30, 30, 255), font=font, anchor='mm')
    return img
n_img = 0
for root, _, files in os.walk(os.path.join(res, 'images')):
    for f in files:
        if f.lower().startswith('pelagic') and f.lower().endswith('.png'):
            p = os.path.join(root, f); hue_shift(Image.open(p)).save(p); n_img += 1
for root, _, files in os.walk(os.path.join(res, 'pelagic')):
    for f in files:
        if f.lower().endswith('.png'):
            p = os.path.join(root, f); hue_shift(Image.open(p)).save(p); n_img += 1

# 3) icone do app (Icon.icns): converte, rotaciona, carimba "TESTE", reempacota
icns = os.path.join(res, 'Icon.icns')
tmp = tempfile.mkdtemp()
try:
    iconset = os.path.join(tmp, 'x.iconset')
    subprocess.run(['iconutil', '-c', 'iconset', icns, '-o', iconset], check=True, capture_output=True)
    for f in os.listdir(iconset):
        p = os.path.join(iconset, f); im = hue_shift(Image.open(p))
        if im.size[0] >= 128: im = stamp(im)
        im.save(p)
    subprocess.run(['iconutil', '-c', 'icns', iconset, '-o', icns], check=True, capture_output=True)
finally:
    shutil.rmtree(tmp, ignore_errors=True)
for extra in ('OrcaSlicer.icns',):
    pass

# 4) nome do app
plist = os.path.join(app, 'Contents', 'Info.plist')
for k in ('CFBundleName', 'CFBundleDisplayName'):
    subprocess.run(['/usr/libexec/PlistBuddy', '-c', 'Set :%s Pelagic Test' % k, plist], capture_output=True)
    if subprocess.run(['/usr/libexec/PlistBuddy', '-c', 'Print :%s' % k, plist], capture_output=True).returncode != 0:
        subprocess.run(['/usr/libexec/PlistBuddy', '-c', 'Add :%s string Pelagic Test' % k, plist], capture_output=True)
print('canal de teste: %d arquivos de texto, %d imagens, icone e nome atualizados' % (n_text, n_img))
