#ifndef CLOUDRECOGNIZER_H
#define CLOUDRECOGNIZER_H

#include "modelpack.h"

#include <QHash>
#include <QImage>
#include <QList>
#include <QString>
#include <QVariantMap>

#include <functional>

// Recognition by a cloud model pack (ModelPack::cloud): sends the photo to the server and waits
// for the answer. Blocks, so call it on a worker thread.
namespace CloudRecognizer {

struct Result {
    // As OnnxDetector::recognizeImage: x, y (box centre), width, height in photo pixels,
    // confidence and class
    QList<QVariantMap> predictions;
    QHash<int, QString> classNames; // the names the server gave the classes it found
    QString error;                  // why nothing could be recognised; empty on success
    bool dropped = false;           // stillWanted() said no: nothing was sent, nothing to tell
};

// stillWanted() is called right before the photo is sent: false (consent withdrawn, pack
// switched) sends nothing.
Result recognize(const QImage &image, const ModelPack &pack, const QString &apiKey,
                 const std::function<bool()> &stillWanted);

// Forgets which keys servers refused, for example after the user saves a key again
void forgetRefusedKeys();

// Aborts the request in flight and makes later calls return at once, so quitting does not wait
// for the server and queued photos are not sent after the window has closed
void cancelAll();

}

#endif // CLOUDRECOGNIZER_H
