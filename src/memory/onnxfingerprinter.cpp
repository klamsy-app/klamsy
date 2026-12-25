#include "onnxfingerprinter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <stdexcept>
#include <string>
#include <vector>

#include <onnxruntime_cxx_api.h>

#include <QCryptographicHash>
#include <QFile>
#include <QtDebug>

namespace {

// The input is [batch, channels, height, width] with one picture
constexpr std::array<int64_t, 4> inputShape(int size)
{
    return {1, FingerprintModel::channels, size, size};
}

[[noreturn]] void refuse(const QString &why)
{
    throw std::runtime_error(why.toStdString());
}

} // namespace

struct OnnxFingerprinter::Session {
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "klamsy-memory"};
    std::unique_ptr<Ort::Session> session;
    std::string input;
    std::string output;
};

std::unique_ptr<OnnxFingerprinter> OnnxFingerprinter::open(const QString &dir, QString *error)
{
    const std::optional<FingerprintModel> model = FingerprintModel::load(dir, error);
    return model ? std::unique_ptr<OnnxFingerprinter>(new OnnxFingerprinter(*model)) : nullptr;
}

OnnxFingerprinter::OnnxFingerprinter(const FingerprintModel &model) : m_model(model) {}
OnnxFingerprinter::~OnnxFingerprinter() = default;

QString OnnxFingerprinter::modelId() const
{
    return m_model.id;
}

ExampleMatch::Scale OnnxFingerprinter::scale() const
{
    return m_model.scale;
}

std::unique_ptr<OnnxFingerprinter::Session> OnnxFingerprinter::loadSession() const
{
    QFile file(m_model.modelPath);
    if (!file.open(QIODevice::ReadOnly))
        refuse(file.errorString());
    const QByteArray bytes = file.readAll();
    if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != m_model.sha256)
        refuse(QStringLiteral("the file is not the one its description means: another checksum"));

    auto loaded = std::make_unique<Session>();
    loaded->session = std::make_unique<Ort::Session>(loaded->env, bytes.constData(), size_t(bytes.size()),
                                                     Ort::SessionOptions());
    const Ort::Session &session = *loaded->session;
    Ort::AllocatorWithDefaultOptions allocator;
    if (session.GetInputCount() != 1 || session.GetOutputCount() == 0)
        refuse(QStringLiteral("the model must have one input, the picture, and an output"));

    const Ort::TypeInfo inputType = session.GetInputTypeInfo(0);
    // ONNX Runtime has no shape to give for anything else and does not say so
    if (inputType.GetONNXType() != ONNX_TYPE_TENSOR)
        refuse(QStringLiteral("the model's input is not a tensor"));
    const auto info = inputType.GetTensorTypeAndShapeInfo();
    const std::vector<int64_t> takes = info.GetShape();
    const auto gives = inputShape(m_model.inputSize);
    // A size the model leaves open is below 1
    const bool fits = std::equal(takes.cbegin(), takes.cend(), gives.cbegin(), gives.cend(),
                                 [](int64_t taken, int64_t given) { return taken < 1 || taken == given; });
    if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || !fits)
        refuse(QStringLiteral("the model's input is not a float tensor [1, 3, %1, %1]").arg(m_model.inputSize));

    loaded->input = session.GetInputNameAllocated(0, allocator).get();
    loaded->output = m_model.output.isEmpty() ? std::string(session.GetOutputNameAllocated(0, allocator).get())
                                              : m_model.output.toStdString();
    return loaded;
}

Fingerprint OnnxFingerprinter::fingerprint(const QImage &photo, const QRectF &box)
{
    // Whatever goes wrong with a model must not take the app down with it
    try {
        if (!m_tried) {
            m_tried = true;
            m_session = loadSession();
        }
        if (!m_session)
            return {};
        std::vector<float> input = m_model.inputOf(photo, box);
        if (input.empty())
            return {};

        const auto shape = inputShape(m_model.inputSize);
        const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const Ort::Value tensor = Ort::Value::CreateTensor<float>(memory, input.data(), input.size(), shape.data(),
                                                                  shape.size());
        const char *inputName = m_session->input.c_str();
        const char *outputName = m_session->output.c_str();
        const std::vector<Ort::Value> outputs =
            m_session->session->Run(Ort::RunOptions{nullptr}, &inputName, &tensor, 1, &outputName, 1);

        if (!outputs.at(0).IsTensor())
            refuse(QStringLiteral("the output \"%1\" is not a tensor").arg(QString::fromUtf8(outputName)));
        const auto info = outputs.at(0).GetTensorTypeAndShapeInfo();
        const std::vector<int64_t> dimensions = info.GetShape();
        const size_t count = info.GetElementCount();
        // One row of numbers, however many dimensions of 1 are around it
        const bool oneRow = std::count_if(dimensions.cbegin(), dimensions.cend(),
                                          [](int64_t size) { return size != 1; }) == 1;
        if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || !oneRow || count == 0)
            refuse(QStringLiteral("the output \"%1\" is not one row of floats").arg(QString::fromUtf8(outputName)));
        const float *values = outputs.at(0).GetTensorData<float>();
        if (!std::all_of(values, values + count, [](float value) { return std::isfinite(value); }))
            refuse(QStringLiteral("the model gave numbers that are not finite"));
        return Fingerprint(values, values + count);
    } catch (const std::exception &problem) {
        qWarning() << "OnnxFingerprinter:" << m_model.modelPath << problem.what();
        return {};
    }
}
