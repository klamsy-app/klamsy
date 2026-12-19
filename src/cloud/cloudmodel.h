#ifndef CLOUDMODEL_H
#define CLOUDMODEL_H

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSize>
#include <QString>
#include <QUrl>

#include <optional>

// A model pack whose model runs on a server instead of the device: Roboflow, Ultralytics, or
// any HTTP endpoint described in the manifest's "cloud" section
// (docs/reference/cloud-packs.md). This file builds the request and reads the response;
// CloudRecognizer sends it. No network here, so the desktop unit test covers it.
struct CloudModel {
    // The longest side, in pixels, of the photo sent; boxes are scaled back to the photo. Keeps a
    // request under Ultralytics' 4.5 MB limit.
    static constexpr int maxSentSide = 1280;
    static constexpr int jpegQuality = 90;

    enum class Body {
        Base64,    // the JPEG as base64 text (Roboflow)
        Json,      // a JSON object (`json`) in which the string "{image}" is the JPEG as base64 (Roboflow Workflows)
        Multipart, // multipart/form-data with the JPEG in `fileField` (Ultralytics)
        Jpeg,      // the raw JPEG bytes
    };
    enum class Box {
        Centre,  // centre x, y, width, height
        Corners, // x1, y1, x2, y2
    };
    enum class Units {
        Pixels,    // of the photo sent
        Fractions, // 0..1 of the photo sent
    };

    QString service;   // "roboflow", "roboflow-workflow", "ultralytics" or "http"
    QString url;       // may hold {model}
    QString model;     // e.g. "my-project/3" for Roboflow
    QString keyHeader = QStringLiteral("Authorization");
    QString keyPrefix = QStringLiteral("Bearer ");
    Body body = Body::Multipart;
    QString fileField = QStringLiteral("file");
    QJsonObject json; // Body::Json: the body, with "{image}" where the photo goes
    // Extra query or form values; {confidence} and {iou} (0..1) and {confidence100} and
    // {iou100} (0..100) are replaced with the pack's thresholds
    QList<QPair<QString, QString>> query;
    QList<QPair<QString, QString>> form;

    // Where the boxes are in the response, as a dotted path ("images.0.results"), and the
    // dotted path of each value inside one box
    QString list = QStringLiteral("predictions");
    Box box = Box::Centre;
    Units units = Units::Pixels;
    QString x = QStringLiteral("x"), y = QStringLiteral("y");
    QString width = QStringLiteral("width"), height = QStringLiteral("height");
    QString x1 = QStringLiteral("x1"), y1 = QStringLiteral("y1"), x2 = QStringLiteral("x2"), y2 = QStringLiteral("y2");
    QString score = QStringLiteral("confidence");
    QString classId = QStringLiteral("class_id"); // the class id the app stores
    QString className;                           // optional: a name the app shows for that id

    // The URL photos are sent to, and its host as the user is shown it and agrees to: in ASCII
    // (punycode), so a look-alike letter from another alphabet cannot pass for a known host, with
    // the port when the URL names one, IPv6 in brackets
    QUrl endpoint() const;
    QString host() const;

    // The thresholds the server accepts; the app filters by the pack's own afterwards
    float minServerConfidence = 0.f;
    float maxServerIou = 1.f;

    // Reads the manifest's "cloud" section. std::nullopt and *error when it is invalid.
    static std::optional<CloudModel> fromManifest(const QJsonObject &cloud, QString *error);

    struct Request {
        QUrl url;
        QList<QPair<QByteArray, QByteArray>> headers;
        QByteArray body;
    };
    // The request for one photo, already encoded as JPEG
    Request request(const QByteArray &jpeg, float confidence, float iou, const QString &apiKey) const;

    struct Detection {
        float x, y, width, height; // centre and size, in pixels of the photo
        float confidence;
        int classId;
        QString className;
    };
    // The boxes in a response, scaled from the photo sent (`sent`) to the photo (`photo`).
    // std::nullopt and *error when the response is not what the manifest describes.
    std::optional<QList<Detection>> parse(const QByteArray &response, QSize sent, QSize photo, QString *error) const;
};

#endif // CLOUDMODEL_H
