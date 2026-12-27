# Changelog

## Unreleased

### Added

- Polish, chosen in **Settings → Look and language** or taken from the phone.
- A new language is one translation file, with no code changes.

### Changed

- For brands: `BRAND_TRANSLATIONS_BASENAME` no longer ends in a language. Files are
  `<basename>_<language>.ts`, and the Ukrainian one is `_uk`, not `_ua`.

## 0.2.0 (2026-12-27)

Read the [release notes](docs/release-notes-0.2.0.md) before updating: going back to 0.1.x is not
supported once you use projects.

### Added

- Models of a project: its page lists them, a model can be taken out or added, and a
  cloud model gives the local ones their ticks back when it is unticked.
- Projects, each with its own boxes, classes, models, upload target and photo settings. A project
  also works with no model.
- Your own classes: add, rename and delete.
- Several models in one project.
- Copying a photo and its boxes to another project.
- Tighter boxes and class suggestions, off until turned on.
- Sending annotated photos to a Hugging Face dataset.
- A choice of language: English, Ukrainian, or the phone's.
- A **Paste** button in every field for a key or a token.
- A cross on a box deletes it, with Undo.
- A menu of the photo’s own actions, in place of the bin: copy to another project, clear its boxes
  (with Undo), remove it from the project, or from the device.
- One press of Send sends everything that is waiting, not only the first hundred photos.
- A send can be stopped, and ends by itself when the server does not answer.
- The title over the photo opens two lists, the project and its models. The ticked models recognise
  together.
- A class that a model brought shows its description and opens its link.
- All photos of a project on one screen, by day, with filters for photos with boxes, without them and not sent.
- A project with many photos opens at once: a photo is read when it is shown.
- A filter chosen in All photos holds in the strip too, until its cross is tapped.
- A project opens on the photo it was left on.
- Several photos can be selected in All photos to copy, send or remove them.
- Deleting a photo from the device puts it in the device’s trash where there is one (Android 11 and
  later, and on a computer), and its boxes go only once the file has. The photo then leaves every
  project; brought back from the trash, it comes without its boxes. On a computer disk without a
  trash, Klamsy asks before deleting for good.

### Changed

- The app says "model" where it said "pack".
- The ⋮ opens Settings at once, in place of a menu. It fills the screen as one list: sending and
  export of the open project, projects, models, options, the service actions and About. What you
  change is saved on the way out.
- The photos and boxes made with 0.1.x are in the project "My project".
- A photo is searched only after you keep it.
- A project shows all of its photos. Photos taken off the thumbnail row in an earlier version
  appear there once again; “Remove from project” now takes them out for good.
- A box two projects both have on a photo, moved a little in one of them, stays once when they
  are joined: the later one.

### Fixed

- The progress of a send is shown over the photo, stays until OK and says why a photo did not go.
- On Windows, class names of a model that keeps them in a separate file could not be changed
  (also in 0.1.0).
- Boxes are kept whole when a write or the database update fails; if the update fails, the app
  says so and leaves the data as it was.
- A key goes only to the server (scheme, host and port) it was given for.
- A user name with a character that a file name cannot hold, such as `/` or `:`, was sent in the
  names of photos to your own server and to Roboflow (also in 0.1.0). The name is no longer sent
  there.
