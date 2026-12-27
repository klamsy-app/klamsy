#pragma once

#include <QLocale>
#include <QObject>
#include <QSettings>
#include <QString>

// The language a person chose for the app. The app reads its texts as it starts, so a new
// choice shows after the next start
class AppLanguage : public QObject
{
    Q_OBJECT
    // Empty for the language of the device, else "en", "uk" or "pl"
    Q_PROPERTY(QString choice READ choice WRITE setChoice NOTIFY choiceChanged)
    // Whether the choice differs from what this run of the app shows
    Q_PROPERTY(bool restartNeeded READ restartNeeded NOTIFY choiceChanged)

public:
    // The names are given here because the app sets its own only after it needs the language
    AppLanguage(const QString &organization, const QString &application, QObject *parent = nullptr);

    static QString settingsKey();

    QString choice() const { return m_choice; }
    void setChoice(const QString &choice);
    bool restartNeeded() const { return translationSuffix(m_choice) != translationSuffix(m_startedWith); }

    // The ending of the translation file this run shows: "ua", "pl" or "en"
    QString translationSuffix() const { return translationSuffix(m_startedWith); }
    // Gives a chosen language to everything that asks for the default locale
    void applyToDefaultLocale() const;

signals:
    void choiceChanged();

private:
    static QString translationSuffix(const QString &choice);

    QSettings m_settings;
    QString m_choice;
    QString m_startedWith;
};
