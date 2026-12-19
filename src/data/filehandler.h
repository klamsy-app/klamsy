#ifndef FILEHANDLER_H
#define FILEHANDLER_H
#include <QObject>
#include <QFile>

class FileHandler : public QObject
{
    Q_OBJECT
public:
    explicit FileHandler(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE QString imageToBase64(const QString &imgPath) {
        QFile file(imgPath);
        if (!file.open(QIODevice::ReadOnly))
            return "";

        QByteArray byteArray = file.readAll();
        QString base64Data = byteArray.toBase64();
        file.close();

        return base64Data;
    }
};

#endif // FILEHANDLER_H
