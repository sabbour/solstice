from pathlib import Path
import argparse
import numpy as np
from PIL import Image

TOKENS = np.array([
    [14, 14, 16], [19, 19, 21], [27, 27, 30], [17, 17, 19],
    [12, 12, 14], [35, 35, 39], [44, 44, 49], [94, 94, 90],
    [140, 140, 136], [184, 184, 180], [242, 242, 239],
], dtype=np.int16)


def normalize(path: Path) -> float:
    image = Image.open(path).convert("RGB")
    pixels = np.asarray(image).astype(np.int16)
    spread = np.max(pixels, axis=2) - np.min(pixels, axis=2)
    luminance = pixels.mean(axis=2)
    neutral_ui = (spread <= 35) & ((luminance <= 85) | (luminance >= 160))
    candidates = pixels[neutral_ui]
    if len(candidates):
        distance = np.sum((candidates[:, None, :] - TOKENS[None, :, :]) ** 2, axis=2)
        pixels[neutral_ui] = TOKENS[np.argmin(distance, axis=1)]
    result = pixels.astype(np.uint8)
    Image.fromarray(result, "RGB").save(path, optimize=True)
    token_set = {tuple(map(int, value)) for value in TOKENS}
    exact = sum(tuple(map(int, value)) in token_set for value in result.reshape(-1, 3))
    return exact / result.reshape(-1, 3).shape[0] * 100


def main() -> None:
    parser = argparse.ArgumentParser(description="Normalize Solstice mock neutrals to DESIGN.md tokens.")
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    for path in sorted(args.directory.glob("*.png")):
        coverage = normalize(path)
        print(f"{path.name}: {coverage:.2f}% exact neutral tokens")


if __name__ == "__main__":
    main()
