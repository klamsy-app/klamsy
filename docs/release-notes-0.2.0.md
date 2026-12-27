# Klamsy 0.2.0 — release notes (draft)

## Before you update

**Going back to 0.1.x is not supported once you use projects.** 0.1.x does not know about
projects: editing or deleting a box there changes the boxes that every project has on that photo.
The app's database keeps copies of what was replaced, but 0.2.0 has no screen to restore them.

Install 0.2.0 over 0.1.x. Do not uninstall the app first: that deletes its data.

## New

- **Projects.** A project keeps its own boxes and its own list of classes. Start one empty, with
  your own class names, or with a model. It also works with no model.
- **Tighter boxes** (off until you turn it on). Draw a box roughly and Klamsy pulls its edges to
  the object, and suggests what it sees there, for example "Looks like: tv, 86%": the number is
  how sure the model is. The class is yours to choose.
- **Your own classes.** Add, rename and delete the classes of a project.
- **Several models in one project.** Tick them in the list under the title; what they find on one
  photo is merged. A cloud model works alone.
- **The title over the photo** opens two lists: the project and its models.
- **All photos** of a project on one screen, by day, with filters; select several to copy, send or
  remove them.
- **The ⋯ menu of a photo:** copy, clear its boxes, remove from the project or from the device.
- **Send** takes everything that is waiting, shows where it goes, can be stopped, and ends by itself
  when the server does not answer.
- **Classes from a model** show their description and open their link.
- **Hugging Face.** Send annotated photos to a dataset of yours.
- **Upload targets of your own** also work in a build without the cloud.
- **Language.** Choose English or Ukrainian in Settings, or follow the phone. The change shows
  after you close the app and open it again.
- **Settings** open at once from the ⋮ and take the place of the menu there: what to do with the
  open project, then projects, models and the options of the app, each a page of its own. There is
  no OK or Cancel: what you change is saved when you leave.
- **Keys and tokens** have a **Paste** button beside their field.
- **Copy a photo and its boxes** to another project.
- **Removing from the device** uses the trash on Android 11 and later and on a computer. Where there
  is no trash, the file is deleted for good.
- Your photos and boxes from 0.1.x are in a project called "My project" after the update.
- A cross on a box deletes it, with Undo. Clearing and removing have Undo too; deleting from the
  device does not.

## Fixed

- Deleting a project and keeping its boxes no longer doubles boxes the other project has.
- Every photo of a project can be sent from it, also a copied or moved one.
- Removing a photo names the other projects that use it before its file is deleted.
- Upload keys go only to the server they were given for, and error texts no longer quote the
  query part of an address.

## Good to know

- Boxes you change in Klamsy after a photo was sent to Roboflow do not replace the boxes already
  there. Correct them in Roboflow; replacing from the app comes in 0.2.1.
- A cloud model belongs to the project it was added in. The **Models** list of another project does
  not show it yet; this comes in 0.2.1.
- Photos without boxes are not sent to a Hugging Face dataset whose README does not describe the
  columns; [the guide](use-the-app.md#send-straight-to-hugging-face) has the text to add.
- While photos are being sent, the app stays in its project.
- In one Hugging Face dataset, photos from different projects may use the same class number for
  different classes. The names in `category_names` are right.
- Boxes you delete or change stay in the app's database as copies: for each photo in each project
  the latest 20 versions, and the first version of every day on which it changed.
