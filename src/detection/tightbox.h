#ifndef TIGHTBOX_H
#define TIGHTBOX_H

#include <optional>

#include <QList>
#include <QRectF>

// Which of the objects a model found is the one a person drew around
namespace TightBox {

// How much of the drawn box's size is added on each side of what the model looks at
inline constexpr double cropMargin = 0.25;
// A drawn box is loose, so the object may cover well under half of it
inline constexpr double minOverlap = 0.4; // intersection over union
// Somebody drawing around an object encloses it, give or take
inline constexpr double minInside = 0.8;
// A box drawn with a wide margin: taken only when nothing fits by overlap, and then only an
// object that fills this much of the box and stands near its middle
inline constexpr double looseCover = 0.2;
inline constexpr double looseOffCentre = 0.15; // of the box's size, from centre to centre
// What the model is less sure of than for a whole photo: taken only when nothing it is sure of
// fits, and then only an object closer to the middle
inline constexpr float unsureConfidence = 0.17f;
inline constexpr double unsureCover = 0.1;
inline constexpr double unsureOffCentre = 0.1;
// Closer than this there is nothing to tighten
inline constexpr double sameOverlap = 0.98;

inline double area(const QRectF &rect)
{
    return rect.width() * rect.height();
}

// The share of the two boxes together that they have in common
inline double overlapOf(const QRectF &first, const QRectF &second)
{
    const double common = area(first.intersected(second));
    return common <= 0 ? 0 : common / (area(first) + area(second) - common);
}

// The object nearest the middle of the drawn box that fills enough of it
inline std::optional<QRectF> nearMiddle(const QRectF &drawn, const QList<QRectF> &found, double cover,
                                        double offCentre)
{
    std::optional<QRectF> best;
    double bestScore = 0;
    for (const QRectF &object : found) {
        const double common = area(drawn.intersected(object));
        if (common <= 0 || common < minInside * area(object) || common < cover * area(drawn))
            continue;
        const QPointF away = object.center() - drawn.center();
        const double off = qMax(qAbs(away.x()) / drawn.width(), qAbs(away.y()) / drawn.height());
        const double score = overlapOf(drawn, object) * (1 - 2 * off);
        if (off <= offCentre && score > bestScore) {
            best = object;
            bestScore = score;
        }
    }
    return best;
}

inline bool alreadyTight(const QRectF &drawn, const QList<QRectF> &found)
{
    for (const QRectF &object : found) {
        if (overlapOf(drawn, object) >= sameOverlap)
            return true;
    }
    return false;
}

// `found` is what the model is sure of, `unsure` what it saw with less confidence
inline std::optional<QRectF> choose(const QRectF &drawn, const QList<QRectF> &found,
                                    const QList<QRectF> &unsure = {})
{
    if (alreadyTight(drawn, found))
        return std::nullopt;
    std::optional<QRectF> best;
    double bestOverlap = 0;
    for (const QRectF &object : found) {
        const double common = area(drawn.intersected(object));
        if (common <= 0 || common < minInside * area(object))
            continue;
        const double overlap = overlapOf(drawn, object);
        if (overlap >= minOverlap && overlap > bestOverlap) {
            best = object;
            bestOverlap = overlap;
        }
    }
    if (!best)
        best = nearMiddle(drawn, found, looseCover, looseOffCentre);
    if (!best && !alreadyTight(drawn, unsure))
        best = nearMiddle(drawn, unsure, unsureCover, unsureOffCentre);
    return best;
}

} // namespace TightBox

#endif // TIGHTBOX_H
