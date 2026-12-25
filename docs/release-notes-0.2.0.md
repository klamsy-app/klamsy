# Klamsy 0.2.0 — release notes (draft)

## Before you update

**Going back to 0.1.x is not supported once you use projects.** 0.1.x does not know about
projects: editing or deleting a box there changes the boxes that every project has on that photo.
The app's database keeps copies of what was replaced, but 0.2.0 has no screen to restore them.

## New

- **Projects.** A project keeps its own boxes and its own list of classes. Start one empty, with
  your own class names, or with a model pack. It also works with no model.
- **Tighter boxes** (off until you turn it on). Draw a box roughly and Klamsy pulls its edges to
  the object, and suggests what it sees there, for example "Looks like: tv, 86%": the number is
  how sure the model is. The class is yours to choose.
- **Your own classes.** Add, rename, hide and delete the classes of a project.
- **Several models in one project.** Their findings on one photo are merged.
- **Hugging Face.** Send annotated photos to a dataset of yours.
- **Upload targets of your own** also work in a build without the cloud.
- **Language.** Choose English or Ukrainian in Settings, or follow the phone. The change shows
  after you close the app and open it again.
- **Settings** fill the screen: a list of sections, each a page of its own. There is no OK or
  Cancel: what you change is saved when you leave. The service actions and About moved there from
  the menu.
- **Copy a photo and its boxes** to another project.
- Your photos and boxes from 0.1.x are in a project called "My project" after the update.
- A cross on a box deletes it, with Undo.

## Fixed

- Deleting a project and keeping its boxes no longer doubles boxes the other project has.
- Every photo of a project can be sent from it, also a copied or moved one.
- Removing a photo names the other projects that use it before its file is deleted.
- Upload keys go only to the server they were given for, and error texts no longer quote the
  query part of an address.

## Good to know

- While photos are being sent, the app stays in its project.
- In one Hugging Face dataset, photos from different projects may use the same class number for
  different classes. The names in `category_names` are right.
- Boxes you delete or change stay in the app's database as copies: for each photo in each project
  the latest 20 versions, and the first version of every day on which it changed.
