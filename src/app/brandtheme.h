#ifndef BRANDTHEME_H
#define BRANDTHEME_H

#include <QColor>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

// Tokens from the brand's theme.json (bundled as :/brand/theme.json). CMake embeds the
// brand file, or Klamsy's when the brand has none. Theme.qml binds colours, radii, mascot
// and font through this object so one QML Theme serves every brand.
class BrandTheme : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool mascot READ mascot CONSTANT)
    Q_PROPERTY(QString fontFamily READ fontFamily CONSTANT)
    Q_PROPERTY(QStringList fontFiles READ fontFiles CONSTANT)
    Q_PROPERTY(int radiusSmall READ radiusSmall CONSTANT)
    Q_PROPERTY(int radiusControl READ radiusControl CONSTANT)
    Q_PROPERTY(int radiusCard READ radiusCard CONSTANT)
    Q_PROPERTY(int radiusSheet READ radiusSheet CONSTANT)
    Q_PROPERTY(QVariantList detectionColors READ detectionColorsVariant CONSTANT)

public:
    explicit BrandTheme(QObject *parent = nullptr);

    // Load from a filesystem path (tests) or the bundled :/brand/theme.json resource.
    // Returns false when the file is missing or invalid; built-in Klamsy tokens remain.
    bool loadFromFile(const QString &path);
    bool loadFromResource();

    bool mascot() const { return m_mascot; }
    QString fontFamily() const { return m_fontFamily; }
    QStringList fontFiles() const { return m_fontFiles; }

    int radiusSmall() const { return m_radiusSmall; }
    int radiusControl() const { return m_radiusControl; }
    int radiusCard() const { return m_radiusCard; }
    int radiusSheet() const { return m_radiusSheet; }

    Q_INVOKABLE QColor lightColor(const QString &name) const;
    Q_INVOKABLE QColor darkColor(const QString &name) const;
    // Asks the system to paint its own controls in the theme chosen in the app; "System" gives
    // the choice back
    Q_INVOKABLE void askSystemForColorScheme(const QString &scheme);
    Q_INVOKABLE QColor detectionColorAt(int index) const;
    Q_INVOKABLE int detectionColorCount() const { return m_detectionColors.size(); }

    // Markdown and rich text ignore Text.linkColor and take the application palette's link
    Q_INVOKABLE void setLinkColor(const QColor &color);

    QVariantList detectionColorsVariant() const;

private:
    void applyKlamsyDefaults();
    bool applyJson(const QByteArray &bytes, QString *error, const QString &sourcePath = QString());

    bool m_mascot = true;
    QString m_fontFamily = QStringLiteral("Nunito");
    QStringList m_fontFiles{QStringLiteral(":/resources/fonts/nunito/Nunito-Variable.ttf")};

    int m_radiusSmall = 8;
    int m_radiusControl = 14;
    int m_radiusCard = 20;
    int m_radiusSheet = 28;

    QHash<QString, QColor> m_light;
    QHash<QString, QColor> m_dark;
    QList<QColor> m_detectionColors;
};

#endif // BRANDTHEME_H
