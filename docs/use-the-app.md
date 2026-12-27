# Using Klamsy

Klamsy finds things in your photos and draws a box around each one. It works offline, and you
don't need an account. This page shows the app in the order you meet it.

## 1. Take or open a photo

Point the camera and press the big button, or open photos from your gallery.

![The camera screen](images/camera.png)

## 2. Klamsy recognizes, you can draw

Each thing it recognises gets a box and a name. You can also draw a box yourself. The model that comes with the app download knows 80 everyday things:
people, cats, dogs, cups, chairs, cars and more.

![A photo after recognition, with boxes](images/photo-boxes.png)

## 3. Fix what it got wrong

Klamsy is a bit clumsy, so check its work:

- **Move or resize a box:** tap it, then drag it or its corners. The tick inside the box finishes
  the edit.
- **Change the name:** tap the name on the box; **What is it?** lists the classes.
- **Add a box:** circle the thing with your finger, then say what it is.
- **Remove a box:** tap it, then the cross inside it. **Undo** brings it back. A small box has no
  cross: tap its name, then **Delete**.

![One box being edited](images/box-edit.png)

The **⋮** button at the top of the screen opens **Settings**: what to do with the open project
(**Send images**, **Export**), then **Projects**, **Models** and the options of the app. The **i**
beside the title and the last row both open **About**.

The **⋯** button of a photo has its own actions: copy it to another project, clear its boxes (with
Undo), remove it from the project, or remove it from the device. Removing from the device asks
first: the photo leaves every project and its boxes are deleted. On Android 11 and later, and on a
computer, the file goes to the trash; where there is no trash, it is deleted for good.

## 4. Projects and models

A *project* keeps its own photos, boxes, classes, models and places to send to. Photos you made
with an earlier version are in the project **My project**.

The title over the photo opens two lists: the **project** and its **models**.

- Choose another project there, or make one in **Settings → Projects**: with your own class names, with
  a model, or empty.
- Tick the models that recognise in this project. The list has only the project's own models; add
  another on the page of the project, with **Add a model**. What several models find on a photo is
  merged. A cloud model works alone. With no model you draw and name the boxes yourself.

On the page of a project (**Settings → Projects**, then the pencil), **Classes** is where you add,
rename and delete classes. A class that a model brought shows its description and can open its link.

A field for a key or a token has a **Paste** button: it puts the copied text in place of what the
field holds.

A photo and its boxes can be copied to another project; the two are changed separately afterwards.

## 5. All photos of a project

The handle above the row of thumbnails opens every photo of the project, by day. Filter them: with
boxes, without boxes, not sent. **Select** several to copy, send or remove them.

## 6. Export

**Settings → Export (YOLO + COCO)** makes one zip with your photos and boxes,
ready for Roboflow, Hugging Face or your own training. The photos in it carry no GPS position,
camera or time, so the zip is safe to share.

## 7. Send

**Settings → Send images** asks which photos to send and shows where the project's photos go. One
press sends everything that is waiting. A tick says whether photos without boxes go too. A send can
be stopped, and it ends by itself when the server does not answer. The app stays in its project
while it sends.

Where a project sends is set in the project: **Settings → Projects**, the pencil, **Where to
send**.

### Send straight to Hugging Face

In **Where to send**, choose **Hugging Face dataset**, type the dataset as
`your-name/dataset-name` and paste a [token with write access](https://huggingface.co/settings/tokens).
Tick the box that allows sending to huggingface.co, then use **Send** as usual. A dataset that does
not exist yet is created as private. Each photo arrives with its boxes in `train/`, in the
[ImageFolder](https://huggingface.co/docs/hub/datasets-image) layout; boxes are
`[x, y, width, height]` in pixels. Sending a photo again replaces it.

A photo without boxes has nothing in its box columns. Hugging Face then has to be told what those
columns hold, or the whole dataset stops loading. Klamsy writes this into the README of a dataset it
creates, but does not change a README of yours. Add this block at the very top of your README on
Hugging Face; a `license:` line may stay, between the first `---` and `configs:`.

```yaml
---
configs:
- config_name: default
  features:
  - name: image
    dtype: image
  - name: objects
    struct:
    - name: bbox
      sequence:
        sequence: float64
    - name: categories
      sequence: int64
    - name: category_names
      sequence: string
---
```

## 8. Teach it new things

A *model pack* teaches Klamsy a new subject: birds, plants, defects in a factory, anything a model
was trained on. Get a pack (a `.zip`) from someone you trust, then **Settings → Models → Add a model
(.zip)**. Klamsy asks whether to add it to the open project: press **Add to the project**. More in
[Model packs](model-packs.md).

![Settings, the models](images/settings-packs.png)

## Good to know

- Boxes you change in Klamsy after a photo was sent to Roboflow do not replace the boxes already
  there. Correct them in Roboflow; replacing from the app comes in a later version.
- Recognition can be wrong. Always look at the photo yourself.
- Nothing leaves your phone until you export or send it.
- **Settings → Look and language** has the language (English, Ukrainian, or the phone's) and replays
  the welcome tour. A new language shows after you close the app and open it again.
