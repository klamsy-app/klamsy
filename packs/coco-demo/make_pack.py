"""Build the COCO demo model pack: RF-DETR Nano, pretrained on COCO, exported to ONNX.

Downloads the RF-DETR Nano checkpoint (about 350 MB), exports it to ONNX and writes
model.onnx (about 120 MB), manifest.json and labels.json into the output folder.
Needs Python 3.10+ and:
pip install -r packs/coco-demo/requirements.txt
"""

from __future__ import annotations

import argparse
import os
import shutil
import sys
import tempfile

PACK_FILES = ("model.onnx", "manifest.json", "labels.json")


def find_exported_onnx(work_dir: str) -> str:
    # rfdetr 1.2.1 export() returns None and writes a single *.onnx under work_dir.
    found: list[str] = []
    for root, _dirs, files in os.walk(work_dir):
        for name in files:
            if name.endswith(".onnx"):
                found.append(os.path.join(root, name))
    if len(found) != 1:
        raise FileNotFoundError(
            f"expected exactly one .onnx under {work_dir}, found {len(found)}: {found}"
        )
    return found[0]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument(
        "output",
        help="pack folder to write, for example brand/klamsy/packs",
    )
    parser.add_argument("--force", action="store_true", help="replace a pack that is already in the folder")
    args = parser.parse_args()

    if sys.version_info < (3, 10):
        parser.exit(
            1,
            f"make_pack.py needs Python 3.10 or newer; this interpreter is {sys.version.split()[0]}\n",
        )

    out = args.output
    if os.path.exists(os.path.join(out, "manifest.json")):
        if not args.force:
            parser.exit(1, f"{out} already holds a model pack; pass --force to replace it\n")
        others = sorted(set(os.listdir(out)) - set(PACK_FILES))
        if others:
            print(f"left in {out} from the old pack (delete them if unused): {', '.join(others)}")

    from rfdetr import RFDETRNano  # imported late: it loads PyTorch, which takes a while

    here = os.path.dirname(os.path.abspath(__file__))
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        # Default ctor downloads the COCO-pretrained Nano weights into the library cache
        model = RFDETRNano()
        model.export(output_dir=work, verbose=False)
        shutil.move(find_exported_onnx(work), os.path.join(out, "model.onnx"))

    for name in ("manifest.json", "labels.json"):
        shutil.copy(os.path.join(here, name), os.path.join(out, name))
    print(f"pack written to {out}")


if __name__ == "__main__":
    main()
