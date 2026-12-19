#!/usr/bin/env python3
"""Summarise a Klamsy export zip: photos, boxes and how many of each class.

    python tools/dataset/summary.py annotations.zip
    python tools/dataset/summary.py annotations.zip --extract my-dataset

The zip is a YOLO and a COCO dataset at once: images/, labels/*.txt, data.yaml and
annotations.json (see docs/reference/export-format.md). --extract unpacks it so that
`yolo train data=my-dataset/data.yaml` or any COCO tool can read it. data.yaml gets the
folder's full path, so training works from any folder.
"""

import argparse
import json
import zipfile
from collections import Counter
from pathlib import Path


def summarise(archive):
    with zipfile.ZipFile(archive) as z:
        coco = json.loads(z.read("annotations.json"))
    names = {c["id"]: c["name"] for c in coco["categories"]}
    per_class = Counter(a["category_id"] for a in coco["annotations"])
    photos_with_boxes = len({a["image_id"] for a in coco["annotations"]})
    return len(coco["images"]), photos_with_boxes, names, per_class


def point_yaml_at(folder):
    """Give data.yaml the folder's full path: Ultralytics reads a relative path from the folder
    it runs in, not from the yaml's folder."""
    yaml = folder / "data.yaml"
    if not yaml.is_file():
        return
    lines = yaml.read_text(encoding="utf-8").splitlines()
    full = f"path: {folder.resolve().as_posix()}"
    lines = [full if line.startswith("path:") else line for line in lines]
    if full not in lines:
        lines.insert(0, full)
    yaml.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("zip", type=Path, help="the zip from Export annotations (YOLO + COCO)")
    parser.add_argument("--extract", type=Path, help="unpack the dataset into this folder")
    args = parser.parse_args(argv)

    photos, labelled, names, per_class = summarise(args.zip)
    print(f"{photos} photos, {labelled} with boxes, {sum(per_class.values())} boxes")
    width = max((len(n) for n in names.values()), default=0)
    for class_id, count in per_class.most_common():
        print(f"  {names.get(class_id, class_id):<{width}}  {count}")

    if args.extract:
        with zipfile.ZipFile(args.zip) as z:
            z.extractall(args.extract)
        point_yaml_at(args.extract)
        print(f"unpacked to {args.extract}/ (YOLO: data.yaml, COCO: annotations.json)")


if __name__ == "__main__":
    main()
