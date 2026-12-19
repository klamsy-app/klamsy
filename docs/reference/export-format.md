# Export format reference

**Menu → Service → Export annotations (YOLO + COCO)** writes one zip that is a YOLO dataset and
a COCO dataset at once. It holds the photos annotated with the pack in use; the app says how many
photos of other packs it left out.

```
images/<photo>.jpg        the photos, upright, without metadata
labels/<photo>.txt        YOLO: one line per box, "class x_centre y_centre width height" (0..1)
data.yaml                 YOLO: path, train, val and names
annotations.json          COCO: images, annotations (bbox in pixels: x, y, width, height), categories
```

- **Class ids** are the pack's own ids, the same numbers in YOLO and COCO. `data.yaml` names
  every id from 0 to the largest one used (a gap gets `class_<id>`), because YOLO counts from 0.
- **Photos** are written upright. JPEG photos keep their pixels as they are and lose every
  metadata block except colour (JFIF, ICC, Adobe); anything after the image (a phone's second
  picture or video) is dropped. A photo stored sideways is turned and saved again at quality 95.
  Other formats are saved as PNG without text. A photo whose metadata cannot be removed is left
  out, and the app says so.
- Both `train` and `val` in `data.yaml` point at `images`: split the set yourself before training.

The code is `src/data/annotationexport.cpp`; `tests/annotation-export` checks each rule above.
