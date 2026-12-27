# Cloud pack reference

The `cloud` section of a pack's manifest, for a model that runs on a server. The rest of the
manifest is in [pack-manifest.md](pack-manifest.md).

A pack can name a model that runs on a server instead of an ONNX file: the app sends each photo,
scaled to at most 1280 pixels on its longer side, and reads the boxes from the answer. Use it for
a model you host on Roboflow or on your own server, without exporting it to the
phone.

```json
{ "id": "helmets", "name": "Helmets", "cloud": { "service": "roboflow", "model": "helmets-abc12/3" },
  "postprocess": { "confidence": 0.4, "iou": 0.3 } }
```

| `service` | `model` | Request and answer |
|---|---|---|
| `roboflow` | `project/version` | [Serverless API](https://docs.roboflow.com/deploy/serverless/object-detection): the photo as base64 to `https://serverless.roboflow.com/{model}`, `confidence` and `overlap` from `postprocess` (0–100) |
| `roboflow-workflow` | `workspace/workflows/workflow-id` | a [Roboflow Workflow](https://docs.roboflow.com/deploy/serverless/object-detection): `POST https://serverless.roboflow.com/{model}` with a JSON body `{"inputs": {"image": {"type": "base64", "value": ...}}}`, answered with a list that has an entry per photo, keyed by the workflow's own output names |
| `ultralytics` | `owner/project/model` | Not yet tried against the real server, and not offered in the app's **Add a cloud model**. [Platform shared inference](https://docs.ultralytics.com/platform/deploy/inference): the photo as a form upload to `https://platform.ultralytics.com/api/models/{model}/predict`, `conf` and `iou` from `postprocess` |
| `http` | optional, fills `{model}` in `url` | described in full in the manifest, below |

**The API key is not in the pack.** The user enters it when adding the model, or later in **Settings
→ Models**, the model, **About the model**. It is kept for the server's host (with its port, if the
URL names one), so a key is only ever sent to the server it was entered for; for an `http` pack it
is kept for that pack and host, since one host can serve many tenants under different paths.
**Nothing is sent until the user agrees**: that page says where the photos go and has a checkbox to
allow it. The consent is for that pack and that host, it is checked again right before each photo is
sent, and a pack replaced by one with the same id is asked again. The host is shown in ASCII (an
internationalised name as `xn--…`), so a look-alike letter from another alphabet cannot pass for a
known host. `cloud.model` goes in the URL's path and cannot change the server.

How photos are sent:
- one at a time; a redirect is not followed;
- after the server refuses the key (401), no more photos go to that endpoint with it until the
  key is saved again; a 403 (no access to this model) stops only that photo;
- after "too many requests", none to that host until the time the server asks for
  (`Retry-After`, seconds or a date) has passed, a minute if it does not say;
- a photo the server found nothing on is not sent again in the same session, unless the pack or
  the key changed;
- a photo waiting in the queue is not sent if the user withdraws consent or switches packs;
- closing the app cancels the request in flight and sends nothing more.

Class names the server returns are remembered for the pack, so a cloud pack needs no
`labels.json`; one it has wins. A pack's `postprocess.confidence` also applies to the boxes the
server returns. The thresholds sent are rounded so the server keeps at least every box the pack
does (confidence down, IoU up), and kept in the range Ultralytics accepts (confidence at least 0.01,
IoU at most 0.95).

**Class ids of a Roboflow model are its version's class indices.** A new version with more classes
can renumber them, so give the pack a new `id` for it unless its classes are the same, as for any
pack (see [Class ids](pack-manifest.md#class-ids)).

A Workflow's output names are its own. The preset reads the boxes from the output named `predictions`
(`"response": {"list": "0.predictions.predictions"}`): a workflow whose detections are in an output
called `model_predictions` needs `"response": {"list": "0.model_predictions.predictions"}`. The
workflow's other outputs, such as a drawn image, are ignored. A workflow that needs more than the photo
takes it in `request.json` (below).

A `roboflow`, `roboflow-workflow` or `ultralytics` pack is a preset of an `http` one, and any of its keys can be set:

```json
{ "id": "my-server", "name": "My server", "cloud": {
    "service": "http",
    "url": "https://example.org/detect",
    "key": { "header": "X-Api-Key", "prefix": "" },
    "request": { "body": "jpeg", "query": { "min_score": "{confidence}" } },
    "response": { "list": "result.objects", "box": "corners", "units": "fractions",
                  "fields": { "x1": "bbox.0", "y1": "bbox.1", "x2": "bbox.2", "y2": "bbox.3",
                              "score": "score", "classId": "label_id", "className": "label" } } } }
```

| Key | Values | Default | Meaning |
|---|---|---|---|
| `url` | https URL, may hold `{model}` in its path | | where the photo goes; plain http only to `localhost` |
| `key.header`, `key.prefix` | strings | `Authorization`, `Bearer ` | how the API key is sent; without a key, no header |
| `request.body` | `multipart`, `base64`, `json`, `jpeg` | `multipart` | the photo as a form upload (field `request.fileField`, default `file`), as base64 text, as a JSON object, or as raw JPEG bytes |
| `request.json` | object | | with `"body": "json"`: the request body, with the string `"{image}"` where the photo (base64) goes, for example `{"inputs": {"image": {"type": "base64", "value": "{image}"}}}` |
| `request.query`, `request.form` | objects of strings | | extra query or form values; `{confidence}`, `{iou}` (0–1) and `{confidence100}`, `{iou100}` (0–100) are replaced by the pack's thresholds |
| `response.list` | dotted path | `predictions` | where the list of boxes is in the answer; a number indexes a list (`images.0.results`) |
| `response.box` | `centre`, `corners` | `centre` | centre x, y, width, height, or x1, y1, x2, y2 |
| `response.units` | `pixels`, `fractions` | `pixels` | of the photo sent |
| `response.fields` | dotted paths inside one box | `x`, `y`, `width`, `height`, `x1`… `y2`, `confidence`, `class_id` | `score`, `classId` (a whole number, stored with the annotation) and an optional `className` |

The tests in `tests/cloud-model` cover both services' documented request and answer shapes, the
generic one, and the checks above that need no network. The `roboflow` request was tried against the
real Roboflow server with a public model and an API key, and the answer was read as expected; the
`ultralytics` one was not tried. `CloudRecognizer` was run against a local server that answers like
Roboflow, including a refused key, a redirect and "too many requests".
`tools/cloud/check_cloud.py` sends one photo the way a preset does, to check it against the real
service.

## Add a cloud pack in the app

**Settings → Models → Add a cloud model** makes the same pack without writing a manifest:
choose the service (a Roboflow model, a Roboflow Workflow or your own server), enter the model or the address and the API key, allow sending photos to the
host it names, and optionally try one photo. The optional **Class names** field takes one class per
line, `16 = helmet` style or just names in the model's order; it becomes the pack's inline `labels`.
