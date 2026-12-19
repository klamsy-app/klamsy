#include "annotationexport.h"

#include <QBuffer>
#include <QColor>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSize>
#include <QTemporaryDir>
#include <QTest>
#include <QtCore/private/qzipreader_p.h>

namespace {

QByteArray voc(const QString &path, int width, int height, const QList<QList<double>> &boxes)
{
    QString objects;
    for (const QList<double> &b : boxes) {
        objects += QStringLiteral("<object><name>%1</name><bndbox><xmin>%2</xmin><xmax>%3</xmax>"
                                  "<ymin>%4</ymin><ymax>%5</ymax></bndbox></object>")
                       .arg(int(b[0])).arg(b[1]).arg(b[2]).arg(b[3]).arg(b[4]);
    }
    return QStringLiteral("<annotation><filename>x.jpg</filename><path>%1</path>"
                          "<size><width>%2</width><height>%3</height><depth>3</depth></size>%4</annotation>")
        .arg(path).arg(width).arg(height).arg(objects)
        .toUtf8();
}

QByteArray jpegWithOrientation6(int storedW, int storedH)
{
    QImage img(storedW, storedH, QImage::Format_RGB32);
    for (int y = 0; y < storedH; ++y) {
        for (int x = 0; x < storedW; ++x)
            img.setPixelColor(x, y, x < storedW / 2 ? QColor(220, 20, 20) : QColor(20, 20, 220));
    }
    QByteArray bareJpeg;
    {
        QBuffer buffer(&bareJpeg);
        buffer.open(QIODevice::WriteOnly);
        img.save(&buffer, "JPG", 95);
    }
    // Minimal big-endian TIFF APP1: one IFD entry, tag Orientation (0x0112) = 6.
    static const uchar app1[] = {
        0xff, 0xe1, 0x00, 0x22, 'E', 'x', 'i', 'f', 0x00, 0x00, 0x4d, 0x4d, 0x00, 0x2a, 0x00, 0x00,
        0x00, 0x08, 0x00, 0x01, 0x01, 0x12, 0x00, 0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x06, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00};
    return bareJpeg.left(2) + QByteArray(reinterpret_cast<const char *>(app1), int(sizeof(app1)))
           + bareJpeg.mid(2);
}

QByteArray bareJpeg(int width, int height)
{
    QImage img(width, height, QImage::Format_RGB32);
    img.fill(QColor(30, 120, 60));
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    img.save(&buffer, "JPG", 95);
    return bytes;
}

// A JPEG segment: marker, big-endian length (payload + 2), payload.
QByteArray segment(uchar marker, const QByteArray &payload)
{
    const int length = payload.size() + 2;
    QByteArray out;
    out += char(0xff);
    out += char(marker);
    out += char(length >> 8);
    out += char(length & 0xff);
    return out + payload;
}

}

class TestAnnotationExport : public QObject
{
    Q_OBJECT

private slots:
    void exportsYoloAndCoco()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString photoA = dir.filePath(QStringLiteral("a.png"));
        const QString photoB = dir.filePath(QStringLiteral("b.png"));
        QVERIFY(QImage(200, 100, QImage::Format_RGB32).save(photoA));
        QVERIFY(QImage(50, 50, QImage::Format_RGB32).save(photoB));

        const QList<QByteArray> xmls{
            voc(photoA, 200, 100, {{19, 0, 10, 0, 10}}),                     // replaced by the later row
            voc(QUrl::fromLocalFile(photoB).toString(), 0, 0, {{2, 10, 30, 20, 40}}), // file:// path, size from the photo
            voc(dir.filePath(QStringLiteral("missing.png")), 10, 10, {{1, 1, 2, 1, 2}}),
            voc(photoA, 200, 100, {{3, 50, 150, 25, 75},    // centred box
                                   {5, -20, 20, 90, 120},   // clipped to the photo
                                   {7, 250, 300, 10, 20}}), // fully outside: skipped
            QByteArray("not xml"),
        };
        const QString zipPath = dir.filePath(QStringLiteral("out.zip"));
        const AnnotationExport::Result result =
            AnnotationExport::writeZip(zipPath, xmls, {{3, QStringLiteral("vest \"2\"")}, {2, QStringLiteral("каска")}});

        QVERIFY(result.error.isEmpty());
        QCOMPARE(result.images, 2);
        QCOMPARE(result.boxes, 3);
        QCOMPARE(result.skipped.size(), 2); // the missing photo and the invalid XML

        QZipReader zip(zipPath);
        QCOMPARE(zip.status(), QZipReader::NoError);
        QStringList files;
        for (const QZipReader::FileInfo &info : zip.fileInfoList())
            files.append(info.filePath);
        files.sort();
        QCOMPARE(files, (QStringList{"annotations.json", "data.yaml", "images/1_b.png", "images/2_a.png",
                                     "labels/1_b.txt", "labels/2_a.txt"}));

        QCOMPARE(QString::fromUtf8(zip.fileData(QStringLiteral("labels/1_b.txt"))),
                 QStringLiteral("2 0.400000 0.600000 0.400000 0.400000\n"));
        QCOMPARE(QString::fromUtf8(zip.fileData(QStringLiteral("labels/2_a.txt"))),
                 QStringLiteral("3 0.500000 0.500000 0.500000 0.500000\n"
                                "5 0.050000 0.950000 0.100000 0.100000\n"));

        const QString yaml = QString::fromUtf8(zip.fileData(QStringLiteral("data.yaml")));
        QVERIFY(yaml.startsWith(QStringLiteral("path: .\ntrain: images\nval: images\nnames:\n")));
        QVERIFY(yaml.contains(QStringLiteral("  0: \"class_0\"\n")));
        QVERIFY(yaml.contains(QStringLiteral("  2: \"каска\"\n")));
        QVERIFY(yaml.contains(QStringLiteral("  3: \"vest \\\"2\\\"\"\n")));
        QVERIFY(yaml.endsWith(QStringLiteral("  5: \"class_5\"\n")));

        const QJsonObject coco = QJsonDocument::fromJson(zip.fileData(QStringLiteral("annotations.json"))).object();
        const QJsonArray images = coco.value(QStringLiteral("images")).toArray();
        QCOMPARE(images.size(), 2);
        QCOMPARE(images.at(0).toObject().value(QStringLiteral("width")).toInt(), 50);
        QCOMPARE(images.at(1).toObject().value(QStringLiteral("file_name")).toString(), QStringLiteral("images/2_a.png"));
        const QJsonArray annotations = coco.value(QStringLiteral("annotations")).toArray();
        QCOMPARE(annotations.size(), 3);
        const QJsonObject clipped = annotations.at(2).toObject();
        QCOMPARE(clipped.value(QStringLiteral("image_id")).toInt(), 2);
        QCOMPARE(clipped.value(QStringLiteral("category_id")).toInt(), 5);
        const QJsonArray bbox = clipped.value(QStringLiteral("bbox")).toArray();
        QCOMPARE(bbox.size(), 4);
        QCOMPARE(bbox.at(0).toDouble(), 0.0);
        QCOMPARE(bbox.at(1).toDouble(), 90.0);
        QCOMPARE(bbox.at(2).toDouble(), 20.0);
        QCOMPARE(bbox.at(3).toDouble(), 10.0);
        QCOMPARE(clipped.value(QStringLiteral("area")).toDouble(), 200.0);
        const QJsonArray categories = coco.value(QStringLiteral("categories")).toArray();
        QCOMPARE(categories.size(), 3);
        QCOMPARE(categories.at(0).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("каска"));
    }

    void exportDropsJpegMetadataAndKeepsImageData()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray bare = bareJpeg(64, 32);
        const QByteArray exif = segment(0xe1, QByteArray("Exif") + QByteArray(2, '\0') + "GPSLatitude 48.4647 GPSLongitude 35.0462");
        const QByteArray xmp = segment(0xe1, QByteArray("http://ns.adobe.com/xap/1.0/") + '\0' + "<x:xmpmeta/>");
        const QByteArray comment = segment(0xfe, QByteArray("owner secret"));
        // Phones append data after the image: a second JPEG with its own EXIF, or a video.
        const QByteArray trailer = bare.left(2) + exif + bare.mid(2) + QByteArray("ftypmp42 motion photo");
        const QByteArray tagged = bare.left(2) + exif + xmp + comment + bare.mid(2) + trailer;
        const QString photo = dir.filePath(QStringLiteral("tagged.jpg"));
        {
            QFile file(photo);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.write(tagged) == tagged.size());
        }

        const QString zipPath = dir.filePath(QStringLiteral("out.zip"));
        const AnnotationExport::Result result = AnnotationExport::writeZip(zipPath, {voc(photo, 64, 32, {})}, {});
        QVERIFY(result.error.isEmpty());
        QCOMPARE(result.images, 1);

        QZipReader zip(zipPath);
        const QByteArray exported = zip.fileData(QStringLiteral("images/1_tagged.jpg"));
        QVERIFY(!exported.contains("Exif"));
        QVERIFY(!exported.contains("GPS"));
        QVERIFY(!exported.contains("xmpmeta"));
        QVERIFY(!exported.contains("owner secret"));
        QVERIFY(!exported.contains("motion photo"));
        // Only the metadata segments go: the rest is the original file byte for byte.
        QCOMPARE(exported, bare);
    }

    void exportDropsPngText()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QImage image(40, 20, QImage::Format_RGB32);
        image.fill(QColor(200, 200, 40));
        image.setText(QStringLiteral("Location"), QStringLiteral("GPS 48.4647 35.0462"));
        const QString photo = dir.filePath(QStringLiteral("tagged.png"));
        QVERIFY(image.save(photo));
        {
            QFile file(photo);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(file.readAll().contains("GPS"));
        }

        const QString zipPath = dir.filePath(QStringLiteral("out.zip"));
        const AnnotationExport::Result result = AnnotationExport::writeZip(zipPath, {voc(photo, 40, 20, {})}, {});
        QVERIFY(result.error.isEmpty());

        QZipReader zip(zipPath);
        const QByteArray exported = zip.fileData(QStringLiteral("images/1_tagged.png"));
        QVERIFY(!exported.isEmpty());
        QVERIFY(!exported.contains("GPS"));
        QImage decoded;
        QVERIFY(decoded.loadFromData(exported, "PNG"));
        QCOMPARE(decoded.size(), QSize(40, 20));
        QCOMPARE(decoded.pixelColor(5, 5), QColor(200, 200, 40));
    }

    void reportsUnwritableZip()
    {
        const AnnotationExport::Result result =
            AnnotationExport::writeZip(QStringLiteral("/nonexistent-dir/out.zip"), {}, {});
        QVERIFY(!result.error.isEmpty());
    }

    void orientation6ExportUsesUprightSize()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        constexpr int storedW = 80;
        constexpr int storedH = 40;
        const QString photo = dir.filePath(QStringLiteral("oriented.jpg"));
        {
            QFile file(photo);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.write(jpegWithOrientation6(storedW, storedH)) > 0);
        }
        QImageReader storedReader(photo);
        QCOMPARE(storedReader.size(), QSize(storedW, storedH));

        // VOC size 0 forces the export size fallback (QImageReader path).
        const QString zipPath = dir.filePath(QStringLiteral("out.zip"));
        const AnnotationExport::Result result =
            AnnotationExport::writeZip(zipPath, {voc(photo, 0, 0, {})}, {});
        QVERIFY(result.error.isEmpty());
        QCOMPARE(result.images, 1);

        QZipReader zip(zipPath);
        QCOMPARE(zip.status(), QZipReader::NoError);
        const QJsonObject coco =
            QJsonDocument::fromJson(zip.fileData(QStringLiteral("annotations.json"))).object();
        const QJsonArray images = coco.value(QStringLiteral("images")).toArray();
        QCOMPARE(images.size(), 1);
        // Orientation=6: upright is storedH × storedW. Without autoTransform this would be 80×40.
        QCOMPARE(images.at(0).toObject().value(QStringLiteral("width")).toInt(), storedH);
        QCOMPARE(images.at(0).toObject().value(QStringLiteral("height")).toInt(), storedW);

        // The exported photo is turned upright and carries no orientation tag to turn it again.
        const QByteArray exported = zip.fileData(QStringLiteral("images/1_oriented.jpg"));
        QVERIFY(!exported.contains("Exif"));
        QImage upright;
        QVERIFY(upright.loadFromData(exported, "JPG"));
        QCOMPARE(upright.size(), QSize(storedH, storedW));
    }
};

QTEST_GUILESS_MAIN(TestAnnotationExport)
#include "tst_annotationexport.moc"
