#ifndef MODELPACK_H
#define MODELPACK_H

#include "cloudmodel.h"
#include "detectorconfig.h"

#include <QHash>
#include <QString>
#include <QVariantMap>

#include <optional>

// A model pack is a folder with manifest.json and the model it names:
//
//   {
//     "id": "my-pack", "name": "My pack", "version": "1",
//     "task": "detect", "format": "yolov8",
//     "model": "model.onnx",
//     "input": {"width": 640, "height": 640},
//     "postprocess": {"confidence": 0.5, "iou": 0.5},
//     "labels": "labels.json",
//     "infoUrl": "https://example.org/catalog",
//     "notice": "Shown under every photo while this pack is in use.",
//     "translations": {"uk": {"name": "...", "notice": "..."}}
//   }
//
// "model", or "cloud" for a model that runs on a server, is required. "format", "input", "output" and "postprocess" describe how the
// model is run (DetectorConfig; the full reference is docs/reference/pack-manifest.md).
// "labels" is a file in the pack, or the same object inline, keyed by the class id the model
// outputs: {"12": "Name"} or {"12": {"name": "Name", "description": "...", "infoUrl": "..."}}.
// A label's infoUrl, else the pack's infoUrl, is opened by the info button next to a box; with
// neither, there is no info button.
struct ModelPack {
    struct Label {
        QString name;
        QString description;
        QString infoUrl;
    };

    // The bundled pack: assets:/pack in the APK on Android, the pack folder next to the
    // executable on desktop. Needs a QCoreApplication on desktop.
    static QString defaultDir();

    QString dir;
    QString id;
    QString name;
    QString version;
    QString modelPath; // empty for a cloud pack
    DetectorConfig detector;
    std::optional<CloudModel> cloud; // the model runs on a server instead (manifest "cloud")
    QHash<int, Label> labels;
    QString infoUrl;
    QString notice;

    // name, version, infoUrl, notice and labels ({"<class id>": {name, description, infoUrl}})
    // for QML.
    QVariantMap toVariantMap() const;

    // Reads <dir>/manifest.json. Returns std::nullopt and sets *error when the pack is missing
    // or invalid.
    static std::optional<ModelPack> load(const QString &dir, QString *error);
};

#endif // MODELPACK_H
