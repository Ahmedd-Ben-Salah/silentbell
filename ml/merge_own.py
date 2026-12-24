import random
import shutil
import sys
from pathlib import Path

from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parent
OWN = ROOT / "data" / "own"
BASE = ROOT / "data" / "gestures"
OUT = ROOT / "data" / "gestures_own"
TEST = ROOT / "data" / "own_test"
CLASSES = ["palm", "fist", "like", "peace"]
REPEAT = 8
HOLDOUT = 0.25

MANUAL = {
    5: (0.05, 0.18, 0.75, 0.68),
    18: (0.08, 0.03, 0.98, 0.85),
    22: (0.23, 0.43, 0.60, 0.66),
    23: (0.33, 0.40, 0.58, 0.60),
    29: (0.42, 0.45, 0.65, 0.73),
    30: (0.38, 0.40, 0.66, 0.72),
    49: (0.43, 0.68, 0.70, 0.93),
    52: (0.55, 0.43, 0.68, 0.50),
    54: (0.48, 0.50, 0.59, 0.61),
}
DROP = {64, 65, 66}


def load_rows(path):
    rows = []
    for line in path.read_text().splitlines():
        idx, name, gesture, box, _ = line.split("\t")
        rows.append((int(idx), name, gesture, [float(v) for v in box.split()] if box else None))
    return rows


def main():
    rows = load_rows(Path(sys.argv[1]))
    rng = random.Random(11)
    if OUT.exists():
        shutil.rmtree(OUT)
    if TEST.exists():
        shutil.rmtree(TEST)
    for split in ("train", "val"):
        (OUT / "images" / split).mkdir(parents=True)
        (OUT / "labels" / split).mkdir(parents=True)
        for src in (BASE / "images" / split).iterdir():
            (OUT / "images" / split / src.name).symlink_to(src)
        for src in (BASE / "labels" / split).iterdir():
            (OUT / "labels" / split / src.name).symlink_to(src)

    by_gesture = {}
    for row in rows:
        if row[0] in DROP:
            continue
        by_gesture.setdefault(row[2], []).append(row)

    counts = {}
    for gesture, items in by_gesture.items():
        rng.shuffle(items)
        n_test = max(1, round(len(items) * HOLDOUT))
        for k, (idx, name, _, box) in enumerate(items):
            if idx in MANUAL:
                x0, y0, x1, y1 = MANUAL[idx]
                box = [(x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y1 - y0]
            image = ImageOps.exif_transpose(Image.open(OWN / gesture / name)).convert("RGB")
            image.thumbnail((640, 640))
            label = "" if gesture == "negative" else f"{CLASSES.index(gesture)} {' '.join(f'{v:.6f}' for v in box)}\n"
            if k < n_test:
                (TEST / gesture).mkdir(parents=True, exist_ok=True)
                image.save(TEST / gesture / name, quality=92)
                counts[(gesture, "test")] = counts.get((gesture, "test"), 0) + 1
                continue
            stem = f"own_{Path(name).stem}"
            image.save(OUT / "images" / "train" / f"{stem}.jpg", quality=92)
            (OUT / "labels" / "train" / f"{stem}.txt").write_text(label)
            for r in range(1, REPEAT):
                (OUT / "images" / "train" / f"{stem}_r{r}.jpg").symlink_to(OUT / "images" / "train" / f"{stem}.jpg")
                (OUT / "labels" / "train" / f"{stem}_r{r}.txt").write_text(label)
            counts[(gesture, "train")] = counts.get((gesture, "train"), 0) + 1

    (OUT / "data.yaml").write_text(
        f"path: {OUT}\ntrain: images/train\nval: images/val\nnames:\n"
        + "".join(f"  {i}: {name}\n" for i, name in enumerate(CLASSES))
    )
    for key in sorted(counts):
        print(*key, counts[key])


if __name__ == "__main__":
    main()
