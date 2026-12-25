#ifndef FINGERPRINTMODEL_H
#define FINGERPRINTMODEL_H

#include <array>
#include <optional>
#include <vector>

#include <QByteArray>
#include <QImage>
#include <QRectF>
#include <QString>

#include "examplematch.h"

// The description of a fingerprint model, fingerprint.json in the model's folder: everything the
// app has to know about the model, so that another one is a matter of files. All keys:
// docs/reference/fingerprint-model.md
struct FingerprintModel
{
    static constexpr int channels = 3;
    static constexpr int maxInputSize = 2048;
    using Colour = std::array<float, channels>; // red, green, blue

    QString modelPath;
    QByteArray sha256;  // of the model file, lower-case hex
    int inputSize = 0;  // the model takes a square of this many pixels
    Colour mean{}, std{}; // of colours from 0 to 1
    Colour pad{};       // around a box that is not square, from 0 to 255
    QString output;     // the output to read; empty: the first
    ExampleMatch::Scale scale;
    QString id;         // changes with the file and with all that changes its numbers

    static QString descriptionFile() { return QStringLiteral("fingerprint.json"); }

    // Reads the description in dir. Nothing, and *error says why, when it or the model file is
    // missing or a value makes no sense.
    static std::optional<FingerprintModel> load(const QString &dir, QString *error);

    // The model's input for the part of the photo in the box: the box padded to a square, resized
    // with a bicubic filter as Pillow does it, normalised, one channel after another. Empty when
    // the box has no part of the photo.
    std::vector<float> inputOf(const QImage &photo, const QRectF &box) const;
};

#endif // FINGERPRINTMODEL_H
