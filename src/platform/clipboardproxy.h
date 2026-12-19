// clipboardproxy.h
#ifndef CLIPBOARDPROXY_H
#define CLIPBOARDPROXY_H

#include <QObject>
#include <QClipboard>

class QClipboardProxy : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY textChanged)

public:
    explicit QClipboardProxy(QClipboard *clipboard) : clipboard(clipboard) {
        connect(clipboard, &QClipboard::dataChanged, this, &QClipboardProxy::textChanged);
    }

    QString text() const {
        return clipboard->text();
    }

    Q_INVOKABLE void setText(const QString &text) {
        clipboard->setText(text);
    }

signals:
    void textChanged();

private:
    QClipboard *clipboard;
};

#endif // CLIPBOARDPROXY_H
