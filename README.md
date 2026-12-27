# Klamsy

Klamsy helps you quickly recognise and label photos right on your phone, even without internet.
It is for field researchers, professional labelers, people who build datasets for Hugging Face
or Roboflow, and hobbyists.

Website: **[klamsy.app](https://klamsy.app)**

Working with an AI coding agent? Start with [AGENTS.md](AGENTS.md).

![Klamsy: photo, boxes, one fix](docs/images/demo.gif)

| Take a photo | Klamsy recognizes, you can draw | You fix what it got wrong |
|---|---|---|
| ![Take a photo](docs/images/camera.png) | ![Klamsy recognizes, you can draw](docs/images/photo-boxes.png) | ![You fix what it got wrong](docs/images/box-edit.png) |

## Tighter boxes

Draw a box roughly and Klamsy pulls its edges to the object, and says what it might be:
"Looks like: …" with how sure it is. You choose the class; it is never chosen for you. It works for
objects the model knows. Anything else, and a box much larger than its object, stays as you drew
it. It is off until you turn it on: Klamsy offers it at your first box, and the switch is in
Settings → Boxes.

<!-- GIF to film: docs/images/tight-box.gif (a rough box pulls tight, "Looks like: …") -->

## Projects

A project keeps its own boxes and its own list of classes. Start one empty, with your own class
names, or with a model. It also works with no model: you draw and name the boxes yourself.

<!-- GIF to film: docs/images/projects.gif (make a project, take a photo, draw and name a box) -->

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
| Teach Klamsy a new subject | [Models](docs/models.md) |
| Make my own app from this code | [The lab](docs/own-build.md) |
| Change the code or fix a bug | [For developers](docs/for-developers.md) |

## What it does

- **Works offline.** Nothing leaves your phone unless you export it, send it or choose a cloud model. No
  account. [Privacy policy](https://klamsy.app/privacy.html).
- **Recognises with models.** The model in the app download knows 80 everyday things; a model for birds,
  plants or factory defects is one zip away. A project can use several at once.
- **Sends to your own places:** a Hugging Face dataset, a Roboflow project or your own server.
- **Or in the cloud.** A cloud model sends a smaller copy of the photo, without its metadata, to
  Roboflow or to your own server, and only after you allow that server.
- **Exports YOLO and COCO** in one zip. The photos lose their GPS position, camera and time, so
  the zip is safe to share.
- **Runs on** Android (tested on phones), Windows, macOS and Linux. iOS is planned.

Recognition can be wrong: check every result yourself. A model can show its own notice under every
photo.

Klamsy grew out of humanitarian demining work in Ukraine. It is the general engine, so anyone
can add a model for their own subject.

## Contributing

Pick a [good first issue](docs/good-first-issues.md) and read [CONTRIBUTING.md](CONTRIBUTING.md).
Security reports: [SECURITY.md](SECURITY.md).

## Licence

Apache License 2.0: [LICENSE](LICENSE), [NOTICE](NOTICE). Copyright 2023-2026 CollectiveSight
inc. Third-party licences: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

The licence covers the code, not the name. If you publish your own build, give it your own name,
icon and application id: [the lab](docs/own-build.md) shows how.
