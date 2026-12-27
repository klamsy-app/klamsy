#ifndef ONNXDETECTOR_H
#define ONNXDETECTOR_H

#include <optional>

#include <QImage>
#include <QList>
#include <QStringList>
#include <QVariantMap>

// On-device object detection through the ONNX Runtime C++ API, configured by the model pack
// (DetectorConfig).
// Each prediction map has x, y (box centre), width, height in original-image pixels,
// confidence and class.
namespace OnnxDetector {

// Uses the model pack in `dir` (see modelpack.h); the default, also for an empty `dir`, is
// ModelPack::defaultDir(). The pack is loaded on next use, also when `dir` is unchanged, so
// a pack replaced on disk is read again. Thread-safe, and returns at once even while a model
// is loading or running.
void setPackDir(const QString &dir);

// User NMS IoU for the active pack (0..1). Pass a non-finite or out-of-range value to clear
// the override and use the pack's postprocess.iou again. Thread-safe.
void setNmsIouOverride(float iou);

// Why the model could not be loaded, or an empty string when it is loaded or not tried yet.
QString lastError();

// Loads the model pack if it is not loaded yet. Thread-safe; call it from a worker thread at
// start-up so the first recognition does not pay for loading.
void preload();

// Frees the loaded model, for example while a cloud pack is in use. Thread-safe.
void release();

// Counts setPackDir() calls. A result whose generation differs from packGeneration() came from
// a pack that has been replaced since.
quint64 packGeneration();

struct RunInfo {
    quint64 generation = 0; // packGeneration() of the pack that was used
    QString error;          // as lastError(), right after this run
};

// Loads the model on first use and runs it. Thread-safe. Fills *info, if given.
QList<QVariantMap> recognizeImage(const QImage &image, RunInfo *info = nullptr);

// As recognizeImage(), also keeping objects down to `lowest` confidence where the pack's own
// limit is higher. Thread-safe.
QList<QVariantMap> recognizeDownTo(const QImage &image, float lowest);

// Runs the pack in `dir` beside the active one, for a project with several models. The model
// is kept loaded until setPackDir() or release(). Thread-safe. *error, if given, says why the
// pack could not be run. `lowest`, if given, is as in recognizeDownTo().
QList<QVariantMap> recognizeWith(const QString &dir, const QImage &image, QString *error = nullptr,
                                 std::optional<float> lowest = std::nullopt);

// Frees the models recognizeWith() loaded from folders not in `dirs`. Thread-safe.
void keepOnly(const QStringList &dirs);

}

#endif // ONNXDETECTOR_H
