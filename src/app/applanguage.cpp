#include "applanguage.h"

namespace {

bool isKnown(const QString &choice)
{
    return choice.isEmpty() || choice == QLatin1String("en") || choice == QLatin1String("uk");
}

} // namespace

AppLanguage::AppLanguage(const QString &organization, const QString &application, QObject *parent)
    : QObject(parent),
      m_settings(QSettings::defaultFormat(), QSettings::UserScope, organization, application)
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

bool AppLanguage::isUkrainian(const QString &choice)
{
    const QLocale locale = choice.isEmpty() ? QLocale::system() : QLocale(choice);
    return locale.language() == QLocale::Ukrainian;
}
