// Runs OnnxDetector on each image given on the command line and prints one JSON document:
// usage: detector-cli [--pack <model pack dir>] <image>...
// [{"image": "<file name>", "width": ..., "height": ..., "detections": [...]}, ...]
// Images are processed in the order given; detections keep the detector's order.

#include "onnxdetector.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include <cstdio>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QStringList images = app.arguments().mid(1);
    if (images.size() >= 2 && images.first() == QStringLiteral("--pack")) {
        OnnxDetector::setPackDir(images.at(1));
        images = images.mid(2);
    }
    if (images.isEmpty()) {
        fprintf(stderr, "usage: detector-cli [--pack <model pack dir>] <image>...\n");
        return 2;
    }

    QJsonArray results;
    int failures = 0;
    for (const QString &path : images) {
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QImage image = reader.read();
        if (image.isNull()) {
            fprintf(stderr, "cannot read image: %s\n", qPrintable(path));
            ++failures;
            continue;
        }
        QJsonArray detections;
        for (const QVariantMap &prediction : OnnxDetector::recognizeImage(image))
            detections.append(QJsonObject::fromVariantMap(prediction));
        if (!OnnxDetector::lastError().isEmpty()) {
            fprintf(stderr, "%s\n", qPrintable(OnnxDetector::lastError()));
            return 1;
        }
        results.append(QJsonObject{{"image", QFileInfo(path).fileName()},
                                   {"width", image.width()},
                                   {"height", image.height()},
                                   {"detections", detections}});
    }

    QTextStream(stdout) << QJsonDocument(results).toJson(QJsonDocument::Indented);
    return failures ? 1 : 0;
}
