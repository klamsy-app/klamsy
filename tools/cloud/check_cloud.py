#!/usr/bin/env python3
"""Send one photo to a cloud service the way Klamsy's built-in presets do, and say whether the
answer gives boxes Klamsy can read.

    python3 tools/cloud/check_cloud.py roboflow poker-cards-cxcvz/1 photo.jpg
    python3 tools/cloud/check_cloud.py ultralytics owner/project/model photo.jpg

The API key is read from ROBOFLOW_API_KEY or ULTRALYTICS_API_KEY, or asked for without echo.
Leave it empty to send no key. The key is never printed. The request mirrors the presets in
src/cloud/cloudmodel.cpp; keep the two in step.
"""
import argparse
import base64
import getpass
import json
import os
import sys
import urllib.error
import urllib.parse
import urllib.request
import uuid

CONFIDENCE = 0.5
IOU = 0.5
TIMEOUT_SECONDS = 60

PRESETS = {
    "roboflow": {
        "urls": ["https://serverless.roboflow.com/{model}"],
        "env": "ROBOFLOW_API_KEY",
        "list": "predictions",
        "box": ("x", "y", "width", "height"),
        "class_id": "class_id",
        "class_name": "class",
    },
    "ultralytics": {
        # The first address is the app's preset; the second is the shared-model address in
        # Ultralytics' current docs. Both are tried so the result says which one answers.
        "urls": ["https://platform.ultralytics.com/api/models/{model}/predict",
                 "https://api.ultralytics.com/v1/models/{model}/predict"],
        "env": "ULTRALYTICS_API_KEY",
        "list": "images.0.results",
        "box": ("box.x1", "box.y1", "box.x2", "box.y2"),
        "class_id": "class",
        "class_name": "name",
    },
}


def at(value, path):
    for part in path.split("."):
        if isinstance(value, list) and part.isdigit() and int(part) < len(value):
            value = value[int(part)]
        elif isinstance(value, dict) and part in value:
            value = value[part]
        else:
            return None
    return value


def build_request(service, url, jpeg, key):
    headers = {}
    if key:
        headers["Authorization"] = "Bearer " + key
    if service == "roboflow":
        query = urllib.parse.urlencode({"confidence": round(CONFIDENCE * 100),
                                        "overlap": round(IOU * 100)})
        headers["Content-Type"] = "application/x-www-form-urlencoded"
        return urllib.request.Request(url + "?" + query, data=base64.b64encode(jpeg),
                                      headers=headers, method="POST")
    boundary = "----boundary" + uuid.uuid4().hex
    body = b""
    for name, value in (("conf", CONFIDENCE), ("iou", IOU)):
        body += (f"--{boundary}\r\nContent-Disposition: form-data; name=\"{name}\"\r\n\r\n"
                 f"{value}\r\n").encode()
    body += (f"--{boundary}\r\nContent-Disposition: form-data; name=\"file\"; "
             f"filename=\"photo.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n").encode()
    body += jpeg + f"\r\n--{boundary}--\r\n".encode()
    headers["Content-Type"] = "multipart/form-data; boundary=" + boundary
    return urllib.request.Request(url, data=body, headers=headers, method="POST")


def check(service, url, jpeg, key):
    preset = PRESETS[service]
    print(f"\n{url}")
    try:
        with urllib.request.urlopen(build_request(service, url, jpeg, key),
                                    timeout=TIMEOUT_SECONDS) as reply:
            status, text = reply.status, reply.read()
    except urllib.error.HTTPError as error:
        status, text = error.code, error.read()
    except (urllib.error.URLError, TimeoutError) as error:
        print(f"  no answer: {error}")
        return False
    print(f"  HTTP {status}")
    try:
        answer = json.loads(text)
    except ValueError:
        print(f"  answer is not JSON: {text[:200]!r}")
        return False
    boxes = at(answer, preset["list"])
    if not isinstance(boxes, list):
        keys = ", ".join(answer.keys()) if isinstance(answer, dict) else type(answer).__name__
        print(f"  no list of boxes at \"{preset['list']}\"; top-level keys: {keys}")
        message = answer.get("message") or answer.get("error") if isinstance(answer, dict) else None
        if message:
            print(f"  server says: {str(message)[:200]}")
        return False
    readable = 0
    for item in boxes:
        numbers = [at(item, path) for path in preset["box"]]
        if all(isinstance(n, (int, float)) for n in numbers):
            readable += 1
            print(f"  {at(item, preset['class_id'])} {at(item, preset['class_name'])} "
                  f"{at(item, 'confidence')} {numbers}")
    print(f"  OK: {len(boxes)} boxes, {readable} readable by Klamsy")
    return readable == len(boxes)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("service", choices=sorted(PRESETS))
    parser.add_argument("model", help="roboflow: project/version; ultralytics: owner/project/model")
    parser.add_argument("photo", help="a JPEG photo")
    args = parser.parse_args()
    preset = PRESETS[args.service]
    with open(args.photo, "rb") as file:
        jpeg = file.read()
    key = os.environ.get(preset["env"])
    if key is None:
        key = getpass.getpass(f"{preset['env']} (empty for none): ")
    results = [check(args.service, url.format(model=args.model), jpeg, key.strip())
               for url in preset["urls"]]
    sys.exit(0 if any(results) else 1)


if __name__ == "__main__":
    main()
