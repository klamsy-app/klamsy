#ifndef DETECTIONSELECT_H
#define DETECTIONSELECT_H

#include "detectorconfig.h"

#include <vector>

// Box as centre x, y, width, height — same layout the ONNX decoders produce.
struct DetectorBox {
    float x = 0.f;
    float y = 0.f;
    float width = 0.f;
    float height = 0.f;
    float confidence = 0.f;
    int classValue = 0;
    int classIndex = 0;
};

float detectorBoxIou(const DetectorBox &a, const DetectorBox &b);

// Fraction of box a's area that lies inside box b (0..1). Not symmetric: a small box inside a
// large one scores 1, the large box against the small one scores low.
float detectorBoxContainment(const DetectorBox &a, const DetectorBox &b);

// Greedy NMS / TopK / None, then containment suppression for Nms: a lower-scoring box whose
// own area lies inside a kept box (containment ≥ config.containment, 0 = off) is dropped,
// across classes when config.classAgnostic. When iouOverride is finite and in (0, 1], it
// replaces config.iou for NMS.
std::vector<DetectorBox> selectDetections(std::vector<DetectorBox> candidates, size_t rows,
                                          const DetectorConfig::Postprocess &config,
                                          float iouOverride = -1.f);

#endif // DETECTIONSELECT_H
