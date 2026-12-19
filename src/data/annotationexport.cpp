#include "annotationexport.h"

#include <QBuffer>
#include <QColorSpace>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageIOHandler>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrl>
#include <QtCore/private/qzipwriter_p.h>

#include <algorithm>
#include <optional>

namespace {

struct Box {
    int classId;
    double xmin, ymin, xmax, ymax;
};

struct Photo {
    QString path;
    QString name;
    int width = 0;
    int height = 0;
    QList<Box> boxes;
};

// file:// URLs as stored by QML become local paths; content:// URIs stay as they are, which
// QFile opens on Android.
QString toFilePath(const QString &path)
{
    if (path.startsWith(QStringLiteral("file:")))
        return QUrl(path).toLocalFile();
    return path;
}

// QImageReader::size() is the stored size even with autoTransform; swap axes for 90°/270°.
QSize imageSizeUprightLocal(const QString &imagePath)
{
    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    const int transform = int(reader.transformation());
    if (transform == int(QImageIOHandler::TransformationRotate90)
        || transform == int(QImageIOHandler::TransformationMirrorAndRotate90)
        || transform == int(QImageIOHandler::TransformationFlipAndRotate90)
        || transform == int(QImageIOHandler::TransformationRotate270)) {
        size.transpose();
    }
    return size;
}

// Decimals of the normalised YOLO box values
constexpr int yoloDecimals = 6;

// JPEG quality when a photo has to be re-encoded (rotated upright, or unreadable markers)
constexpr int reencodeJpegQuality = 95;
// QImage::save's own default quality, used for lossless PNG
constexpr int defaultSaveQuality = -1;

namespace jpeg {
constexpr uchar markerPrefix = 0xff;
constexpr uchar soi = 0xd8;
constexpr uchar eoi = 0xd9;
constexpr uchar sos = 0xda;
constexpr uchar tem = 0x01;
constexpr uchar rst0 = 0xd0;
constexpr uchar rst7 = 0xd7;
constexpr uchar app0 = 0xe0;
constexpr uchar app2 = 0xe2;
constexpr uchar app14 = 0xee;
constexpr uchar app15 = 0xef;
constexpr uchar com = 0xfe;
constexpr int markerSize = 2;
constexpr int bitsPerByte = 8;
}

bool isJpeg(const QByteArray &bytes)
{
    return bytes.size() >= jpeg::markerSize + 1 && uchar(bytes[0]) == jpeg::markerPrefix
           && uchar(bytes[1]) == jpeg::soi && uchar(bytes[2]) == jpeg::markerPrefix;
}

// APPn segments a decoder needs: APP0 (JFIF), APP2 with an ICC colour profile and APP14 (Adobe
// colour transform). Every other APPn (EXIF with GPS, XMP, IPTC, maker notes) and COM is metadata.
bool keepsAppSegment(uchar marker, const QByteArray &bytes, int payload, int payloadSize)
{
    static const QByteArray iccTag("ICC_PROFILE");
    if (marker == jpeg::app0 || marker == jpeg::app14)
        return true;
    return marker == jpeg::app2 && payloadSize >= iccTag.size() && bytes.mid(payload, iccTag.size()) == iccTag;
}

// Copies the JPEG without metadata segments; the compressed image data is copied byte for byte.
// Returns false for a stream it cannot walk.
bool stripJpegMetadata(const QByteArray &bytes, QByteArray *out)
{
    if (!isJpeg(bytes))
        return false;
    QByteArray result = bytes.left(jpeg::markerSize);
    int pos = jpeg::markerSize;
    while (pos < bytes.size()) {
        if (uchar(bytes[pos]) != jpeg::markerPrefix)
            return false;
        int markerPos = pos;
        while (markerPos < bytes.size() && uchar(bytes[markerPos]) == jpeg::markerPrefix)
            ++markerPos; // fill bytes
        if (markerPos >= bytes.size())
            return false;
        const uchar marker = uchar(bytes[markerPos]);
        if (marker == jpeg::sos || marker == jpeg::eoi) {
            // Image data runs to the first EOI: inside it every 0xff is followed by 0x00 or a
            // marker. Bytes after EOI (a second JPEG with its own EXIF, a motion-photo video)
            // are left out.
            static const QByteArray eoiMarker = QByteArray(1, char(jpeg::markerPrefix)) + char(jpeg::eoi);
            const int eoiPos = marker == jpeg::eoi ? markerPos - 1 : bytes.indexOf(eoiMarker, markerPos);
            const int end = eoiPos < 0 ? bytes.size() : eoiPos + jpeg::markerSize;
            result += char(jpeg::markerPrefix);
            result += bytes.mid(markerPos, end - markerPos);
            *out = result;
            return true;
        }
        if (marker == jpeg::tem || (marker >= jpeg::rst0 && marker <= jpeg::rst7)) {
            result += char(jpeg::markerPrefix);
            result += char(marker);
            pos = markerPos + 1;
            continue;
        }
        const int lengthPos = markerPos + 1;
        if (lengthPos + jpeg::markerSize > bytes.size())
            return false;
        const int length = (int(uchar(bytes[lengthPos])) << jpeg::bitsPerByte) | int(uchar(bytes[lengthPos + 1]));
        if (length < jpeg::markerSize || lengthPos + length > bytes.size())
            return false;
        const bool metadata = marker == jpeg::com
                              || (marker >= jpeg::app0 && marker <= jpeg::app15
                                  && !keepsAppSegment(marker, bytes, lengthPos + jpeg::markerSize,
                                                      length - jpeg::markerSize));
        if (!metadata) {
            result += char(jpeg::markerPrefix);
            result += bytes.mid(markerPos, 1 + length);
        }
        pos = lengthPos + length;
    }
    return false;
}

// A copy of the pixels without the text keys QImage carries over from the source file.
QImage pixelsOnly(const QImage &image)
{
    QImage clean = QImage(image.constBits(), image.width(), image.height(), image.bytesPerLine(),
                          image.format()).copy();
    clean.setColorTable(image.colorTable());
    clean.setColorSpace(image.colorSpace());
    return clean;
}

// The photo as it goes into the export zip: upright and without metadata (EXIF GPS, camera,
// time, XMP, text chunks), because a dataset is meant to be shared. A JPEG that needs no
// rotation keeps its compressed data byte for byte; a rotated JPEG is re-encoded upright; any
// other format is re-encoded losslessly as PNG. *suffix is the file suffix of the result.
bool cleanPhoto(const QByteArray &bytes, QByteArray *out, QString *suffix)
{
    QBuffer source;
    source.setData(bytes);
    source.open(QIODevice::ReadOnly);
    QImageReader reader(&source);
    reader.setAutoTransform(true);
    const bool upright = reader.transformation() == QImageIOHandler::TransformationNone;

    // The stripped copy must still decode; otherwise it is re-encoded like a rotated photo.
    if (isJpeg(bytes) && upright && stripJpegMetadata(bytes, out) && !QImage::fromData(*out).isNull())
        return true;

    const QImage image = reader.read();
    if (image.isNull())
        return false;
    const bool asJpeg = isJpeg(bytes);
    QByteArray encoded;
    QBuffer target(&encoded);
    target.open(QIODevice::WriteOnly);
    if (!pixelsOnly(image).save(&target, asJpeg ? "JPG" : "PNG", asJpeg ? reencodeJpegQuality : defaultSaveQuality))
        return false;
    if (asJpeg && !stripJpegMetadata(encoded, &encoded))
        return false;
    *out = encoded;
    if (!asJpeg)
        *suffix = QStringLiteral("png");
    return true;
}

QString formatNumber(double value)
{
    return QString::number(value, 'f', yoloDecimals);
}

std::optional<Photo> parseVoc(const QByteArray &xml, QString *error)
{
    QDomDocument doc;
    if (!doc.setContent(xml)) {
        *error = QStringLiteral("annotation is not valid XML");
        return std::nullopt;
    }
    const QDomElement root = doc.documentElement();
    Photo photo;
    photo.path = toFilePath(root.firstChildElement(QStringLiteral("path")).text());
    photo.name = QFileInfo(photo.path).fileName();
    if (photo.name.isEmpty())
        photo.name = root.firstChildElement(QStringLiteral("filename")).text();
    if (photo.path.isEmpty()) {
        *error = QStringLiteral("annotation has no photo path");
        return std::nullopt;
    }

    const QDomElement size = root.firstChildElement(QStringLiteral("size"));
    photo.width = size.firstChildElement(QStringLiteral("width")).text().toInt();
    photo.height = size.firstChildElement(QStringLiteral("height")).text().toInt();

    const QDomNodeList objects = root.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.count(); ++i) {
        const QDomElement object = objects.at(i).toElement();
        bool ok = false;
        const int classId = object.firstChildElement(QStringLiteral("name")).text().toInt(&ok);
        if (!ok || classId < 0)
            continue;
        const QDomElement box = object.firstChildElement(QStringLiteral("bndbox"));
        photo.boxes.append({classId,
                            box.firstChildElement(QStringLiteral("xmin")).text().toDouble(),
                            box.firstChildElement(QStringLiteral("ymin")).text().toDouble(),
                            box.firstChildElement(QStringLiteral("xmax")).text().toDouble(),
                            box.firstChildElement(QStringLiteral("ymax")).text().toDouble()});
    }
    return photo;
}

QString jsonString(const QString &text)
{
    // A JSON string literal is also a valid YAML double-quoted scalar.
    const QByteArray json = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

}

namespace AnnotationExport {

Result writeZip(const QString &zipPath, const QList<QByteArray> &vocXmls, const QMap<int, QString> &classNames)
{
    Result result;

    QList<Photo> photos;
    QSet<QString> seenPaths;
    // Later rows win: a photo annotated more than once keeps its latest annotation.
    for (auto it = vocXmls.crbegin(); it != vocXmls.crend(); ++it) {
        QString error;
        std::optional<Photo> photo = parseVoc(*it, &error);
        if (!photo) {
            result.skipped.append(error);
            continue;
        }
        if (seenPaths.contains(photo->path))
            continue;
        seenPaths.insert(photo->path);
        photos.prepend(*photo);
    }

    QZipWriter zip(zipPath);
    if (zip.status() != QZipWriter::NoError) {
        result.error = QStringLiteral("cannot create %1").arg(zipPath);
        return result;
    }
    zip.setCompressionPolicy(QZipWriter::AutoCompress);

    QJsonArray cocoImages;
    QJsonArray cocoAnnotations;
    QSet<int> usedClasses;
    int maxClass = -1;

    for (Photo &photo : photos) {
        QFile file(photo.path);
        if (!file.open(QIODevice::ReadOnly)) {
            result.skipped.append(QStringLiteral("%1: cannot read the photo").arg(photo.name));
            continue;
        }
        const QByteArray bytes = file.readAll();
        if (photo.width <= 0 || photo.height <= 0) {
            const QSize size = imageSizeUprightLocal(photo.path);
            photo.width = size.width();
            photo.height = size.height();
        }
        if (photo.width <= 0 || photo.height <= 0) {
            result.skipped.append(QStringLiteral("%1: unknown photo size").arg(photo.name));
            continue;
        }

        QByteArray cleanBytes;
        QString suffix = QFileInfo(photo.name).suffix();
        if (!cleanPhoto(bytes, &cleanBytes, &suffix)) {
            result.skipped.append(QStringLiteral("%1: cannot remove the photo's metadata").arg(photo.name));
            continue;
        }

        const int imageId = result.images + 1;
        const QString stem = QStringLiteral("%1_%2").arg(imageId).arg(QFileInfo(photo.name).completeBaseName());
        const QString imageName = suffix.isEmpty() ? stem : stem + QLatin1Char('.') + suffix;

        QString yolo;
        for (const Box &box : std::as_const(photo.boxes)) {
            const double xmin = std::clamp(box.xmin, 0.0, double(photo.width));
            const double xmax = std::clamp(box.xmax, 0.0, double(photo.width));
            const double ymin = std::clamp(box.ymin, 0.0, double(photo.height));
            const double ymax = std::clamp(box.ymax, 0.0, double(photo.height));
            const double w = xmax - xmin;
            const double h = ymax - ymin;
            if (w <= 0 || h <= 0)
                continue;

            yolo += QStringLiteral("%1 %2 %3 %4 %5\n")
                        .arg(box.classId)
                        .arg(formatNumber((xmin + w / 2) / photo.width), formatNumber((ymin + h / 2) / photo.height),
                             formatNumber(w / photo.width), formatNumber(h / photo.height));
            cocoAnnotations.append(QJsonObject{{"id", result.boxes + 1},
                                               {"image_id", imageId},
                                               {"category_id", box.classId},
                                               {"bbox", QJsonArray{xmin, ymin, w, h}},
                                               {"area", w * h},
                                               {"iscrowd", 0}});
            usedClasses.insert(box.classId);
            maxClass = std::max(maxClass, box.classId);
            ++result.boxes;
        }

        zip.addFile(QStringLiteral("images/") + imageName, cleanBytes);
        zip.addFile(QStringLiteral("labels/") + stem + QStringLiteral(".txt"), yolo.toUtf8());
        cocoImages.append(QJsonObject{{"id", imageId},
                                      {"file_name", QStringLiteral("images/") + imageName},
                                      {"width", photo.width},
                                      {"height", photo.height}});
        ++result.images;
    }

    auto nameOf = [&](int id) {
        const QString name = classNames.value(id);
        return name.isEmpty() ? QStringLiteral("class_%1").arg(id) : name;
    };

    QList<int> categoryIds(usedClasses.cbegin(), usedClasses.cend());
    std::sort(categoryIds.begin(), categoryIds.end());
    QJsonArray categories;
    for (int id : std::as_const(categoryIds))
        categories.append(QJsonObject{{"id", id}, {"name", nameOf(id)}});
    const QJsonObject coco{{"images", cocoImages}, {"annotations", cocoAnnotations}, {"categories", categories}};
    zip.addFile(QStringLiteral("annotations.json"), QJsonDocument(coco).toJson(QJsonDocument::Indented));

    // YOLO class indices must cover 0..max, so every id up to the largest used one gets a name.
    QString yaml = QStringLiteral("path: .\ntrain: images\nval: images\nnames:\n");
    for (int id = 0; id <= maxClass; ++id)
        yaml += QStringLiteral("  %1: %2\n").arg(id).arg(jsonString(nameOf(id)));
    zip.addFile(QStringLiteral("data.yaml"), yaml.toUtf8());

    zip.close();
    if (zip.status() != QZipWriter::NoError) {
        result.error = QStringLiteral("writing %1 failed").arg(zipPath);
        QFile::remove(zipPath);
    }
    return result;
}

}
