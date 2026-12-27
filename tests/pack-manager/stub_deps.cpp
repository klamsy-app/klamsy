#include "cloudrecognizer.h"
#include "onnxdetector.h"
#include "uploaddestination.h"

#include <QString>

// Minimal stubs so PackManager cloud-key tests link without ONNX Runtime or network I/O.
namespace OnnxDetector {
void setPackDir(const QString &) {}
QString lastError() { return {}; }
void preload() {}
void release() {}
quint64 packGeneration() { return 0; }
QList<QVariantMap> recognizeDownTo(const QImage &, float) { return {}; }
QList<QVariantMap> recognizeImage(const QImage &, RunInfo *) { return {}; }
}

namespace CloudRecognizer {
Result recognize(const QImage &, const ModelPack &, const QString &,
                 const std::function<bool()> &)
{
    return {};
}
void forgetRefusedKeys() {}
void cancelAll() {}
}

namespace UploadDestination {
QImage readImageUpright(const QString &imagePath)
{
    return QImage(imagePath);
}
}
