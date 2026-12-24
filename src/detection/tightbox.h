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
// Closer than this there is nothing to tighten
inline constexpr double sameOverlap = 0.98;

inline double area(const QRectF &rect)
{
    return rect.width() * rect.height();
}

inline std::optional<QRectF> choose(const QRectF &drawn, const QList<QRectF> &found)
{
    std::optional<QRectF> best;
    double bestOverlap = 0;
    for (const QRectF &object : found) {
        const double common = area(drawn.intersected(object));
        if (common <= 0 || common < minInside * area(object))
            continue;
        const double overlap = common / (area(drawn) + area(object) - common);
        if (overlap >= minOverlap && overlap > bestOverlap) {
            best = object;
            bestOverlap = overlap;
        }
    }
    if (bestOverlap >= sameOverlap)
        return std::nullopt;
    return best;
}

} // namespace TightBox

#endif // TIGHTBOX_H
