#include "detectionselect.h"

#include <algorithm>
#include <cmath>

namespace {

using Config = DetectorConfig;

} // namespace

float detectorBoxIou(const DetectorBox &a, const DetectorBox &b)
{
    const float left = std::max(a.x - a.width / 2, b.x - b.width / 2);
    const float top = std::max(a.y - a.height / 2, b.y - b.height / 2);
    const float right = std::min(a.x + a.width / 2, b.x + b.width / 2);
    const float bottom = std::min(a.y + a.height / 2, b.y + b.height / 2);
    const float intersection = std::max(right - left, 0.f) * std::max(bottom - top, 0.f);
    const float uni = a.width * a.height + b.width * b.height - intersection;
    return uni > 0 ? intersection / uni : 0.f;
}

float detectorBoxContainment(const DetectorBox &a, const DetectorBox &b)
{
    const float left = std::max(a.x - a.width / 2, b.x - b.width / 2);
    const float top = std::max(a.y - a.height / 2, b.y - b.height / 2);
    const float right = std::min(a.x + a.width / 2, b.x + b.width / 2);
    const float bottom = std::min(a.y + a.height / 2, b.y + b.height / 2);
    const float intersection = std::max(right - left, 0.f) * std::max(bottom - top, 0.f);
    const float areaA = a.width * a.height;
    return areaA > 0 ? intersection / areaA : 0.f;
}

std::vector<DetectorBox> selectDetections(std::vector<DetectorBox> candidates, size_t rows,
                                          const Config::Postprocess &config, float iouOverride)
{
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                    [](const DetectorBox &d) {
                                        return !(d.width > 0 && d.height > 0 && std::isfinite(d.x)
                                                 && std::isfinite(d.y) && std::isfinite(d.width)
                                                 && std::isfinite(d.height));
                                    }),
                     candidates.end());
    const auto byScore = [](const DetectorBox &a, const DetectorBox &b) {
        return a.confidence > b.confidence;
    };
    const float iouThreshold = (std::isfinite(iouOverride) && iouOverride > 0.f && iouOverride <= 1.f)
                                   ? iouOverride
                                   : config.iou;
    const float containAt = std::isfinite(config.containment) ? config.containment : 0.f;

    std::vector<DetectorBox> kept;
    switch (config.selection) {
    case Config::Selection::Nms:
        std::sort(candidates.begin(), candidates.end(), byScore);
        for (const DetectorBox &d : candidates) {
            const bool overlaps = std::any_of(kept.begin(), kept.end(), [&](const DetectorBox &k) {
                return (config.classAgnostic || k.classIndex == d.classIndex)
                       && detectorBoxIou(d, k) > iouThreshold;
            });
            if (!overlaps)
                kept.push_back(d);
        }
        break;
    case Config::Selection::TopK:
    case Config::Selection::None:
        std::stable_sort(candidates.begin(), candidates.end(), byScore);
        kept = std::move(candidates);
        break;
    }

    // Same-class containment: a lower-scoring box mostly covered by a higher-scoring box of
    // the same class is dropped (partial box inside a fuller one). It never crosses classes,
    // even for a class-agnostic pack: a small object of another class lying inside a larger
    // box is a separate find, not a duplicate.
    if (config.selection == Config::Selection::Nms && containAt > 0.f) {
        std::vector<DetectorBox> filtered;
        filtered.reserve(kept.size());
        for (const DetectorBox &d : kept) {
            const bool covered = std::any_of(filtered.begin(), filtered.end(), [&](const DetectorBox &k) {
                if (k.classIndex != d.classIndex)
                    return false;
                if (!(k.confidence >= d.confidence))
                    return false;
                return detectorBoxContainment(d, k) >= containAt;
            });
            if (!covered)
                filtered.push_back(d);
        }
        kept = std::move(filtered);
    }

    const size_t limit = config.maxDetections > 0 ? size_t(config.maxDetections)
                         : config.selection == Config::Selection::TopK ? rows
                                                                       : kept.size();
    if (kept.size() > limit)
        kept.resize(limit);
    return kept;
}
