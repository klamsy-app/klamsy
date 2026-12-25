#ifndef ONNXFINGERPRINTER_H
#define ONNXFINGERPRINTER_H

#include <memory>

#include "fingerprinter.h"
#include "fingerprintmodel.h"

// A fingerprint model run by ONNX Runtime. The model file is read on first use; one that is
// broken or does not match its description gives empty fingerprints and is not tried again.
class OnnxFingerprinter : public Fingerprinter
{
public:
    // The model described in dir; none, and *error says why, when there is no usable description
    static std::unique_ptr<OnnxFingerprinter> open(const QString &dir, QString *error);
    ~OnnxFingerprinter() override;

    QString modelId() const override;
    ExampleMatch::Scale scale() const override;
    Fingerprint fingerprint(const QImage &photo, const QRectF &box) override;

private:
    struct Session;
    explicit OnnxFingerprinter(const FingerprintModel &model);
    std::unique_ptr<Session> loadSession() const;

    FingerprintModel m_model;
    std::unique_ptr<Session> m_session;
    bool m_tried = false;
};

#endif // ONNXFINGERPRINTER_H
