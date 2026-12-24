import hashlib
import json
import random
import shutil
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent
RAW = ROOT / "data" / "raw" / "hagrid-sample-30k-384p"
OUT = ROOT / "data" / "gestures"
CLASSES = ["palm", "fist", "like", "peace"]
NEGATIVE_CLASSES = ["call", "rock", "ok"]
NEGATIVES_PER_CLASS = 150
VAL_SHARE = 0.15
SEED = 7


def to_yolo(box):
    x, y, w, h = box
    return x + w / 2, y + h / 2, w, h


def is_val(user_id):
    digest = hashlib.sha1(user_id.encode()).digest()
    return digest[0] / 255.0 < VAL_SHARE


def write_sample(split, name, image, labels):
    image.save(OUT / "images" / split / f"{name}.jpg", quality=92)
    lines = [f"{c} {x:.6f} {y:.6f} {w:.6f} {h:.6f}" for c, x, y, w, h in labels]
    (OUT / "labels" / split / f"{name}.txt").write_text("\n".join(lines) + ("\n" if lines else ""))


def zoom_crop(image, box, rng):
    width, height = image.size
    x, y, w, h = box
    hand = max(w * width, h * height)
    fill = rng.uniform(0.15, 0.5)
    side = min(max(hand / fill, 64.0), float(min(width, height)))
    cx = (x + w / 2) * width + rng.uniform(-0.25, 0.25) * side
    cy = (y + h / 2) * height + rng.uniform(-0.25, 0.25) * side
    left = min(max(cx - side / 2, 0.0), width - side)
    top = min(max(cy - side / 2, 0.0), height - side)
    crop = image.crop((round(left), round(top), round(left + side), round(top + side)))
    return crop, (left, top, side)


def boxes_in_crop(boxes, image_size, crop_box):
    width, height = image_size
    left, top, side = crop_box
    kept = []
    for cls, (x, y, w, h) in boxes:
        x0 = max(x * width, left)
        y0 = max(y * height, top)
        x1 = min((x + w) * width, left + side)
        y1 = min((y + h) * height, top + side)
        if x1 - x0 < 0.6 * w * width or y1 - y0 < 0.6 * h * height:
            continue
        kept.append((cls, (x0 - left) / side, (y0 - top) / side, (x1 - x0) / side, (y1 - y0) / side))
    return kept


def main():
    rng = random.Random(SEED)
    if OUT.exists():
        shutil.rmtree(OUT)
    for split in ("train", "val"):
        (OUT / "images" / split).mkdir(parents=True)
        (OUT / "labels" / split).mkdir(parents=True)

    annotations = {}
    for path in (RAW / "ann_train_val").glob("*.json"):
        annotations.update(json.loads(path.read_text()))

    counts = {}
    for folder in CLASSES + NEGATIVE_CLASSES:
        files = sorted((RAW / "hagrid_30k" / f"train_val_{folder}").glob("*.jpg"))
        if folder in NEGATIVE_CLASSES:
            rng.shuffle(files)
            files = files[:NEGATIVES_PER_CLASS]
        for file in files:
            entry = annotations.get(file.stem)
            if entry is None:
                continue
            split = "val" if is_val(entry["user_id"]) else "train"
            boxes = [
                (CLASSES.index(label), box)
                for label, box in zip(entry["labels"], entry["bboxes"])
                if label in CLASSES
            ]
            image = Image.open(file).convert("RGB")
            labels = [(c, *to_yolo(b)) for c, b in boxes]
            write_sample(split, file.stem, image, labels)
            counts[(split, folder)] = counts.get((split, folder), 0) + 1
            if boxes and folder in CLASSES:
                crop, crop_box = zoom_crop(image, boxes[0][1], rng)
                cropped = boxes_in_crop(boxes, image.size, crop_box)
                if cropped:
                    labels = [(c, x + w / 2, y + h / 2, w, h) for c, x, y, w, h in cropped]
                    write_sample(split, f"{file.stem}_z", crop, labels)
                    counts[(split, folder + "_zoom")] = counts.get((split, folder + "_zoom"), 0) + 1

    (OUT / "data.yaml").write_text(
        f"path: {OUT}\ntrain: images/train\nval: images/val\nnames:\n"
        + "".join(f"  {i}: {name}\n" for i, name in enumerate(CLASSES))
    )
    for key in sorted(counts):
        print(*key, counts[key])


if __name__ == "__main__":
    main()
