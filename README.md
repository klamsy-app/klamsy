# Klamsy

Klamsy helps you quickly recognise and label photos right on your phone, even without internet.
It is for field researchers, professional labelers, people who build datasets for Hugging Face
or Roboflow, and hobbyists.

![Klamsy: photo, boxes, one fix](docs/images/demo.gif)

| Take a photo | Klamsy recognizes, you can draw | You fix what it got wrong |
|---|---|---|
| ![Take a photo](docs/images/camera.png) | ![Klamsy recognizes, you can draw](docs/images/photo-boxes.png) | ![You fix what it got wrong](docs/images/box-edit.png) |

## Get it

- **Android:** download the APK from [Releases](../../releases), then check it is genuine:
  [SECURITY.md](SECURITY.md#check-that-your-copy-is-genuine).
- **Windows, macOS, Linux:** build it from source.

To build it yourself on macOS or Linux, for the computer you are on:

```sh
git clone https://github.com/klamsy-app/klamsy.git && cd klamsy
scripts/setup-and-build.sh
scripts/run.sh
```

For an Android phone add `android` to the last two lines. Your own APK does not install over the
official one (uninstalling that erases its data). Windows has its own script; see
[BUILDING.md](BUILDING.md).

## Start here

| I want to | Read |
|---|---|
| Use the app | [Using Klamsy](docs/use-the-app.md) |
| Build a dataset and train my own model | [For researchers](docs/for-researchers.md) |
| Teach Klamsy a new subject | [Model packs](docs/model-packs.md) |
| Make my own app from this code | [The lab](docs/own-build.md) |
| Change the code or fix a bug | [For developers](docs/for-developers.md) |

## What it does

- **Works offline.** Nothing leaves your phone unless you export it, send it or choose a cloud pack. No
  account.
- **Recognises with model packs.** The pack in the app download knows 80 everyday things; a pack for birds,
  plants or factory defects is one zip away.
- **Or in the cloud.** A cloud pack sends a smaller copy of the photo, without its metadata, to
  Roboflow or to your own server, and only after you allow that server.
- **Exports YOLO and COCO** in one zip. The photos lose their GPS position, camera and time, so
  the zip is safe to share.
- **Runs on** Android (tested on phones), Windows, macOS and Linux. iOS is planned.

Recognition can be wrong: check every result yourself. A pack can show its own notice under every
photo.

Klamsy grew out of humanitarian demining work in Ukraine. It is the general engine, so anyone
can add a pack for their own subject.

## Contributing

Pick a [good first issue](docs/good-first-issues.md) and read [CONTRIBUTING.md](CONTRIBUTING.md).
Working with an AI coding agent? Point it at [AGENTS.md](AGENTS.md). Security reports:
[SECURITY.md](SECURITY.md).

## Licence

Apache License 2.0: [LICENSE](LICENSE), [NOTICE](NOTICE). Copyright 2023-2026 CollectiveSight
inc. Third-party licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

The licence covers the code, not the name. If you publish your own build, give it your own name,
icon and application id: [the lab](docs/own-build.md) shows how.
