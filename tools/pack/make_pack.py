#!/usr/bin/env python3
"""Turn an ONNX detection model into a Klamsy model pack (a folder and a zip).

    python tools/pack/make_pack.py best.onnx --format yolo11 --name "Garden birds"

Class names come from the model when it carries them (an Ultralytics export does, read with the
optional `onnx` package), else from --names: a text file with one name per line, in the
model's class order. The zip installs in the app with Settings -> Model packs -> Add a pack (.zip).
Every manifest key is described in docs/reference/pack-manifest.md.
"""

import argparse
import ast
import json
import re
import shutil
import sys
import zipfile
from pathlib import Path

FORMATS = ["yolov8", "yolov9", "yolo11", "yolo12", "yolo26", "yolov5", "yolov10", "final", "rtdetr", "rfdetr"]
ID_PATTERN = re.compile(r"^[A-Za-z0-9_-][A-Za-z0-9._-]{0,63}$")


def names_from_model(model):
    """Class names from an Ultralytics export's metadata, or None."""
    try:
        import onnx
    except ImportError:
        return None
    meta = {p.key: p.value for p in onnx.load(str(model), load_external_data=False).metadata_props}
    if "names" not in meta:
        return None
    names = ast.literal_eval(meta["names"])
    return {str(k): str(v) for k, v in names.items()}


def names_from_file(path):
    lines = [line.strip() for line in Path(path).read_text(encoding="utf-8").splitlines()]
    return {str(i): name for i, name in enumerate(line for line in lines if line)}


def default_id(text):
    slug = re.sub(r"[^A-Za-z0-9._-]+", "-", text).strip("-.").lower()
    slug = slug[:64]
    if not slug:
        print("note: the name has no Latin letters or digits; using the id my-pack (set --id)",
              file=sys.stderr)
    return slug or "my-pack"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("model", type=Path, help="the ONNX model")
    parser.add_argument("--format", default="yolov8", choices=FORMATS, help="the model family (default: yolov8)")
    parser.add_argument("--name", help="the pack's name in the app (default: the model file's name)")
    parser.add_argument("--id", help="the pack's id; keep it when you publish a new version")
    parser.add_argument("--names", type=Path, help="a text file with one class name per line")
    parser.add_argument("--confidence", type=float, default=0.5, help="the score a box needs (default: 0.5)")
    parser.add_argument("--background-last", action="store_true",
                        help="rfdetr fine-tuned on your classes: its last logit is 'background', not a class")
    parser.add_argument("--notice", help="a line shown under every photo while the pack is used")
    parser.add_argument("--out", type=Path, default=Path("."), help="where to write the folder and the zip")
    args = parser.parse_args(argv)

    if not args.model.is_file():
        parser.error(f"no such model: {args.model}")
    if not 0 < args.confidence <= 1:
        parser.error("--confidence must be above 0 and at most 1")
    name = args.name or args.model.stem
    pack_id = args.id or default_id(name)
    if not ID_PATTERN.match(pack_id):
        parser.error("--id: 1 to 64 letters, digits, '.', '_' or '-', not starting with '.'")

    labels = names_from_file(args.names) if args.names else names_from_model(args.model)
    if labels is None:
        print("No class names: the app will show class numbers. Pass --names names.txt, "
              "or install the onnx package to read them from the model.", file=sys.stderr)

    manifest = {"id": pack_id, "name": name, "version": "1", "format": args.format,
                "model": "model.onnx", "postprocess": {"confidence": args.confidence}}
    if args.background_last:
        manifest["output"] = {"backgroundClass": -1}
    if labels:
        manifest["labels"] = "labels.json"
    if args.notice:
        manifest["notice"] = args.notice

    folder = args.out / pack_id
    if folder.exists():
        parser.error(f"{folder} already exists")
    folder.mkdir(parents=True)
    shutil.copyfile(args.model, folder / "model.onnx")
    (folder / "manifest.json").write_text(json.dumps(manifest, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    if labels:
        (folder / "labels.json").write_text(json.dumps(labels, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")

    archive = args.out / f"{pack_id}.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(folder.iterdir()):
            z.write(f, f"{pack_id}/{f.name}")
    print(f"{archive}  ({len(labels or {})} classes)")


if __name__ == "__main__":
    main()
