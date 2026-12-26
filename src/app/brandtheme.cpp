#include "brandtheme.h"

#include <QGuiApplication>
#include <QPalette>
#include <QStyleHints>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>

namespace {

const QStringList colorKeys = {
    QStringLiteral("background"),
    QStringLiteral("surface"),
    QStringLiteral("surface2"),
    QStringLiteral("outline"),
    QStringLiteral("ink"),
    QStringLiteral("ink2"),
    QStringLiteral("primary"),
    QStringLiteral("onPrimary"),
    QStringLiteral("bracket"),
    QStringLiteral("danger"),
    QStringLiteral("dangerText"),
    QStringLiteral("photoChrome"),
};

QHash<QString, QColor> readColorMap(const QJsonObject &obj)
{
    QHash<QString, QColor> out;
    for (const QString &key : colorKeys) {
        const QString value = obj.value(key).toString();
        if (!value.isEmpty())
            out.insert(key, QColor(value));
    }
    return out;
}

// A token a theme may leave out, and the one that stands in for it
QString standIn(const QHash<QString, QColor> &colors, const QString &name)
{
    if (name == QLatin1String("dangerText") && !colors.contains(name))
        return QStringLiteral("danger");
    return name;
}

} // namespace

BrandTheme::BrandTheme(QObject *parent)
    : QObject(parent)
{
    applyKlamsyDefaults();
}

void BrandTheme::applyKlamsyDefaults()
{
    m_mascot = true;
    m_fontFamily = QStringLiteral("Nunito");
    m_fontFiles = {QStringLiteral(":/resources/fonts/nunito/Nunito-Variable.ttf")};
    m_radiusSmall = 8;
    m_radiusControl = 14;
    m_radiusCard = 20;
    m_radiusSheet = 28;

    m_light = {
        {QStringLiteral("background"), QColor(QStringLiteral("#FFF9EF"))},
        {QStringLiteral("surface"), QColor(QStringLiteral("#FFFFFF"))},
        {QStringLiteral("surface2"), QColor(QStringLiteral("#FFF4E0"))},
        {QStringLiteral("outline"), QColor(QStringLiteral("#E9DCC6"))},
        {QStringLiteral("ink"), QColor(QStringLiteral("#2A1D14"))},
        {QStringLiteral("ink2"), QColor(QStringLiteral("#6B5446"))},
        {QStringLiteral("primary"), QColor(QStringLiteral("#7A4E2D"))},
        {QStringLiteral("onPrimary"), QColor(QStringLiteral("#FFF9EF"))},
        {QStringLiteral("bracket"), QColor(QStringLiteral("#F2B544"))},
        {QStringLiteral("danger"), QColor(QStringLiteral("#B3261E"))},
        {QStringLiteral("photoChrome"), QColor(QStringLiteral("#120D0A"))},
    };
    m_dark = {
        {QStringLiteral("background"), QColor(QStringLiteral("#1B1410"))},
        {QStringLiteral("surface"), QColor(QStringLiteral("#261C16"))},
        {QStringLiteral("surface2"), QColor(QStringLiteral("#33261D"))},
        {QStringLiteral("outline"), QColor(QStringLiteral("#4A382B"))},
        {QStringLiteral("ink"), QColor(QStringLiteral("#FFF4E0"))},
        {QStringLiteral("ink2"), QColor(QStringLiteral("#CDB9A3"))},
        {QStringLiteral("primary"), QColor(QStringLiteral("#E8C9A0"))},
        {QStringLiteral("onPrimary"), QColor(QStringLiteral("#1B1410"))},
        {QStringLiteral("bracket"), QColor(QStringLiteral("#F2B544"))},
        {QStringLiteral("danger"), QColor(QStringLiteral("#B3261E"))},
        {QStringLiteral("dangerText"), QColor(QStringLiteral("#FF8A80"))},
        {QStringLiteral("photoChrome"), QColor(QStringLiteral("#120D0A"))},
    };
    m_detectionColors = {
        QColor(QStringLiteral("#F2B544")),
        QColor(QStringLiteral("#4CC3FF")),
        QColor(QStringLiteral("#FF6B6B")),
        QColor(QStringLiteral("#3DDC97")),
        QColor(QStringLiteral("#A78BFA")),
        QColor(QStringLiteral("#F472B6")),
        QColor(QStringLiteral("#C6F432")),
        QColor(QStringLiteral("#FF9F43")),
        QColor(QStringLiteral("#8FA6FF")),
        QColor(QStringLiteral("#FFFFFF")),
        QColor(QStringLiteral("#E8C9A0")),
        QColor(QStringLiteral("#2DD4BF")),
    };
}

bool BrandTheme::applyJson(const QByteArray &bytes, QString *error, const QString &sourcePath)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = parseError.errorString();
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonObject font = root.value(QStringLiteral("font")).toObject();
    const QString family = font.value(QStringLiteral("family")).toString();
    if (!family.isEmpty())
        m_fontFamily = family;

    const QJsonArray files = font.value(QStringLiteral("files")).toArray();
    if (!files.isEmpty()) {
        m_fontFiles.clear();
        for (const QJsonValue &v : files) {
            const QString path = v.toString();
            if (path.isEmpty())
                continue;
            // Bundled fonts are addressed under :/<path> (CMake aliases them).
            if (path.startsWith(QLatin1Char(':')))
                m_fontFiles.append(path);
            else
                m_fontFiles.append(QLatin1Char(':') + path);
        }
    }

    if (root.contains(QStringLiteral("mascot"))) {
        m_mascot = root.value(QStringLiteral("mascot")).toBool();
    } else if (root.contains(QStringLiteral("bear"))) {
        // The obsolete key "bear" is still read; the warning points authors at "mascot".
        const QString where = sourcePath.isEmpty() ? QStringLiteral("(theme.json)") : sourcePath;
        qWarning().noquote() << "BrandTheme:" << where
                             << "uses obsolete key \"bear\"; rename it to \"mascot\"";
        m_mascot = root.value(QStringLiteral("bear")).toBool();
    }

    const QJsonObject radii = root.value(QStringLiteral("radii")).toObject();
    if (radii.contains(QStringLiteral("small")))
        m_radiusSmall = radii.value(QStringLiteral("small")).toInt(m_radiusSmall);
    if (radii.contains(QStringLiteral("control")))
        m_radiusControl = radii.value(QStringLiteral("control")).toInt(m_radiusControl);
    if (radii.contains(QStringLiteral("card")))
        m_radiusCard = radii.value(QStringLiteral("card")).toInt(m_radiusCard);
    if (radii.contains(QStringLiteral("sheet")))
        m_radiusSheet = radii.value(QStringLiteral("sheet")).toInt(m_radiusSheet);

    const QJsonObject colors = root.value(QStringLiteral("colors")).toObject();
    const QHash<QString, QColor> light = readColorMap(colors.value(QStringLiteral("light")).toObject());
    const QHash<QString, QColor> dark = readColorMap(colors.value(QStringLiteral("dark")).toObject());
    if (!light.isEmpty())
        m_light = light;
    if (!dark.isEmpty())
        m_dark = dark;

    const QJsonArray detection = root.value(QStringLiteral("detectionColors")).toArray();
    if (!detection.isEmpty()) {
        m_detectionColors.clear();
        for (const QJsonValue &v : detection) {
            const QColor c(v.toString());
            if (c.isValid())
                m_detectionColors.append(c);
        }
    }
    return true;
}

bool BrandTheme::loadFromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QString error;
    if (!applyJson(file.readAll(), &error, path)) {
        qWarning() << "BrandTheme: invalid theme at" << path << error;
        applyKlamsyDefaults();
        return false;
    }
    return true;
}

bool BrandTheme::loadFromResource()
{
    const QString resourcePath = QStringLiteral(":/brand/theme.json");
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qDebug() << "BrandTheme: no :/brand/theme.json, using Klamsy defaults";
        return false;
    }
    QString error;
    if (!applyJson(file.readAll(), &error, resourcePath)) {
        qWarning() << "BrandTheme: invalid bundled theme:" << error;
        applyKlamsyDefaults();
        return false;
    }
    return true;
}

void BrandTheme::askSystemForColorScheme(const QString &scheme)
{
// A phone's style takes the theme from the app itself
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0) && !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
    QStyleHints *hints = QGuiApplication::styleHints();
    if (scheme == QLatin1String("Dark"))
        hints->setColorScheme(Qt::ColorScheme::Dark);
    else if (scheme == QLatin1String("Light"))
        hints->setColorScheme(Qt::ColorScheme::Light);
    else
        hints->unsetColorScheme();
#else
    Q_UNUSED(scheme)
#endif
}

void BrandTheme::setLinkColor(const QColor &color)
{
    QPalette palette = QGuiApplication::palette();
    palette.setColor(QPalette::Link, color);
    palette.setColor(QPalette::LinkVisited, color);
    QGuiApplication::setPalette(palette);
}

QColor BrandTheme::lightColor(const QString &name) const
{
    return m_light.value(standIn(m_light, name), m_light.value(QStringLiteral("background")));
}

QColor BrandTheme::darkColor(const QString &name) const
{
    return m_dark.value(standIn(m_dark, name), m_dark.value(QStringLiteral("background")));
}

QColor BrandTheme::detectionColorAt(int index) const
{
    if (m_detectionColors.isEmpty())
        return lightColor(QStringLiteral("bracket"));
    const int n = m_detectionColors.size();
    int i = index % n;
    if (i < 0)
        i += n;
    return m_detectionColors.at(i);
}

QVariantList BrandTheme::detectionColorsVariant() const
{
    QVariantList out;
    out.reserve(m_detectionColors.size());
    for (const QColor &c : m_detectionColors)
        out.append(c);
    return out;
}
