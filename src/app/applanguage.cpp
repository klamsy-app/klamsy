#include "applanguage.h"

#include <QDir>

namespace {

const QString sourceLanguage = QStringLiteral("en");

// The codes at the ends of the names of the translation files, without the source language
QStringList translatedLanguages(const QString &baseName)
{
    const QString prefix = baseName + u'_';
    const QString suffix = QStringLiteral(".qm");
    QStringList codes;
    const QStringList files = QDir(QStringLiteral(":/translations"))
                                  .entryList({prefix + u'*' + suffix}, QDir::Files, QDir::Name);
    for (const QString &file : files) {
        const QString code = file.mid(prefix.size(), file.size() - prefix.size() - suffix.size());
        if (code != sourceLanguage)
            codes.append(code);
    }
    return codes;
}

} // namespace

AppLanguage::AppLanguage(const QString &organization, const QString &application,
                         const QString &translationsBaseName, QObject *parent)
    : QObject(parent),
      m_settings(QSettings::defaultFormat(), QSettings::UserScope, organization, application),
      m_codes(QStringList{sourceLanguage} + translatedLanguages(translationsBaseName))
{
    const QString saved = m_settings.value(settingsKey()).toString();
    if (isKnown(saved))
        m_choice = saved;
    m_startedWith = m_choice;
}

QString AppLanguage::settingsKey()
{
    return QStringLiteral("ui/language");
}

void AppLanguage::setChoice(const QString &choice)
{
    if (choice == m_choice || !isKnown(choice))
        return;
    m_choice = choice;
    if (choice.isEmpty())
        m_settings.remove(settingsKey());
    else
        m_settings.setValue(settingsKey(), choice);
    emit choiceChanged();
}

void AppLanguage::applyToDefaultLocale() const
{
    if (!m_startedWith.isEmpty())
        QLocale::setDefault(QLocale(m_startedWith));
}

QVariantList AppLanguage::languages() const
{
    QVariantList out;
    for (const QString &code : m_codes) {
        // Qt names English after a country, "American English"
        QString name = code == sourceLanguage ? QStringLiteral("English")
                                              : QLocale(code).nativeLanguageName();
        if (name.isEmpty())
            name = code;
        name[0] = name.at(0).toUpper();
        out.append(QVariantMap{{QStringLiteral("code"), code}, {QStringLiteral("name"), name}});
    }
    return out;
}

QString AppLanguage::languageFor(const QString &choice) const
{
    const QLocale locale = choice.isEmpty() ? QLocale::system() : QLocale(choice);
    const QString code = QLocale::languageToCode(locale.language());
    return m_codes.contains(code) ? code : sourceLanguage;
}

bool AppLanguage::isKnown(const QString &choice) const
{
    return choice.isEmpty() || m_codes.contains(choice);
}
