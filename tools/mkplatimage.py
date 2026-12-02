# The platform image (Platforms/_images/traders.bin), the picture the Pocket
# shows for Traders in its list of platforms: the TRADERS logo from the
# game's main menu, enlarged 3x with square pixels on the menu panel's grey.
# The input is either a 320x200 frame of the main menu (the logo is cut out
# of it), or the finished 521x165 picture, dist/art/platform.png, which is
# what `make package-core` uses. (From the SkyRoads core's tool.)
#
# Analogue's format: 521x165, stored rotated 90 degrees counter-clockwise
# (165 pixels a row, 521 rows), 16 bits a pixel, the brightness in the first
# byte and 0 in the second (as in the Pocket's own images), no header.
#   python3 tools/mkplatimage.py MAINMENU.PNG OUT.bin [PREVIEW.PNG]
import sys
from PIL import Image, ImageOps

W, H = 521, 165
LOGO = (75, 9, 247, 39)     # the logo with its outline and shadow, in the main menu
SCALE = 3                   # 172x30 -> 516x90: whole pixels, and it fits

src = ImageOps.grayscale(Image.open(sys.argv[1]).convert("RGB"))
if src.size == (W, H):                      # already the finished picture
    im = src
else:
    logo = src.crop(LOGO)
    hist = logo.histogram()
    panel = max(range(128, 256), key=lambda v: hist[v])     # the panel's grey, the logo's background
    logo = logo.resize((logo.width * SCALE, logo.height * SCALE), Image.NEAREST)
    assert logo.width <= W and logo.height <= H
    im = Image.new("L", (W, H), panel)
    im.paste(logo, ((W - logo.width) // 2, (H - logo.height) // 2))
if len(sys.argv) > 3:
    im.save(sys.argv[3])
rot = im.rotate(90, expand=True)            # counter-clockwise: 165x521
out = bytearray()
for v in rot.tobytes():
    out += bytes((v, 0))
assert len(out) == W * H * 2
open(sys.argv[2], "wb").write(out)
