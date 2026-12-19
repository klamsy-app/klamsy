# Third-party notices

The app's own code is under the Apache License 2.0 (see [LICENSE](LICENSE) and [NOTICE](NOTICE)). The APK also contains or
links the components below, each under its own licence. This list is informational; the licence
texts that ship with each component are authoritative.

| Component | Used for | Licence | Where |
|---|---|---|---|
| Qt 6 (Core, Gui, Qml, Quick, Quick Controls, Quick Dialogs, Quick Layouts, Quick Shapes, Multimedia, Network, Sql, Xml, Svg, Concurrent; QML modules QtCore, Qt.labs.platform, Qt.labs.folderlistmodel, Qt.labs.qmlmodels) | UI, camera, storage, networking | LGPL-3.0 (open-source edition) | https://www.qt.io/licensing |
| FFmpeg, through the Qt Multimedia FFmpeg backend | media decoding | LGPL-2.1 or later, as built by Qt | https://ffmpeg.org/legal.html |
| ONNX Runtime 1.16.3 (`android/libs/onnxruntime-android-1.16.3.aar`; desktop builds download the NuGet package) | on-device inference | MIT; its own third-party notices are `ThirdPartyNotices.txt` in the NuGet package | https://www.nuget.org/packages/Microsoft.ML.OnnxRuntime/1.16.3 |
| OpenSSL 3, from KDAB android_openssl | TLS for network requests | Apache-2.0 (android_openssl and OpenSSL 3) | https://github.com/KDAB/android_openssl |
| Material Symbols (`resources/icons/material/`) | icons | Apache-2.0 | https://github.com/marella/material-symbols |
| Gradle wrapper (`android/gradle/wrapper/`) | Android build | Apache-2.0 | https://gradle.org |
| miniz 3.1.2 (`third_party/miniz/`) | streaming zip inflate + CRC-32 for pack import | MIT | https://github.com/richgel999/miniz |
| Nunito (`resources/fonts/nunito/Nunito-Variable.ttf`) | UI typeface for Klamsy and example-cats (Latin + Cyrillic) | SIL Open Font License 1.1 (`resources/fonts/nunito/OFL.txt`) | https://github.com/googlefonts/nunito |

## Qt and LGPL-3.0

Qt is linked dynamically: its libraries are separate `.so` files inside the APK. Under LGPL-3.0
you may replace them with your own build of the same Qt version; the app's source and the build
instructions in [BUILDING.md](BUILDING.md) let you rebuild the APK with it.

The full texts of the GNU LGPL 3.0 and the GNU GPL 3.0 (which the LGPL refers to) are in
[resources/licenses/](resources/licenses/) and ship inside the app: About → Licences shows them with this file. The
same screen names the Qt version the app runs with and links to that version's source code at
`https://download.qt.io/archive/qt/<major.minor>/<version>/single/`.

## Model weights

The public release builds a built-in [COCO](https://cocodataset.org) demo pack into the Klamsy
APK (`brand/klamsy/packs/` at build time; weights are not committed):

| Component | Used for | Licence | Where |
|---|---|---|---|
| RF-DETR Nano (Roboflow) | on-device detection of the 80 COCO classes | Apache-2.0 | https://github.com/roboflow/rf-detr |
| COCO class names in `labels.json` | label text for those classes | CC BY 4.0 (COCO annotations) | https://cocodataset.org |

RF-DETR's XL / 2XL weights use a different licence (PML 1.0) and are not shipped. COCO images
are not redistributed. If you add another model pack, the licence of its weights is yours to
check; see step 6 of [the lab](docs/own-build.md#step-6-publish).
