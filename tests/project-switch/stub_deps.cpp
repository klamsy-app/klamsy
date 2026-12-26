// Recognition stand-ins: the controller links without ONNX Runtime.
#include "cloudrecognizer.h"
#include "onnxdetector.h"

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
Result recognize(const QImage &, const ModelPack &, const QString &, const std::function<bool()> &)
{
    return {};
}
void forgetRefusedKeys() {}
void cancelAll() {}
}
