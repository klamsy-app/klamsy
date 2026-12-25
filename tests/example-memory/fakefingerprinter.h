#ifndef FAKEFINGERPRINTER_H
#define FAKEFINGERPRINTER_H

#include "fingerprinter.h"

// Stands in for a model: the fingerprint is the average colour inside the box
class FakeFingerprinter : public Fingerprinter
{
public:
    QString modelId() const override { return QStringLiteral("average-colour"); }

    ExampleMatch::Scale scale() const override { return {0.5, 0.2, 0.1, {{0.5, 0.5}, {1.0, 0.9}}, {{0.5, 0.2}}}; }

    Fingerprint fingerprint(const QImage &photo, const QRectF &box) override
    {
        const QRect part = box.toAlignedRect().intersected(photo.rect());
        if (part.isEmpty())
            return {};
        Fingerprint sums(3, 0.0f);
        for (int y = part.top(); y <= part.bottom(); ++y) {
            for (int x = part.left(); x <= part.right(); ++x) {
                const QColor colour = photo.pixelColor(x, y);
                sums[0] += colour.redF();
                sums[1] += colour.greenF();
                sums[2] += colour.blueF();
            }
        }
        for (float &sum : sums)
            sum /= float(part.width() * part.height());
        return sums;
    }
};

#endif // FAKEFINGERPRINTER_H
