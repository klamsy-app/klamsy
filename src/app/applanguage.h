#pragma once

#include <QLocale>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QVariantList>

// The language a person chose for the app. The app reads its texts as it starts, so a new
// choice shows after the next start
class AppLanguage : public QObject
{
    Q_OBJECT
    // Empty for the language of the device, else a language code such as "en" or "uk"
    Q_PROPERTY(QString choice READ choice WRITE setChoice NOTIFY choiceChanged)
    // Whether the choice differs from what this run of the app shows
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY choiceChanged)
    // The languages there are texts for, each as {code, name}, the name in that language
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)

public:
    // The names are given here because the app sets its own only after it needs the language.
    // Every <translationsBaseName>_<language>.qm in :/translations is a language
    AppLanguage(const QString &organization, const QString &application,
                const QString &translationsBaseName, QObject *parent = nullptr);

    static QString settingsKey();

    QString choice() const { return m_choice; }
    void setChoice(const QString &choice);
    bool restartNeeded() const { return languageFor(m_choice) != languageFor(m_startedWith); }

    QVariantList languages() const;
    // The language of the texts this run shows
    QString shownLanguage() const { return languageFor(m_startedWith); }
    // Gives a chosen language to everything that asks for the default locale
    void applyToDefaultLocale() const;

signals:
    void choiceChanged();

private:
    QString languageFor(const QString &choice) const;
    bool isKnown(const QString &choice) const;

    QSettings m_settings;
    QStringList m_codes; // English, the language of the source texts, comes first
    QString m_choice;
    QString m_startedWith;
};
