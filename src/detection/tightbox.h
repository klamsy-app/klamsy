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
// Closer than this there is nothing to tighten
inline constexpr double sameOverlap = 0.98;

inline double area(const QRectF &rect)
{
    return rect.width() * rect.height();
}

inline std::optional<QRectF> choose(const QRectF &drawn, const QList<QRectF> &found)
{
    std::optional<QRectF> best;
    std::optional<QRectF> central;
    double bestOverlap = 0;
    double bestCentral = 0;
    for (const QRectF &object : found) {
        const double common = area(drawn.intersected(object));
        if (common <= 0 || common < minInside * area(object))
            continue;
        const double overlap = common / (area(drawn) + area(object) - common);
        if (overlap >= minOverlap && overlap > bestOverlap) {
            best = object;
            bestOverlap = overlap;
        }
        const QPointF away = object.center() - drawn.center();
        const double offCentre = qMax(qAbs(away.x()) / drawn.width(), qAbs(away.y()) / drawn.height());
        const double score = overlap * (1 - 2 * offCentre);
        if (common >= looseCover * area(drawn) && offCentre <= looseOffCentre && score > bestCentral) {
            central = object;
            bestCentral = score;
        }
    }
    if (bestOverlap >= sameOverlap)
        return std::nullopt;
    return best ? best : central;
}

} // namespace TightBox

#endif // TIGHTBOX_H
