#ifndef CLOUDWIZARD_H
#define CLOUDWIZARD_H

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

// Turns the answers of the "Add a cloud pack" wizard into a pack manifest. No GUI dependency, so
// the desktop unit test can use it. The API key is not part of the manifest.
namespace CloudWizard {

struct Answers {
    QString service;      // "roboflow", "roboflow-workflow", "ultralytics" or "http"
    QString name;         // shown in the pack list; empty: made from the service and the model
    QString model;        // the service's model id; for "http" it only fills {model} in url
    QString url;          // "http" only
    QString body;         // "http" only: "multipart", "base64", "json" or "jpeg"; empty: the default
    QString keyHeader;    // "http" only: the header the key goes in; empty: the default
    QString responseList; // where the boxes are in the answer; empty: the service's default
    QString classNames;   // optional, see parseClassNames; empty: the names the server gives
};

// A class names text from the wizard, one class per line. Either `id = name` on every line (for
// example `16 = helmet`), or just `name` on every line, which gets the ids 0, 1, 2, ... in order (the
// YOLO `names` list). Blank lines and lines starting with '#' are ignored. The result is a
// manifest "labels" object ({"16": "helmet"}), empty for an empty text; or std::nullopt and *error
// (with the line number).
std::optional<QJsonObject> parseClassNames(const QString &text, QString *error);

// The id a name gives a pack: lowercase letters, digits, '.', '_' and '-', at most
// PackLibrary's limit, and different from every id in takenIds.
QString makeId(const QString &name, const QStringList &takenIds);

// The manifest for the answers, with the pack's id taken from its name (see makeId), or
// std::nullopt and *error (a message the user can read) when an answer is not usable.
std::optional<QJsonObject> buildManifest(const Answers &answers, const QStringList &takenIds, QString *error);

}

#endif // CLOUDWIZARD_H
