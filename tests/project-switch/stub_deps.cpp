// Recognition stand-ins: the controller links without ONNX Runtime.
#include "cloudrecognizer.h"
#include "onnxdetector.h"

#include <QSemaphore>

#include <atomic>

// The cloud model's turn, as the app's one-thread queue gives it: a photo is sent unless it is
// no longer wanted, and while "held" the first one keeps the others waiting
std::atomic_int cloudPhotosSent = 0;
std::atomic_bool cloudHeld = false;
QSemaphore cloudAnswer;

// The models asked to look: "active", or the folder of one run beside it
QStringList &modelRuns()
{
    static QStringList runs;
    return runs;
}

namespace OnnxDetector {
void setPackDir(const QString &) {}
void setNmsIouOverride(float) {}
QString lastError() { return {}; }
void preload() {}
void release() {}
quint64 packGeneration() { return 0; }
QList<QVariantMap> recognizeImage(const QImage &, RunInfo *)
{
    modelRuns().append(QStringLiteral("active"));
    return {};
}
QList<QVariantMap> recognizeDownTo(const QImage &, float)
{
    modelRuns().append(QStringLiteral("active"));
    return {};
}
QList<QVariantMap> recognizeWith(const QString &dir, const QImage &, QString *, std::optional<float>)
{
    modelRuns().append(dir);
    return {};
}
void keepOnly(const QStringList &) {}
}

namespace CloudRecognizer {
Result recognize(const QImage &, const ModelPack &, const QString &,
                 const std::function<bool()> &stillWanted)
{
    Result result;
    if (stillWanted && !stillWanted()) {
        result.dropped = true;
        return result;
    }
    ++cloudPhotosSent;
    if (cloudHeld)
        cloudAnswer.tryAcquire(1, 5000);
    return result;
}
void forgetRefusedKeys() {}
void cancelAll() {}
}
