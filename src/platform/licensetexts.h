#ifndef LICENSETEXTS_H
#define LICENSETEXTS_H

#include <QFile>
#include <QObject>
#include <QString>
#include <QStringList>

// Licence texts bundled under :/licenses for the About → Open-source licences sheet.
class LicenseTexts : public QObject
{
    Q_OBJECT
public:
    explicit LicenseTexts(QObject *parent = nullptr) : QObject(parent) {}

    // name is one of: THIRD_PARTY_NOTICES.md, LGPL-3.0.txt, GPL-3.0.txt.
    // Returns an empty string for any other name or when the file is missing.
    Q_INVOKABLE QString text(const QString &name) const
    {
        static const QStringList bundled = {QStringLiteral("THIRD_PARTY_NOTICES.md"),
                                            QStringLiteral("LGPL-3.0.txt"),
                                            QStringLiteral("GPL-3.0.txt")};
        if (!bundled.contains(name))
            return {};
        QFile file(QStringLiteral(":/licenses/") + name);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(file.readAll());
    }
};

#endif // LICENSETEXTS_H
