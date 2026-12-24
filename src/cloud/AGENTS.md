# Agent notes: src/cloud

Cloud packs (recognition on a server instead of the phone) and the optional bundled cloud
backend. Every manifest key and service preset is in
[docs/reference/cloud-packs.md](../../docs/reference/cloud-packs.md); keep it in step with
`cloudmodel.cpp`. Tests: `tests/cloud-model`, `tests/cloud-wizard`.

- `cloudmodel.*` builds the request and reads the reply for each `service` preset; the manifest's
  `request` and `response` keys override a preset field by field. `cloudrecognizer.*` sends it.
  `DataController::recognizeInBackground` picks device or cloud by the active pack.
- `cloudwizard.*` with `qml/packs/CloudPackWizard.qml` is "Add a cloud pack": service, address,
  key, class names, a test photo, then `PackManager` creates the pack.
- The `roboflow` preset was tried against the real server (a public model, the key in
  `Authorization: Bearer`) and works. `roboflow-workflow` and `ultralytics` are covered only by unit
  tests on their documented request and reply shapes. `ultralytics` still parses from a manifest
  but is not offered in the wizard; its URL may not match the current Ultralytics docs. Check a
  preset with `tools/cloud/check_cloud.py` before offering it.
- The API key is stored per pack, never in the manifest or the pack zip; consent is per host and
  nothing is sent before it is given.
- A brand can turn cloud packs off (`BRAND_CLOUD_PACKS`): `ModelPack::load` refuses the pack, and
  `CloudRecognizer::recognize` sends nothing.
- `cloudconfig.*` reads a bundled `cloud-config.json` (brand folder). Without it the app is
  offline-only. Never commit a real one to a public tree.
