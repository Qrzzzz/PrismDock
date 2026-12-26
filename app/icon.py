"""Convert the Liquid Composer export into a Windows icon (requires Pillow)."""
from pathlib import Path

from PIL import Image

app = Path(__file__).parent
sizes = (16, 20, 24, 28, 32, 40, 48, 64, 96, 128, 256)
with Image.open(app / "PrismDock.png") as source:
    source.convert("RGBA").save(app / "prism.ico", sizes=[(n, n) for n in sizes])
