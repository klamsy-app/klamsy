# Klamsy 0.2.0 — release notes (draft)

## Before you update

**Going back to 0.1.x is not supported once you use projects.** 0.1.x does not know about
projects: editing or deleting a box there changes the boxes that every project has on that photo.
The app's database keeps copies of what was replaced, but 0.2.0 has no screen to restore them.

## New

- **Projects.** A project keeps its own boxes and its own list of classes. Start one empty, with
  your own class names, or with a model pack. It also works with no model.
- **Tighter boxes** (off until you turn it on). Draw a box roughly and Klamsy pulls its edges to
  the object, and says what it might be. You choose the class.
- **Your own classes.** Add, rename, hide and delete the classes of a project.
- **Several models in one project.** Their findings on one photo are merged.
- **Hugging Face.** Send annotated photos to a dataset of yours.
- **Upload targets of your own** also work in a build without the cloud.
- **Settings** are a list of sections. The service actions and About moved there from the menu.
- A cross on a box deletes it, with Undo.

## Good to know

- While photos are being sent, the app stays in its project.
- In one Hugging Face dataset, photos from different projects may use the same class number for
  different classes. The class names in `metadata.jsonl` are right.
- Boxes you delete or change stay in the app's database as copies, up to a limit per photo.
