#ifndef DETECTIONMERGE_H
#define DETECTIONMERGE_H

#include <algorithm>

#include <QList>
#include <QRectF>
#include <QSet>
#include <QVariantMap>

// Puts together what several models of a project found on one photo
namespace DetectionMerge {

// Two models' boxes of one class that overlap this much are the same object
inline constexpr double sameObjectOverlap = 0.5; // intersection over union

// What a box a person drew, changed or confirmed is saved with; a model's box has less
inline constexpr double personConfidence = 1.0;

inline const QString sourceKey = QStringLiteral("source"); // the pack that found a box

inline QRectF boxOf(const QVariantMap &prediction)
{
    const double width = prediction.value(QStringLiteral("width")).toDouble();
    const double height = prediction.value(QStringLiteral("height")).toDouble();
    return QRectF(prediction.value(QStringLiteral("x")).toDouble() - width / 2,
                  prediction.value(QStringLiteral("y")).toDouble() - height / 2, width, height);
}

inline double overlap(const QRectF &first, const QRectF &second)
{
    const QRectF common = first.intersected(second);
    const double shared = common.width() * common.height();
    const double total = first.width() * first.height() + second.width() * second.height() - shared;
    return total > 0 ? shared / total : 0;
}

// One box for each object: where two models see the same class in the same place, the surer
// box stays. Different classes may overlap, and one model's own boxes are all kept, since it
// has already told its objects apart. The class numbers are the project's.
inline QList<QVariantMap> merged(QList<QVariantMap> predictions)
{
    std::stable_sort(predictions.begin(), predictions.end(), [](const QVariantMap &a, const QVariantMap &b) {
        const double first = a.value(QStringLiteral("confidence")).toDouble();
        const double second = b.value(QStringLiteral("confidence")).toDouble();
        if (first != second)
            return first > second;
        // A person's box, which no model is the source of, goes before a model's as sure
        return a.value(sourceKey).toString().isEmpty() && !b.value(sourceKey).toString().isEmpty();
    });
    QList<QVariantMap> kept;
    QList<QSet<QString>> seenBy; // the models that found each kept box
    for (const QVariantMap &prediction : std::as_const(predictions)) {
        const QString source = prediction.value(sourceKey).toString();
        int same = -1;
        double best = sameObjectOverlap;
        for (int i = 0; i < kept.size(); ++i) {
            if (seenBy.at(i).contains(source)
                || kept.at(i).value(QStringLiteral("class")).toString()
                       != prediction.value(QStringLiteral("class")).toString())
                continue;
            const double shared = overlap(boxOf(kept.at(i)), boxOf(prediction));
            if (shared >= best) {
                same = i;
                best = shared;
            }
        }
        if (same < 0) {
            kept.append(prediction);
            seenBy.append({source});
        } else {
            seenBy[same].insert(source);
        }
    }
    return kept;
}

} // namespace DetectionMerge

#endif // DETECTIONMERGE_H
