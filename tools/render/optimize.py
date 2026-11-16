#!/usr/bin/env python3
"""Allège les vues du véhicule produites par « node shoot.js <dir> --turntable ».

    optimize.py <dossier-source> <dossier-destination>

72 PNG en couleurs vraies pèsent environ 6 Mo ; réduits à une palette de 256
couleurs (transparence comprise), ils en pèsent moins de 2, sans différence
visible à la taille où la carte les affiche. Demande Pillow (pip install pillow).
"""
import glob
import os
import sys

from PIL import Image

src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)
total = 0
files = sorted(glob.glob(os.path.join(src, "navette-*.png")))
if len(files) != 72:
    sys.exit("72 vues attendues dans %s, %d trouvées" % (src, len(files)))
for f in files:
    im = Image.open(f).convert("RGBA")
    # FASTOCTREE est la seule méthode de Pillow qui garde le canal alpha.
    q = im.quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.FLOYDSTEINBERG)
    out = os.path.join(dst, os.path.basename(f))
    q.save(out, optimize=True)
    total += os.path.getsize(out)
print("%d vues, %.1f Mo" % (len(files), total / 1e6))
