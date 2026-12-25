#ifndef FINGERPRINTER_H
#define FINGERPRINTER_H

#include <QImage>
#include <QRectF>
#include <QString>

#include "examplestore.h"

// Turns the object in a box into a fingerprint: numbers that are close for objects that look alike
class Fingerprinter
{
public:
    virtual ~Fingerprinter() = default;

    // Names the model and everything that changes its numbers (weights, input size, cropping).
    // Fingerprints are compared only under the same id.
    virtual QString modelId() const = 0;

    // The fingerprint of the part of the photo inside the box, in pixels; empty when it failed
    virtual Fingerprint fingerprint(const QImage &photo, const QRectF &box) = 0;
};

#endif // FINGERPRINTER_H
