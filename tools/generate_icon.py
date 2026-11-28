"""Create the Windows ICO and README image from the project-owned source PNG.

Run after replacing src/windows/assets/icon.png. Pillow is only needed when
regenerating these checked-in assets, never to build or run Evihcra.
"""
from pathlib import Path
import hashlib
import json
from PIL import Image, ImageOps


def main():
    root = Path(__file__).resolve().parents[1]
    source = root / "src/windows/assets/icon.png"
    destination = source.with_suffix(".ico")
    preview = root / "docs/images/icon.png"
    sizes = [(n, n) for n in (16, 20, 24, 32, 40, 48, 64, 128, 256)]
    with Image.open(source) as image:
        original_size = image.size
        artwork = image.convert("RGBA")
        # Preserve every edge and the original proportions; only add transparent
        # margins if a future source image is not square.
        square = max(artwork.size)
        canvas = Image.new("RGBA", (square, square), (0, 0, 0, 0))
        canvas.alpha_composite(artwork, ((square-artwork.width)//2, (square-artwork.height)//2))
        canvas.save(destination, format="ICO", sizes=sizes)
        preview.parent.mkdir(parents=True, exist_ok=True)
        ImageOps.contain(canvas, (256, 256), Image.Resampling.LANCZOS).save(preview, optimize=True)
    with Image.open(destination) as icon:
        assert set(icon.ico.sizes()) == set(sizes)
        for size in sizes:
            frame = icon.ico.getimage(size).convert("RGBA")
            assert frame.size == size and frame.getchannel("A").getextrema()[0] == 0
    outputs = [source, destination, preview]
    manifest = {"source_size": list(original_size), "icon_sizes": [s[0] for s in sizes],
                "files": {p.relative_to(root).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
                          for p in outputs}}
    (source.parent / "icon-manifest.json").write_text(json.dumps(manifest, indent=2)+"\n", encoding="utf-8")
    print(f"Generated {destination.name}: {len(sizes)} sizes; transparency preserved.")


if __name__ == "__main__":
    main()
