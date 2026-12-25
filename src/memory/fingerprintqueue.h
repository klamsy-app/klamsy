#ifndef FINGERPRINTQUEUE_H
#define FINGERPRINTQUEUE_H

#include <atomic>
#include <memory>

#include <QFuture>
#include <QThreadPool>
#include <QtConcurrentRun>

#include "fingerprinter.h"

// Runs a model on a thread of its own, one box after another
class FingerprintQueue
{
public:
    // Without a model there is no memory: every answer is empty
    explicit FingerprintQueue(std::unique_ptr<Fingerprinter> model) : m_model(std::move(model))
    {
        m_thread.setMaxThreadCount(1);
    }

    // Waits for the box being worked on; those still waiting get an empty answer
    ~FingerprintQueue()
    {
        m_closing = true;
        m_thread.waitForDone();
    }

    const Fingerprinter *model() const { return m_model.get(); }

    // Returns at once. The answer is empty when there is no model or it failed.
    QFuture<Fingerprint> request(const QImage &photo, const QRectF &box)
    {
        if (!m_model)
            return QtFuture::makeReadyValueFuture(Fingerprint());
        return QtConcurrent::run(&m_thread, [this, photo, box] {
            return m_closing ? Fingerprint() : m_model->fingerprint(photo, box);
        });
    }

private:
    std::unique_ptr<Fingerprinter> m_model;
    std::atomic_bool m_closing = false;
    QThreadPool m_thread;
};

#endif // FINGERPRINTQUEUE_H
