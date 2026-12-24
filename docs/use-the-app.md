# Using Klamsy

Klamsy finds things in your photos and draws a box around each one. It works offline, and you
don't need an account. This page shows the whole app in five steps.

## 1. Take or open a photo

Point the camera and press the big button, or open photos from your gallery.

![The camera screen](images/camera.png)

## 2. Klamsy recognizes, you can draw

Each thing it recognises gets a box and a name. You can also draw a box yourself. The pack that comes with the app download knows 80 everyday things:
people, cats, dogs, cups, chairs, cars and more.

![A photo after recognition, with boxes](images/photo-boxes.png)

## 3. Fix what it got wrong

Klamsy is a bit clumsy, so check its work:

- **Move or resize a box:** drag it or its corners. The tick inside the box finishes the edit.
- **Change the name:** tap the name on the box; **What is it?** lists the classes.
- **Add a box:** circle the thing with your finger, then say what it is.
- **Remove a box:** tap its name and choose **Delete**.

![One box being edited](images/box-edit.png)

## 4. Export

**Menu → Service → Export annotations (YOLO + COCO)** makes one zip with your photos and boxes,
ready for Roboflow, Hugging Face or your own training. The photos in it carry no GPS position,
camera or time, so the zip is safe to share.

![Menu → Service, with Export annotations](images/export.png)

### Send straight to Hugging Face

In **Settings → Model packs**, choose **Hugging Face dataset** under the pack, type the dataset as
`your-name/dataset-name` and paste a [token with write access](https://huggingface.co/settings/tokens).
Tick the box that allows sending to huggingface.co, then use **Send** as usual. A dataset that does
not exist yet is created as private. Each photo arrives with its boxes in `train/`, in the
[ImageFolder](https://huggingface.co/docs/hub/datasets-image) layout; boxes are
`[x, y, width, height]` in pixels. Sending a photo again replaces it.

## 5. Teach it new things

A *model pack* teaches Klamsy a new subject: birds, plants, defects in a factory, anything a
model was trained on. Get a pack (a `.zip`) from someone you trust, then **Settings → Model
packs → Add a pack (.zip)**. More in [Model packs](model-packs.md).

![Settings → Model packs](images/settings-packs.png)

## Good to know

- Recognition can be wrong. Always look at the photo yourself.
- Nothing leaves your phone until you export or send it.
- You can replay the welcome tour in **Settings**.
