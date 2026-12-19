#ifndef ANNOTATIONEXPORT_H
#define ANNOTATIONEXPORT_H

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

// Exports the app's annotations (Pascal VOC XML, as stored in the Annotations table) to one zip
// that both YOLO and COCO tools can read:
//
//   images/<n>_<photo name>   the photos, upright and without metadata (EXIF GPS, XMP, text)
//   labels/<n>_<photo>.txt    YOLO: "<class> <cx> <cy> <w> <h>", normalised to 0..1
//   data.yaml                 YOLO dataset file; class index = the app's class id
//   annotations.json          COCO: images, annotations (bbox = [x, y, w, h] in pixels), categories
//
// Boxes are clipped to the photo; boxes with no area left are skipped.
namespace AnnotationExport {

struct Result {
    int images = 0;
    int boxes = 0;
    QStringList skipped; // photos left out, with the reason
    QString error;       // set when no zip was written
};

// classNames maps the app's class id to its display name; ids without a name are exported as
// "class_<id>".
Result writeZip(const QString &zipPath, const QList<QByteArray> &vocXmls, const QMap<int, QString> &classNames);

}

#endif // ANNOTATIONEXPORT_H
