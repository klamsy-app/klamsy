# Agent notes: src/upload

Sending *annotated* photos to a destination (the Send sheet). Separate from cloud recognition
(`src/cloud`). Tests: `tests/upload-destination`.

- Each pack has its own destination and settings (kind, URLs or dataset slug, separate HTTP and
  Roboflow API keys, photo size, JPEG quality, the Duplicate boxes overlap). Shown for the pack
  in use: the destination on Settings → Where to send, the rest on Photos and boxes.
- Kinds: `Nowhere` (default); `<brand> cloud (GCP)` only when the build bundles
  `cloud-config.json`; `Hugging Face dataset` (below); `Own server (HTTP)`: https photo URL (http only to localhost), optional
  annotation URL, body `jpeg` / `base64` / `multipart`, optional API key (header + Bearer prefix by
  default); `Roboflow dataset`: project slug, one split per destination (`train`/`valid`/`test`)
  and an API key. A split per send or per photo is a later task (docs/good-first-issues.md).
- A brand can limit the kinds with `BRAND_UPLOAD_TARGETS`. A new kind needs its id in
  `KLAMSY_UPLOAD_TARGETS` (`cmake/Brand.cmake`) and an `isAllowedByBrand` check where it is created.
- Each pack and each project keeps its own settings. A project started from a pack refers to that
  pack's keys until one of its own is typed; the HTTP key goes only to the pack's server. Switching
  between HTTP and Roboflow never sends the other kind's key.
- On the first launch with per-pack settings, old global upload settings (both keys) were copied
  once into every pack that had none, and the legacy `upload/apiKey/*` secrets removed.
- Consent is per host (the checkbox names the host in ASCII); nothing is uploaded until ticked.
- Roboflow: upload the photo (`POST /dataset/{project}/upload`, base64), read the image id, then
  post YOLO annotations (`POST /dataset/{project}/annotate/{id}` with a label map).
- Hugging Face dataset (`huggingfaceupload.cpp`): the pack stores `name/dataset` and a token.
  A dataset is a git repository, so it does not use `fileRequest`/`annotationRequest`: the photos
  queued in one event-loop turn (one send batch) are uploaded to LFS storage and then committed
  together with their boxes. Each photo has its own folder, `train/<2 chars>/<hash>/`, with a
  `metadata.jsonl` (ImageFolder object detection, boxes `[x, y, width, height]` in pixels), so
  sending a photo again replaces it and two runs never edit the same file. The dataset is created
  private when missing. The token is sent only to the Hub's own address, never to the storage
  addresses it returns, and never logged. Photo bytes go to those storage addresses (https only),
  which can be another host than the one the consent checkbox names; the settings text says so. Test against `tests/upload-destination/fake_hub.h`,
  not a real account.
- GCP requests: file + annotation endpoints with the same query parameters; GCP only sends photos
  annotated with the built-in pack. Class numbers go as the model has them (`ModelClassMap`); a photo
  with a box of a class GCP does not have is not sent at all, so it never looks fully labelled.
  HTTP and Roboflow send each photo to the destination of its
  `Annotations.PackID`. A pack without a destination shows as "not set up" on the Send sheet and
  is never dropped silently.
- The Duplicate boxes overlap stored here overrides the pack's `postprocess.iou` for on-device
  recognition (`OnnxDetector::setNmsIouOverride`, set from `main.cpp`).
- Hugging Face: the first commit adds a `README.md` declaring the box column types when the
  dataset has none. An existing README is never changed; when it lacks those types, photos
  without boxes are not sent, and the send result says why.
