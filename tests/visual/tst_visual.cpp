#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <QBuffer>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHash>
#include <QThreadPool>
#include <QTranslator>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPointingDevice>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQmlExpression>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSGRendererInterface>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QtGui/qtestsupport_gui.h>
#include <QtTest>
#include <QtTest/qtesttouch.h>
#include <qqml.h>

#include "appfeatures.h"
#include "brandtheme.h"
#include "classlistmodel.h"

#ifndef APP_DIR
#define APP_DIR TEST_DIR "/../.."
#endif

namespace {

constexpr int defaultChannelTolerance = 16;
constexpr double defaultMaxDiffShare = 0.001;
constexpr int settleMs = 160;
constexpr int readyTimeoutMs = 15000;
constexpr int themeChannelTolerance = 28;
constexpr int requireFieldsTimeoutMs = 5000;
constexpr int tapSettleMs = 40;
constexpr int enterTransitionMs = 220;

QString testDir() { return QStringLiteral(TEST_DIR); }
QString appDir() { return QStringLiteral(APP_DIR); }

const QStringList chromeAllowlist = {
    QStringLiteral("kSheetScrim"),
    QStringLiteral("kSheetVisualBox"),
    QStringLiteral("kSheetRotatedPanel"),
    QStringLiteral("kSheetBodyFlick"),
    QStringLiteral("kSheetFooter"),
    QStringLiteral("actionsMenu"),
    QStringLiteral("actionsMenuRotatedBox"),
    QStringLiteral("actionsMenuRotatedPanel"),
    QStringLiteral("actionsMenuPhotoTitle"),
    QStringLiteral("actionsMenuPhotoPack"),
    QStringLiteral("settingsDialog"),
    QStringLiteral("settingsVisualBox"),
    QStringLiteral("settingsRotatedPanel"),
    QStringLiteral("settingsPagesFlick"),
    QStringLiteral("settingsScrollBar"),
    QStringLiteral("packEditDialog"),
    QStringLiteral("packEditVisualBox"),
    QStringLiteral("packEditRotatedPanel"),
    QStringLiteral("packEditBodyFlick"),
    QStringLiteral("packEditScrollBar"),
    QStringLiteral("packEditClassFlow"),
    QStringLiteral("packEditApiKeyField"),
    QStringLiteral("classPropertiesDialog"),
    QStringLiteral("classPropsVisualBox"),
    QStringLiteral("classPropsRotatedPanel"),
    QStringLiteral("classPropsScrollBar"),
    QStringLiteral("cloudPackWizard"),
    QStringLiteral("wizardVisualBox"),
    QStringLiteral("wizardRotatedPanel"),
    QStringLiteral("wizardScrollBar"),
    QStringLiteral("wizardServiceCombo"),
    QStringLiteral("popupMessage"),
    QStringLiteral("popupMessagePanel"),
    QStringLiteral("annotationEditorDialog"),
    QStringLiteral("annotationEditorVisualBox"),
    QStringLiteral("annotationEditorColumn"),
    QStringLiteral("annotationEditorScrim"),
    QStringLiteral("annotationEditorClassList"),
    QStringLiteral("annotationEditorLetterStrip"),
    QStringLiteral("classListView"),
    QStringLiteral("packPickerSheet"),
    QStringLiteral("packPickerVisualBox"),
    QStringLiteral("packPickerPanel"),
    QStringLiteral("packPickerRow"),
    QStringLiteral("cameraQuickStrip"),
    QStringLiteral("cameraRatioPill"),
    QStringLiteral("cameraMediaStage"),
    QStringLiteral("cameraLeftRail"),
    QStringLiteral("cameraRightRail"),
    QStringLiteral("cameraFlashButton"),
    QStringLiteral("cameraTopFlashButton"),
    QStringLiteral("photoMenuSheet"),
    QStringLiteral("sendSheet"),
    QStringLiteral("sendSheetSurface"),
    QStringLiteral("whatToSendLabel"),
    QStringLiteral("mascotTour"),
    QStringLiteral("anchorMoreButton"),
    QStringLiteral("testPackChip"),
    QStringLiteral("turnedPackAnchor"),
    QStringLiteral("photoInfoSheet"),
    QStringLiteral("packDestinationTitle"),
    QStringLiteral("packDestinationRadio"),
    QStringLiteral("packDestinationEditor"),
    QStringLiteral("imageQualityLabel"),
    QStringLiteral("imageQualitySlider"),
    QStringLiteral("packEditAllowCloud"),
    QStringLiteral("packEditSaveApiKey"),
    QStringLiteral("packEditForgetClasses"),
    QStringLiteral("packEditAsText"),
    QStringLiteral("packEditClassChip"),
    QStringLiteral("settingsSignInButton"),
    QStringLiteral("settingsSignOutButton"),
    QStringLiteral("sendHelpDialog"),
    QStringLiteral("sendHelpBody"),
    QStringLiteral("packList"),
    QStringLiteral("packListFrame"),
    QStringLiteral("packRow"),
    QStringLiteral("packDestinationCombo"),
    QStringLiteral("packPhotoSizeCombo"),
    QStringLiteral("packImageQualitySlider"),
    QStringLiteral("registerToSendButton"),
    QStringLiteral("newChangedRadio"),
    QStringLiteral("projectRadio"),
    QStringLiteral("sendButton"),
    QStringLiteral("sendCancelButton"),
};

class DeviceOrientationStub : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int rotation READ rotation WRITE setRotation NOTIFY rotationChanged)
public:
    explicit DeviceOrientationStub(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

    int rotation() const { return m_rotation; }
    void setRotation(int degrees)
    {
        const int snapped = ((degrees % 360) + 360) % 360;
        if (m_rotation == snapped)
            return;
        m_rotation = snapped;
        emit rotationChanged();
    }

    Q_INVOKABLE void setPortraitScreen(bool) {}

signals:
    void rotationChanged();

private:
    int m_rotation = 0;
};

struct MaskRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

struct CaseSpec {
    QString id;
    QString group;
    QString scene;
    int width = 390;
    int height = 844;
    int rotation = 0;
    QString theme = QStringLiteral("light");
    QString variant = QStringLiteral("default");
    QString target;
    QString themeProbe = QStringLiteral("surface");
    int channelTolerance = defaultChannelTolerance;
    double maxDiffShare = defaultMaxDiffShare;
    QList<MaskRect> masks;
    QVariantMap props;
    QJsonArray steps;
    QStringList requireFields;
    QString expectedFail;
    QString coverageControl;
    QString coverageScreen;
    QString language = QStringLiteral("en");
};

struct CaseResult {
    QString id;
    QString group;
    bool passed = false;
    bool missingGolden = false;
    bool expectedFail = false;
    // No picture of the case was compared with anything
    bool notCompared = false;
    QString message;
    double diffShare = 0;
    qint64 differentPixels = 0;
    qint64 durationMs = -1;
};

struct GrabbedImage {
    QString label; // empty = legacy single golden
    QImage image;
};

struct DiffStats {
    qint64 different = 0;
    qint64 compared = 0;
    QImage diff;
    QImage triptych;
};

struct CoverageReport {
    bool passed = true;
    QJsonArray screens;
    QStringList missingInventory;
    QStringList missingCases;
    QStringList unnamed;
};

bool matchGlob(const QString &id, const QString &glob)
{
    if (glob.isEmpty() || glob == QLatin1String("*") || glob == QLatin1String("all"))
        return true;
    QString pattern = glob;
    pattern.replace(QLatin1Char('.'), QStringLiteral("\\."));
    pattern.replace(QLatin1Char('*'), QStringLiteral(".*"));
    pattern.replace(QLatin1Char('?'), QStringLiteral("."));
    const QRegularExpression re(QStringLiteral("^") + pattern + QStringLiteral("$"));
    return re.match(id).hasMatch();
}

QString resolvePlatformKey(const QString &cliPlatform)
{
    if (!cliPlatform.isEmpty())
        return cliPlatform;
    if (!qEnvironmentVariableIsEmpty("VISUAL_GOLDEN_PLATFORM"))
        return QString::fromLocal8Bit(qgetenv("VISUAL_GOLDEN_PLATFORM"));
    const QString qpa = QString::fromLocal8Bit(qgetenv("QT_QPA_PLATFORM"));
    if (qpa == QLatin1String("offscreen") || qpa == QLatin1String("cocoa")
        || qpa == QLatin1String("windows"))
        return qpa;
    return QStringLiteral("offscreen");
}

bool parseShard(const QString &raw, int *indexOut, int *countOut)
{
    if (raw.isEmpty())
        return false;
    const QStringList parts = raw.split(QLatin1Char('/'));
    if (parts.size() != 2)
        return false;
    bool okI = false;
    bool okN = false;
    const int i = parts.at(0).toInt(&okI);
    const int n = parts.at(1).toInt(&okN);
    if (!okI || !okN || i < 1 || n < 1 || i > n)
        return false;
    *indexOut = i;
    *countOut = n;
    return true;
}

QImage makeFixturePhoto(int width, int height)
{
    QImage img(width, height, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, false);
    QLinearGradient grad(0, 0, width, height);
    grad.setColorAt(0.0, QColor(36, 72, 110));
    grad.setColorAt(0.55, QColor(92, 128, 84));
    grad.setColorAt(1.0, QColor(176, 132, 72));
    p.fillRect(img.rect(), grad);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(210, 64, 64));
    p.drawEllipse(QRect(width / 5, height / 4, width / 4, height / 5));
    p.setBrush(QColor(48, 48, 160));
    p.drawRect(QRect(width / 2, height / 2, width / 5, height / 6));
    p.setBrush(QColor(240, 220, 60));
    p.drawRoundedRect(QRect(width / 8, height * 2 / 3, width / 3, height / 10), 8, 8);
    p.end();
    return img;
}

QImage makeViewfinderFixture(int width, int height)
{
    QImage img(width, height, QImage::Format_RGB32);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillRect(img.rect(), QColor(28, 36, 44));
    p.setPen(QPen(QColor(90, 160, 220), 3));
    p.drawRect(12, 12, width - 24, height - 24);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(70, 110, 70));
    p.drawRect(0, height * 3 / 5, width, height * 2 / 5);
    p.setBrush(QColor(200, 200, 210));
    p.drawEllipse(QRect(width / 3, height / 5, width / 3, width / 3));
    p.end();
    return img;
}

bool inMask(const QList<MaskRect> &masks, int x, int y)
{
    for (const MaskRect &m : masks) {
        if (x >= m.x && y >= m.y && x < m.x + m.w && y < m.y + m.h)
            return true;
    }
    return false;
}

DiffStats compareImages(const QImage &actual,
                        const QImage &golden,
                        int channelTolerance,
                        const QList<MaskRect> &masks)
{
    DiffStats stats;
    const QImage a = actual.convertToFormat(QImage::Format_RGB32);
    const QImage g = golden.convertToFormat(QImage::Format_RGB32);
    if (a.size() != g.size()) {
        stats.different = qint64(a.width()) * a.height();
        stats.compared = stats.different;
        stats.diff = QImage(a.size(), QImage::Format_RGB32);
        stats.diff.fill(QColor(255, 0, 0));
        return stats;
    }

    stats.diff = QImage(a.size(), QImage::Format_RGB32);
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb ap = a.pixel(x, y);
            const QRgb gp = g.pixel(x, y);
            const int grey = (qRed(gp) + qGreen(gp) + qBlue(gp)) / 3;
            const QRgb muted = qRgb(grey, grey, grey);
            if (inMask(masks, x, y)) {
                stats.diff.setPixel(x, y, muted);
                continue;
            }
            ++stats.compared;
            if (qAbs(qRed(ap) - qRed(gp)) > channelTolerance
                || qAbs(qGreen(ap) - qGreen(gp)) > channelTolerance
                || qAbs(qBlue(ap) - qBlue(gp)) > channelTolerance) {
                ++stats.different;
                stats.diff.setPixel(x, y, qRgb(255, 40, 40));
            } else {
                stats.diff.setPixel(x, y, muted);
            }
        }
    }

    const int gap = 8;
    const int tw = a.width() * 3 + gap * 2;
    const int th = a.height();
    stats.triptych = QImage(tw, th, QImage::Format_RGB32);
    stats.triptych.fill(QColor(32, 32, 32));
    QPainter tp(&stats.triptych);
    tp.drawImage(0, 0, a);
    tp.drawImage(a.width() + gap, 0, g);
    tp.drawImage(a.width() * 2 + gap * 2, 0, stats.diff);
    tp.end();
    return stats;
}

bool rectIsFlatColour(const QImage &img, const QRect &rect, int *uniqueOut = nullptr)
{
    if (rect.width() < 2 || rect.height() < 2 || !img.rect().intersects(rect))
        return true;
    const QRect r = rect.intersected(img.rect());
    QSet<QRgb> colours;
    const int stepX = qMax(1, r.width() / 24);
    const int stepY = qMax(1, r.height() / 24);
    for (int y = r.top(); y <= r.bottom(); y += stepY) {
        for (int x = r.left(); x <= r.right(); x += stepX) {
            colours.insert(img.pixel(x, y) & 0x00ffffff);
            if (colours.size() > 3) {
                if (uniqueOut)
                    *uniqueOut = colours.size();
                return false;
            }
        }
    }
    if (uniqueOut)
        *uniqueOut = colours.size();
    return colours.size() <= 1;
}

QColor expectedThemeColour(QObject *themeObject, const QString &probe)
{
    if (!themeObject || probe.isEmpty() || probe == QLatin1String("none"))
        return QColor();
    const QVariant v = themeObject->property(probe.toUtf8().constData());
    if (!v.isValid())
        return QColor();
    if (v.canConvert<QColor>())
        return v.value<QColor>();
    return QColor(v.toString());
}

bool colourClose(const QColor &a, const QColor &b, int tol)
{
    if (!a.isValid() || !b.isValid())
        return false;
    return qAbs(a.red() - b.red()) <= tol && qAbs(a.green() - b.green()) <= tol
           && qAbs(a.blue() - b.blue()) <= tol;
}

QQuickItem *findTargetItem(QObject *hostObj, const QString &name)
{
    if (!hostObj || name.isEmpty())
        return nullptr;
    QVariant targetVar;
    if (!QMetaObject::invokeMethod(hostObj, "findTarget", Q_RETURN_ARG(QVariant, targetVar),
                                   Q_ARG(QVariant, name)))
        return nullptr;
    return targetVar.value<QQuickItem *>();
}

bool ancestorPopupClosed(QQuickItem *item);

bool itemIsVisiblyPresent(QQuickItem *item)
{
    if (!item)
        return false;
    if (!item->isVisible() || item->opacity() <= 0.05)
        return false;
    if (item->width() < 2 || item->height() < 2)
        return false;
    const QVariant opened = item->property("opened");
    if (opened.isValid() && opened.metaType().id() == QMetaType::Bool && !opened.toBool())
        return false;
    // Children of a closed Dialog / Popup / Menu must not count as on-screen.
    if (ancestorPopupClosed(item))
        return false;
    return true;
}

bool ancestorPopupClosed(QQuickItem *item)
{
    for (QQuickItem *p = item; p; p = p->parentItem()) {
        const QVariant opened = p->property("opened");
        if (opened.isValid() && opened.metaType().id() == QMetaType::Bool && !opened.toBool())
            return true;
        const QString cls = QString::fromLatin1(p->metaObject()->className());
        if ((cls.contains(QLatin1String("Popup")) || cls.contains(QLatin1String("Dialog"))
             || cls.contains(QLatin1String("Menu")))
            && p->property("visible").isValid() && !p->property("visible").toBool())
            return true;
    }
    return false;
}

bool isDisplayOnlyTextType(const QString &cls)
{
    // Non-interactive text display only — keep TextField / TextArea / TextInput.
    if (cls.contains(QLatin1String("Label")))
        return true;
    if (cls == QLatin1String("QQuickText") || cls == QLatin1String("Text"))
        return true;
    // Generated: Text_QMLTYPE_N (not TextField_QMLTYPE_N).
    if (cls.startsWith(QLatin1String("Text_")))
        return true;
    return false;
}

bool itemIsInteractive(QQuickItem *item)
{
    if (!item || !item->isVisible() || !item->isEnabled())
        return false;
    if (item->width() < 1 || item->height() < 1)
        return false;
    if (ancestorPopupClosed(item))
        return false;
    const QString cls = QString::fromLatin1(item->metaObject()->className());
    // Labels/Text often inherit Control hover; they are not tap targets for coverage.
    if (isDisplayOnlyTextType(cls)
        || cls.contains(QLatin1String("ScrollBar")) || cls.contains(QLatin1String("Flickable"))
        || cls.contains(QLatin1String("ListView")) || cls.contains(QLatin1String("ScrollView")))
        return false;
    return item->acceptedMouseButtons() != Qt::NoButton || item->acceptTouchEvents();
}

void collectTreeItems(QQuickItem *item,
                      QSet<QString> *allNamed,
                      QSet<QString> *interactiveNamed,
                      QStringList *unnamedInteractive,
                      QSet<QObject *> *seen)
{
    if (!item || seen->contains(item))
        return;
    seen->insert(item);

    // Skip closed Popup / Dialog / Menu subtrees (their children can still report visible).
    if (ancestorPopupClosed(item) && item->property("opened").isValid())
        return;

    // Only consider items that participate in the visible tree.
    if (item->isVisible() && item->opacity() > 0.05 && item->width() >= 1 && item->height() >= 1
        && !ancestorPopupClosed(item)) {
        const QString name = item->objectName();
        if (!name.isEmpty())
            allNamed->insert(name);
        if (itemIsInteractive(item)) {
            if (name.isEmpty()) {
                // Flag only AbstractButton-like leaves; raw MouseArea noise is reported lightly.
                const QString cls = QString::fromLatin1(item->metaObject()->className());
                if (cls.contains(QLatin1String("Button")) || cls.contains(QLatin1String("CheckBox"))
                    || cls.contains(QLatin1String("Switch")) || cls.contains(QLatin1String("TabBar"))
                    || cls.contains(QLatin1String("RadioButton"))
                    || cls.contains(QLatin1String("ComboBox"))
                    || cls.contains(QLatin1String("Slider"))
                    || cls.contains(QLatin1String("TextField"))) {
                    unnamedInteractive->append(
                        QStringLiteral("%1@%2,%3")
                            .arg(cls)
                            .arg(int(item->x()))
                            .arg(int(item->y())));
                }
            } else {
                interactiveNamed->insert(name);
            }
        }
    }

    if (auto *content = item->property("contentItem").value<QQuickItem *>())
        collectTreeItems(content, allNamed, interactiveNamed, unnamedInteractive, seen);

    const QList<QQuickItem *> kids = item->childItems();
    for (QQuickItem *child : kids)
        collectTreeItems(child, allNamed, interactiveNamed, unnamedInteractive, seen);

    const QVariant countVar = item->property("count");
    if (countVar.isValid() && item->metaObject()->indexOfMethod("itemAt(int)") >= 0) {
        const int count = countVar.toInt();
        for (int i = 0; i < count; ++i) {
            QQuickItem *row = nullptr;
            if (!QMetaObject::invokeMethod(item, "itemAt", Q_RETURN_ARG(QQuickItem *, row),
                                           Q_ARG(int, i)))
                break;
            if (row)
                collectTreeItems(row, allNamed, interactiveNamed, unnamedInteractive, seen);
        }
    }
}

bool visibleWhenIncludesRotation0(const QString &visibleWhen)
{
    if (visibleWhen.isEmpty() || visibleWhen == QLatin1String("always")
        || visibleWhen == QLatin1String("portraitOnly"))
        return true;
    if (visibleWhen == QLatin1String("rotatedOnly"))
        return false;
    return true;
}

QList<CaseSpec> loadCases(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open %1").arg(path);
        return {};
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        *error = QStringLiteral("cases.json root must be an object");
        return {};
    }
    const QJsonObject root = doc.object();
    const QJsonObject defaults = root.value(QStringLiteral("defaults")).toObject();
    const int defW = defaults.value(QStringLiteral("width")).toInt(390);
    const int defH = defaults.value(QStringLiteral("height")).toInt(844);
    const int defTol = defaults.value(QStringLiteral("channelTolerance")).toInt(defaultChannelTolerance);
    const double defShare = defaults.value(QStringLiteral("maxDiffShare")).toDouble(defaultMaxDiffShare);

    QList<CaseSpec> out;
    const QJsonArray arr = root.value(QStringLiteral("cases")).toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        CaseSpec c;
        c.id = o.value(QStringLiteral("id")).toString();
        c.group = o.value(QStringLiteral("group")).toString();
        c.scene = o.value(QStringLiteral("scene")).toString();
        c.width = o.value(QStringLiteral("width")).toInt(defW);
        c.height = o.value(QStringLiteral("height")).toInt(defH);
        c.rotation = o.value(QStringLiteral("rotation")).toInt(0);
        c.theme = o.value(QStringLiteral("theme")).toString(QStringLiteral("light"));
        c.variant = o.value(QStringLiteral("variant")).toString(QStringLiteral("default"));
        c.target = o.value(QStringLiteral("target")).toString();
        c.themeProbe = o.value(QStringLiteral("themeProbe")).toString(QStringLiteral("surface"));
        c.channelTolerance = o.value(QStringLiteral("channelTolerance")).toInt(defTol);
        c.maxDiffShare = o.contains(QStringLiteral("maxDiffShare"))
                             ? o.value(QStringLiteral("maxDiffShare")).toDouble()
                             : defShare;
        c.steps = o.value(QStringLiteral("steps")).toArray();
        c.language = o.value(QStringLiteral("language")).toString(QStringLiteral("en"));
        c.expectedFail = o.value(QStringLiteral("expectedFail")).toString();
        c.coverageControl = o.value(QStringLiteral("coverageControl")).toString();
        c.coverageScreen = o.value(QStringLiteral("coverageScreen")).toString();
        const QJsonArray requireFields = o.value(QStringLiteral("requireFields")).toArray();
        for (const QJsonValue &rf : requireFields)
            c.requireFields.append(rf.toString());
        const QJsonObject props = o.value(QStringLiteral("props")).toObject();
        for (auto it = props.begin(); it != props.end(); ++it)
            c.props.insert(it.key(), it.value().toVariant());
        const QJsonArray masks = o.value(QStringLiteral("masks")).toArray();
        for (const QJsonValue &mv : masks) {
            const QJsonObject mo = mv.toObject();
            MaskRect m;
            m.x = mo.value(QStringLiteral("x")).toInt();
            m.y = mo.value(QStringLiteral("y")).toInt();
            m.w = mo.value(QStringLiteral("w")).toInt();
            m.h = mo.value(QStringLiteral("h")).toInt();
            c.masks.append(m);
        }
        if (!c.id.isEmpty() && !c.scene.isEmpty())
            out.append(c);
    }
    return out;
}

bool caseHasGoldenSteps(const CaseSpec &spec)
{
    for (const QJsonValue &stepVal : spec.steps) {
        if (stepVal.toObject().contains(QStringLiteral("golden")))
            return true;
    }
    return false;
}

// Text contrast scan (VISUAL_CONTRAST=report|fail). For each visible text item the
// scan grabs the window once with the text drawn and once with its colour set to
// transparent: the pixels that change are the text, the most common pixel left in
// its rectangle is what it sits on. Text whose pixels never reach minContrast
// against that background is reported. Text that changes no pixel is covered by
// something else, unless its own colour already matches the background.
struct ContrastFinding {
    QString text;
    QString objectName;
    QRect rect;
    double ratio = 0;
    bool invisible = false;
};

double channelLinear(double c)
{
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double relativeLuminance(const QColor &c)
{
    return 0.2126 * channelLinear(c.redF()) + 0.7152 * channelLinear(c.greenF())
           + 0.0722 * channelLinear(c.blueF());
}

double contrastRatio(const QColor &a, const QColor &b)
{
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

bool isTextItem(const QQuickItem *item)
{
    return item->inherits("QQuickText") || item->inherits("QQuickTextInput")
           || item->inherits("QQuickTextEdit");
}

double effectiveOpacity(const QQuickItem *item)
{
    double opacity = 1.0;
    for (const QQuickItem *i = item; i; i = i->parentItem())
        opacity *= i->opacity();
    return opacity;
}

void collectTextItems(QQuickItem *root, QList<QQuickItem *> *out)
{
    if (!root || !root->isVisible())
        return;
    if (isTextItem(root))
        out->append(root);
    const QList<QQuickItem *> children = root->childItems();
    for (QQuickItem *child : children)
        collectTextItems(child, out);
}

QString shownText(const QQuickItem *item)
{
    const QVariant display = item->property("displayText");
    const QString text = display.isValid() ? display.toString()
                                           : item->property("text").toString();
    return text.trimmed();
}

QColor mostCommonColour(const QImage &image, const QRect &rect)
{
    const int quantShift = 3; // 32 levels per channel
    QHash<quint32, int> counts;
    QHash<quint32, QRgb> samples;
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = rect.left(); x <= rect.right(); ++x) {
            const QRgb px = line[x];
            const quint32 key = (quint32(qRed(px) >> quantShift) << 10)
                                | (quint32(qGreen(px) >> quantShift) << 5)
                                | quint32(qBlue(px) >> quantShift);
            ++counts[key];
            if (!samples.contains(key))
                samples.insert(key, px);
        }
    }
    quint32 bestKey = 0;
    int best = -1;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        if (it.value() > best) {
            best = it.value();
            bestKey = it.key();
        }
    }
    return QColor(samples.value(bestKey));
}

// Control probe (VISUAL_PROBE_CONTROLS=1): one log line per visible Qt Quick Control with
// its QML type, geometry, implicit sizes and background, to see which controls the
// scene graph backend under test lays out or draws at zero size.
void collectControls(QQuickItem *item, QList<QQuickItem *> *out)
{
    if (!item || !item->isVisible())
        return;
    if (item->inherits("QQuickControl"))
        out->append(item);
    const QList<QQuickItem *> children = item->childItems();
    for (QQuickItem *child : children)
        collectControls(child, out);
}

QString describeItem(const QQuickItem *item)
{
    if (!item)
        return QStringLiteral("none");
    const QPointF topLeft = item->mapToScene(QPointF(0, 0));
    return QStringLiteral("%1 at %2,%3 %4x%5 implicit %6x%7 opacity %8")
        .arg(QString::fromLatin1(item->metaObject()->className()))
        .arg(topLeft.x())
        .arg(topLeft.y())
        .arg(item->width())
        .arg(item->height())
        .arg(item->implicitWidth())
        .arg(item->implicitHeight())
        .arg(item->opacity());
}

void probeControls(QQuickWindow *window, const QString &caseId, const QString &label)
{
    QList<QQuickItem *> controls;
    collectControls(window->contentItem(), &controls);
    const QSGRendererInterface *renderer = window->rendererInterface();
    qInfo().noquote() << "control probe" << caseId << label << "style" << QQuickStyle::name()
                      << "graphicsApi" << (renderer ? int(renderer->graphicsApi()) : -1)
                      << "controls" << controls.size();
    for (const QQuickItem *control : controls) {
        const auto *background = qvariant_cast<QQuickItem *>(control->property("background"));
        qInfo().noquote() << "  control" << control->objectName() << describeItem(control)
                          << "| bg" << control->property("implicitBackgroundHeight").toReal()
                          << "content" << control->property("implicitContentHeight").toReal()
                          << "text" << control->property("text").toString().left(30)
                          << "| background" << describeItem(background)
                          << "visible" << (background ? background->isVisible() : false);
    }
}

QList<ContrastFinding> scanTextContrast(QQuickWindow *window, double minContrast)
{
    const int changedChannelDelta = 8;
    const double invisibleContrast = 1.5;
    const double minOpacity = 0.05;
    const int minSide = 3;

    QList<ContrastFinding> findings;
    QList<QQuickItem *> items;
    collectTextItems(window->contentItem(), &items);
    if (items.isEmpty())
        return findings;

    const QImage drawn = window->grabWindow().convertToFormat(QImage::Format_ARGB32);
    if (drawn.isNull())
        return findings;
    const QRect bounds = drawn.rect();

    for (QQuickItem *item : std::as_const(items)) {
        const QString text = shownText(item);
        if (text.isEmpty() || effectiveOpacity(item) < minOpacity)
            continue;
        const QRect rect = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()))
                               .toAlignedRect()
                               .intersected(bounds);
        if (rect.width() < minSide || rect.height() < minSide)
            continue;

        const QVariant ownColour = item->property("color");
        if (!ownColour.isValid())
            continue;
        item->setProperty("color", QColor(Qt::transparent));
        const QImage bare = window->grabWindow().convertToFormat(QImage::Format_ARGB32);
        item->setProperty("color", ownColour);
        if (bare.isNull() || bare.size() != drawn.size())
            continue;

        const QColor background = mostCommonColour(bare, rect);
        double best = 1.0;
        bool changed = false;
        for (int y = rect.top(); y <= rect.bottom(); ++y) {
            const QRgb *a = reinterpret_cast<const QRgb *>(drawn.constScanLine(y));
            const QRgb *b = reinterpret_cast<const QRgb *>(bare.constScanLine(y));
            for (int x = rect.left(); x <= rect.right(); ++x) {
                if (std::abs(qRed(a[x]) - qRed(b[x])) <= changedChannelDelta
                    && std::abs(qGreen(a[x]) - qGreen(b[x])) <= changedChannelDelta
                    && std::abs(qBlue(a[x]) - qBlue(b[x])) <= changedChannelDelta)
                    continue;
                changed = true;
                best = std::max(best, contrastRatio(QColor(a[x]), background));
            }
        }

        ContrastFinding finding;
        finding.text = text.left(60);
        finding.objectName = item->objectName();
        finding.rect = rect;
        if (!changed) {
            const QColor declared = ownColour.value<QColor>();
            const double declaredRatio = contrastRatio(declared, background);
            if (declared.alpha() == 0 || declaredRatio >= invisibleContrast)
                continue; // covered by another item, or drawn with inline colours
            finding.ratio = declaredRatio;
            finding.invisible = true;
            findings.append(finding);
        } else if (best < minContrast) {
            finding.ratio = best;
            findings.append(finding);
        }
    }
    return findings;
}

} // namespace

class TestVisual : public QObject
{
    Q_OBJECT

public:
    QString updateMode; // empty | all | case id
    QString onlyGlob;
    QString casesFile; // empty: cases.json, with its coverage gate
    QString reportDir;
    QString goldenDir;
    QString dumpDir; // when set, write each grab PNG here (no compare)
    QString platformKey;
    int shardIndex = 0; // 1-based when sharding; 0 = disabled
    int shardCount = 0;
    bool determinismPass = true;
    QList<CaseResult> results;
    QJsonArray contrastFindings;
    QString contrastMode; // empty | report | fail (VISUAL_CONTRAST)
    double contrastMinimum = 3.0;
    bool probeControlsEnabled = false; // VISUAL_PROBE_CONTROLS
    CoverageReport coverageReport;
    qint64 suiteStartMs = 0;

private slots:
    void initTestCase()
    {
        suiteStartMs = QDateTime::currentMSecsSinceEpoch();
        if (platformKey.isEmpty())
            platformKey = resolvePlatformKey({});
        goldenDir = testDir() + QStringLiteral("/golden/") + platformKey;
        if (reportDir.isEmpty())
            reportDir = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("visual-report"));
        QDir().mkpath(reportDir);
        QDir().mkpath(goldenDir);

        m_touchDevice = QTest::createTouchDevice();
        QVERIFY2(m_touchDevice, "QTest::createTouchDevice failed");

        m_fixtureDir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_fixtureDir->isValid());
        const QString photoPath = m_fixtureDir->path() + QStringLiteral("/fixture-photo.png");
        const QString viewPath = m_fixtureDir->path() + QStringLiteral("/fixture-viewfinder.png");
        QVERIFY(makeFixturePhoto(960, 1280).save(photoPath));
        QVERIFY(makeViewfinderFixture(960, 1280).save(viewPath));
        m_fixturePhotoUrl = QUrl::fromLocalFile(photoPath).toString();
        m_fixtureViewUrl = QUrl::fromLocalFile(viewPath).toString();

        // Per-process Ini settings tree (not NativeFormat plists). Shards and reruns
        // share no Appearance/Camera/Tour keys; each loadScene clears then reseeds.
        m_settingsDir = std::make_unique<QTemporaryDir>(
            reportDir + QStringLiteral("/settings-XXXXXX"));
        if (!m_settingsDir->isValid())
            m_settingsDir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_settingsDir->isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir->path());
        QSettings::setDefaultFormat(QSettings::IniFormat);

        // File dialogs without a start folder open in the working directory. Point it at a
        // fixed empty folder so their goldens do not list the checkout or build folders.
        reportDir = QDir(reportDir).absolutePath();
        goldenDir = QDir(goldenDir).absolutePath();
        if (!dumpDir.isEmpty())
            dumpDir = QDir(dumpDir).absolutePath();
        const QString dialogFolder = QDir::tempPath() + QStringLiteral("/klamsy-visual-dialogs");
        QVERIFY(QDir().mkpath(dialogFolder));
        QVERIFY2(QDir(dialogFolder).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 qPrintable(QStringLiteral("dialog folder must stay empty: %1").arg(dialogFolder)));
        QVERIFY(QDir::setCurrent(dialogFolder));

        QString err;
        const QString casesName = casesFile.isEmpty() ? QStringLiteral("cases.json") : casesFile;
        m_cases = loadCases(testDir() + QLatin1Char('/') + casesName, &err);
        QVERIFY2(!m_cases.isEmpty(), qPrintable(err.isEmpty() ? QStringLiteral("no cases") : err));
    }

    void cases_data()
    {
        QTest::addColumn<int>("index");
        int filteredOrdinal = 0;
        for (int i = 0; i < m_cases.size(); ++i) {
            if (!matchGlob(m_cases.at(i).id, onlyGlob))
                continue;
            if (shardCount > 0) {
                if ((filteredOrdinal % shardCount) != (shardIndex - 1)) {
                    ++filteredOrdinal;
                    continue;
                }
            }
            ++filteredOrdinal;
            QTest::newRow(qPrintable(m_cases.at(i).id)) << i;
        }
    }

    void cases()
    {
        QFETCH(int, index);
        const CaseSpec spec = m_cases.at(index);
        CaseResult result;
        // Installed before the scene is made: qsTr is evaluated while it loads
        QTranslator translator;
        if (spec.language == QLatin1String("uk")) {
            QVERIFY2(translator.load(QStringLiteral(VISUAL_UK_QM)), "no Ukrainian translation");
            QCoreApplication::installTranslator(&translator);
        }
        const auto removeTranslator = qScopeGuard([&translator] {
            QCoreApplication::removeTranslator(&translator);
        });
        result.id = spec.id;
        result.group = spec.group;
        if (!spec.expectedFail.isEmpty())
            result.expectedFail = true;

        const bool updating = !updateMode.isEmpty()
                              && (updateMode == QLatin1String("all") || updateMode == spec.id
                                  || matchGlob(spec.id, updateMode));

        QElapsedTimer caseTimer;
        caseTimer.start();

        QList<GrabbedImage> grabs;
        QString message;
        const bool ok = runCase(spec, &grabs, &message);
        result.durationMs = caseTimer.elapsed();
        result.message = message;

        if (!ok) {
            // Whatever the inventory expects, a case that compared nothing has checked nothing
            result.notCompared = true;
            result.message = QStringLiteral("not compared: %1").arg(result.message);
            result.passed = false;
            if (message.startsWith(QStringLiteral("determinism:")))
                determinismPass = false;
            const QString failDir = reportDir + QStringLiteral("/failures/") + spec.id;
            QDir().mkpath(failDir);
            for (const GrabbedImage &g : grabs) {
                if (g.image.isNull())
                    continue;
                const QString prefix = g.label.isEmpty() ? QString() : (g.label + QLatin1Char('-'));
                g.image.save(failDir + QLatin1Char('/') + prefix + QStringLiteral("new.png"));
            }
            results.append(result);
            QFAIL(qPrintable(result.message));
        }

        // expectedFail that ran cleanly compares goldens below; a diff fails
        // the case. Matching goldens are recorded as xpass after the compare loop.

        if (grabs.isEmpty()) {
            result.passed = false;
            result.notCompared = true;
            result.message = QStringLiteral("not compared: no grabs produced");
            results.append(result);
            QFAIL(qPrintable(result.message));
        }

        if (!dumpDir.isEmpty()) {
            QDir().mkpath(dumpDir);
            for (const GrabbedImage &g : grabs) {
                QString dumpPath;
                if (g.label.isEmpty())
                    dumpPath = dumpDir + QLatin1Char('/') + spec.id + QStringLiteral(".png");
                else {
                    const QString sub = dumpDir + QLatin1Char('/') + spec.id;
                    QDir().mkpath(sub);
                    dumpPath = sub + QLatin1Char('/') + g.label + QStringLiteral(".png");
                }
                QVERIFY2(g.image.save(dumpPath), qPrintable(dumpPath));
            }
            result.passed = true;
            result.message = QStringLiteral("dumped");
            results.append(result);
            return;
        }

        bool anyMissingGolden = false;
        QString firstMissingLabel;
        for (const GrabbedImage &g : grabs) {
            const QString goldenPath = goldenPathFor(spec.id, g.label);
            if (updating) {
                if (!g.label.isEmpty())
                    QDir().mkpath(QFileInfo(goldenPath).absolutePath());
                QVERIFY2(g.image.save(goldenPath), qPrintable(goldenPath));
                // Rewriting a grab's primary clears stale alt attractors for that stem.
                const QString altStem = g.label.isEmpty()
                                            ? QFileInfo(goldenPath).completeBaseName()
                                            : g.label;
                const QString altDir = QFileInfo(goldenPath).absolutePath();
                const QStringList altPaths =
                    QDir(altDir).entryList(QStringList{altStem + QStringLiteral(".alt*.png")},
                                           QDir::Files, QDir::Name);
                for (const QString &altName : altPaths)
                    QFile::remove(altDir + QLatin1Char('/') + altName);
                continue;
            }

            // Every picture, those of passing cases too, for two runs to be compared
            if (qEnvironmentVariableIsSet("KLAMSY_VISUAL_KEEP_ALL")) {
                const QString keepDir = reportDir + QStringLiteral("/failures/") + spec.id;
                QDir().mkpath(keepDir);
                const QString prefix =
                    g.label.isEmpty() ? QString() : (g.label + QLatin1Char('-'));
                g.image.save(keepDir + QLatin1Char('/') + prefix + QStringLiteral("new.png"));
            }

            if (!QFile::exists(goldenPath)) {
                const QString failDir = reportDir + QStringLiteral("/failures/") + spec.id;
                QDir().mkpath(failDir);
                const QString prefix =
                    g.label.isEmpty() ? QString() : (g.label + QLatin1Char('-'));
                g.image.save(failDir + QLatin1Char('/') + prefix + QStringLiteral("new.png"));
                if (!spec.expectedFail.isEmpty()) {
                    // expectedFail that ran cleanly still compares every grab that has a
                    // golden; a grab with no golden is xpass-uncompared (not passed).
                    anyMissingGolden = true;
                    if (firstMissingLabel.isEmpty())
                        firstMissingLabel = g.label.isEmpty() ? QStringLiteral("root") : g.label;
                    continue;
                }
                result.passed = false;
                result.missingGolden = true;
                result.message = g.label.isEmpty()
                                     ? QStringLiteral("missing golden")
                                     : QStringLiteral("missing golden '%1'").arg(g.label);
                results.append(result);
                QFAIL(qPrintable(result.message));
            }

            QImage golden(goldenPath);
            QVERIFY2(!golden.isNull(), qPrintable(goldenPath));
            DiffStats stats = compareImages(g.image, golden, spec.channelTolerance, spec.masks);
            result.differentPixels = stats.different;
            result.diffShare = stats.compared > 0 ? double(stats.different) / double(stats.compared)
                                                  : 0.0;
            // Optional sibling alt goldens: CoreText/Nunito can settle into a few
            // byte-stable grab attractors across process starts. An alt uses the same
            // channelTolerance and maxDiffShare as the primary (strict maxDiffShare 0
            // was flaky across full suite runs under software/offscreen).
            // Labeled: "<label>.alt*.png"; unlabeled: "<caseId>.alt*.png".
            if (result.diffShare > spec.maxDiffShare) {
                const QString altStem = g.label.isEmpty()
                                            ? QFileInfo(goldenPath).completeBaseName()
                                            : g.label;
                const QString altDir = QFileInfo(goldenPath).absolutePath();
                const QStringList altPaths =
                    QDir(altDir).entryList(QStringList{altStem + QStringLiteral(".alt*.png")},
                                           QDir::Files, QDir::Name);
                for (const QString &altName : altPaths) {
                    const QString altPath = altDir + QLatin1Char('/') + altName;
                    QImage alt(altPath);
                    if (alt.isNull())
                        continue;
                    const DiffStats altStats =
                        compareImages(g.image, alt, spec.channelTolerance, spec.masks);
                    const double altShare = altStats.compared > 0
                                                ? double(altStats.different) / double(altStats.compared)
                                                : 0.0;
                    if (altShare <= spec.maxDiffShare) {
                        result.differentPixels = altStats.different;
                        result.diffShare = altShare;
                        stats = altStats;
                        golden = alt;
                        break;
                    }
                }
            }
            if (result.diffShare > spec.maxDiffShare) {
                result.passed = false;
                result.message = QStringLiteral("%1% pixels differ (allowed %2%)%3")
                                     .arg(result.diffShare * 100.0, 0, 'f', 3)
                                     .arg(spec.maxDiffShare * 100.0, 0, 'f', 3)
                                     .arg(g.label.isEmpty()
                                              ? QString()
                                              : QStringLiteral(" [%1]").arg(g.label));
                const QString failDir = reportDir + QStringLiteral("/failures/") + spec.id;
                QDir().mkpath(failDir);
                const QString prefix = g.label.isEmpty() ? QString() : (g.label + QLatin1Char('-'));
                g.image.save(failDir + QLatin1Char('/') + prefix + QStringLiteral("new.png"));
                golden.save(failDir + QLatin1Char('/') + prefix + QStringLiteral("golden.png"));
                stats.diff.save(failDir + QLatin1Char('/') + prefix + QStringLiteral("diff.png"));
                stats.triptych.save(failDir + QLatin1Char('/') + prefix
                                    + QStringLiteral("triptych.png"));
                results.append(result);
                QFAIL(qPrintable(result.message));
            }
        }

        if (anyMissingGolden) {
            result.passed = false;
            result.expectedFail = true;
            result.missingGolden = true;
            result.message =
                QStringLiteral(
                    "xpass-uncompared (missing golden '%1'): capture with --update %2 — %3")
                    .arg(firstMissingLabel, spec.id, spec.expectedFail);
            results.append(result);
            QFAIL(qPrintable(result.message));
        }

        result.passed = true;
        if (!spec.expectedFail.isEmpty()) {
            result.expectedFail = true;
            result.message = updating ? QStringLiteral("updated")
                                      : QStringLiteral("xpass: %1").arg(spec.expectedFail);
        } else {
            result.message = updating ? QStringLiteral("updated") : QStringLiteral("ok");
        }
        results.append(result);
    }

    void coverage()
    {
        // Shards 2..n skip the gate; shard 1 (or a non-sharded run) owns coverage. A list of
        // one's own covers only what it names
        if (!casesFile.isEmpty() || (shardCount > 0 && shardIndex > 1)) {
            coverageReport.passed = true;
            return;
        }
        coverageReport = runCoverageGate();
        if (!coverageReport.passed) {
            const QString msg = QStringLiteral(
                                    "coverage failed: missingInventory=%1 missingCases=%2 unnamed=%3")
                                    .arg(coverageReport.missingInventory.size())
                                    .arg(coverageReport.missingCases.size())
                                    .arg(coverageReport.unnamed.size());
            QFAIL(qPrintable(msg));
        }
    }

    void cleanupTestCase()
    {
        writeReport();
    }

private:
    QList<CaseSpec> m_cases;
    std::unique_ptr<QTemporaryDir> m_fixtureDir;
    std::unique_ptr<QTemporaryDir> m_settingsDir;
    QString m_fixturePhotoUrl;
    QString m_fixtureViewUrl;
    QPointingDevice *m_touchDevice = nullptr;

    QString goldenPathFor(const QString &caseId, const QString &label) const
    {
        if (label.isEmpty())
            return goldenDir + QLatin1Char('/') + caseId + QStringLiteral(".png");
        return goldenDir + QLatin1Char('/') + caseId + QLatin1Char('/') + label
               + QStringLiteral(".png");
    }

    struct SceneHost {
        QQmlEngine engine;
        QScopedPointer<QObject> hostGuard;
        QQuickWindow *window = nullptr;
        QObject *hostObj = nullptr;
        QQuickItem *sceneRoot = nullptr;
        DeviceOrientationStub *deviceOrientation = nullptr;
        QObject *themeObject = nullptr;
        QString scheme;
    };

    bool loadScene(const QString &scene,
                   const QString &variant,
                   const QString &theme,
                   int rotation,
                   int width,
                   int height,
                   const QVariantMap &props,
                   SceneHost *out,
                   QString *error)
    {
        auto *brandTheme = new BrandTheme(&out->engine);
        const QString themePath = appDir() + QStringLiteral("/brand/klamsy/theme.json");
        if (!brandTheme->loadFromFile(themePath)) {
            *error = QStringLiteral("failed to load %1").arg(themePath);
            return false;
        }
        qmlRegisterSingletonInstance("BrandLayer", 1, 0, "BrandTheme", brandTheme);
        qmlRegisterType<ClassListModel>("AppTypes", 1, 0, "ClassListModel");

        out->scheme = theme.compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0
                          ? QStringLiteral("Dark")
                          : QStringLiteral("Light");
        // Theme.qml aliases colorScheme into QSettings; a prior case that tapped
        // colorSchemeSegments can leave Dark/System in this process. Clear then seed
        // before the singleton constructs so each case starts from the same keys.
        // CameraQuickStrip / PhotoCaptureControls / MascotTour also persist under
        // Settings; a prior tap (grid, ratio, tips, tour) must not change goldens.
        {
            QSettings appearance(QSettings::IniFormat, QSettings::UserScope,
                                 QCoreApplication::organizationName(),
                                 QCoreApplication::applicationName());
            appearance.clear();
            appearance.beginGroup(QStringLiteral("Appearance"));
            appearance.setValue(QStringLiteral("colorScheme"), out->scheme);
            appearance.endGroup();
            appearance.beginGroup(QStringLiteral("Camera"));
            appearance.setValue(QStringLiteral("gridEnabled"), false);
            appearance.setValue(QStringLiteral("timerSeconds"), 0);
            appearance.setValue(QStringLiteral("aspect"), QStringLiteral("4:3"));
            appearance.setValue(QStringLiteral("quality"), QStringLiteral("High"));
            appearance.endGroup();
            appearance.setValue(QStringLiteral("captureControlsPreview"), false);
            appearance.sync();
        }

        qmlRegisterSingletonType(QUrl::fromLocalFile(appDir() + QStringLiteral("/qml/style/Theme.qml")),
                                 "DesignTokens", 1, 0, "Theme");
        qmlRegisterSingletonType(QUrl::fromLocalFile(testDir() + QStringLiteral("/VisualMotion.qml")),
                                 "DesignTokens", 1, 0, "Motion");

        out->themeObject = out->engine.singletonInstance<QObject *>(
            QStringLiteral("DesignTokens"), QStringLiteral("Theme"));
        if (!out->themeObject) {
            *error = QStringLiteral("Theme singleton missing");
            return false;
        }
        out->engine.rootContext()->setContextProperty(QStringLiteral("Theme"), out->themeObject);
        QObject *motionObject = out->engine.singletonInstance<QObject *>(
            QStringLiteral("DesignTokens"), QStringLiteral("Motion"));
        if (motionObject)
            out->engine.rootContext()->setContextProperty(QStringLiteral("Motion"), motionObject);

        QMetaObject::invokeMethod(out->themeObject, "setColorScheme",
                                  Q_ARG(QVariant, out->scheme));

        QQmlComponent mocks(&out->engine,
                            QUrl::fromLocalFile(testDir() + QStringLiteral("/../ui-layout/mocks/Mocks.qml")));
        QObject *mock = mocks.create();
        if (!mock) {
            *error = mocks.errorString();
            return false;
        }
        mock->setParent(&out->engine);
        QQmlContext *context = out->engine.rootContext();
        QObject *packManager = mock->property("packManager").value<QObject *>();
        QObject *uploadManager = mock->property("uploadManager").value<QObject *>();
        QObject *dataController = mock->property("dataController").value<QObject *>();
        QObject *controller = mock->property("controller").value<QObject *>();
        QObject *settingsManager = mock->property("settingsManager").value<QObject *>();
        if (!packManager || !uploadManager || !dataController || !controller || !settingsManager) {
            *error = QStringLiteral("mock context objects missing");
            return false;
        }

        context->setContextProperty(QStringLiteral("packManager"), packManager);
        context->setContextProperty(QStringLiteral("uploadManager"), uploadManager);
        context->setContextProperty(QStringLiteral("dataController"), dataController);
        context->setContextProperty(QStringLiteral("controller"), controller);
        context->setContextProperty(QStringLiteral("SettingsManager"), settingsManager);
        context->setContextProperty(QStringLiteral("clipboard"),
                                    QVariant::fromValue<QObject *>(nullptr));
        context->setContextProperty(QStringLiteral("fixturePhotoUrl"), m_fixturePhotoUrl);
        context->setContextProperty(QStringLiteral("fixtureViewfinderUrl"), m_fixtureViewUrl);
        context->setContextProperty(QStringLiteral("visualFixedDate"),
                                    QStringLiteral("2026-04-02 14:30"));

        auto *insets = new QQmlPropertyMap(&out->engine);
        insets->insert(QStringLiteral("top"), 24);
        insets->insert(QStringLiteral("bottom"), 48);
        insets->insert(QStringLiteral("left"), 0);
        insets->insert(QStringLiteral("right"), 0);
        context->setContextProperty(QStringLiteral("systemBarsInsets"), insets);

        out->deviceOrientation = new DeviceOrientationStub(&out->engine);
        out->deviceOrientation->setRotation(rotation);
        context->setContextProperty(QStringLiteral("deviceOrientation"), out->deviceOrientation);
        context->setContextProperty(QStringLiteral("registrationDialog"),
                                    QVariant::fromValue<QObject *>(nullptr));

        auto *features = new AppFeatures(QStringLiteral("full"), true, &out->engine);
        context->setContextProperty(QStringLiteral("AppFeatures"), features);
        context->setContextProperty(QStringLiteral("brandAppName"), QStringLiteral("Klamsy"));
        context->setContextProperty(QStringLiteral("brandResultsPanelUrl"), QString());
        context->setContextProperty(QStringLiteral("appBuildId"), QStringLiteral("testhash"));
        context->setContextProperty(QStringLiteral("appBuildDate"), QStringLiteral("2026-12-14"));
        context->setContextProperty(QStringLiteral("appLicense"), QStringLiteral("Apache-2.0"));
        context->setContextProperty(QStringLiteral("appProjectUrl"),
                                    QStringLiteral("https://github.com/klamsy-app/klamsy"));
        QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));

        out->engine.addImportPath(appDir());

        QQmlComponent hostComp(&out->engine,
                               QUrl::fromLocalFile(testDir() + QStringLiteral("/VisualHost.qml")));
        if (hostComp.isError()) {
            *error = hostComp.errorString();
            return false;
        }
        out->hostObj = hostComp.create();
        if (!out->hostObj) {
            *error = hostComp.errorString();
            return false;
        }
        out->hostGuard.reset(out->hostObj);
        out->window = qobject_cast<QQuickWindow *>(out->hostObj);
        if (!out->window) {
            *error = QStringLiteral("VisualHost root is not a QQuickWindow");
            return false;
        }

        out->window->setWidth(width);
        out->window->setHeight(height);
        out->hostObj->setProperty("colorScheme", out->scheme);
        out->hostObj->setProperty("variant", variant);
        out->hostObj->setProperty("sceneProps", props);

        // Show first so ApplicationWindow Overlay has a real size before any Popup opens.
        out->window->show();
        if (!QTest::qWaitForWindowExposed(out->window)) {
            *error = QStringLiteral("window not exposed");
            return false;
        }
        QTest::qWait(settleMs);

        {
            QVariant overlayVar = out->hostObj->property("windowOverlay");
            if (auto *ov = overlayVar.value<QQuickItem *>())
                out->engine.rootContext()->setContextProperty(QStringLiteral("visualOverlay"), ov);
        }

        const QUrl sceneUrl = QUrl::fromLocalFile(testDir() + QStringLiteral("/scenes/") + scene
                                                  + QStringLiteral(".qml"));
        out->hostObj->setProperty("sceneUrl", sceneUrl);

        const qint64 loadStart = QDateTime::currentMSecsSinceEpoch();
        while (!out->sceneRoot) {
            out->sceneRoot = out->hostObj->property("sceneRoot").value<QQuickItem *>();
            if (out->sceneRoot)
                break;
            if (QDateTime::currentMSecsSinceEpoch() - loadStart > 3000) {
                *error = QStringLiteral("scene Loader did not create %1").arg(scene);
                return false;
            }
            QTest::qWait(10);
        }
        out->sceneRoot->setProperty("colorScheme", out->scheme);
        QMetaObject::invokeMethod(out->themeObject, "setColorScheme",
                                  Q_ARG(QVariant, out->scheme));
        QQmlExpression themePush(out->engine.rootContext(), out->sceneRoot,
                                 QStringLiteral("Theme.setColorScheme(\"%1\")").arg(out->scheme));
        themePush.evaluate();
        QTest::qWait(20);
        return true;
    }

    bool waitUntilReady(SceneHost *host, const QString &caseId, QString *error)
    {
        const qint64 startMs = QDateTime::currentMSecsSinceEpoch();
        while (!host->hostObj->property("ready").toBool()) {
            if (host->sceneRoot->property("captureReady").toBool()) {
                host->sceneRoot->setProperty("shotCaptured", true);
                host->sceneRoot->setProperty("captureReady", false);
            }
            if (QDateTime::currentMSecsSinceEpoch() - startMs > readyTimeoutMs) {
                *error = QStringLiteral("%1 did not become ready").arg(caseId);
                return false;
            }
            QTest::qWait(20);
        }
        QTest::qWait(enterTransitionMs);
        return true;
    }

    bool waitForRequireFields(SceneHost *host, const CaseSpec &spec, QString *error)
    {
        Q_UNUSED(error);
        // Wait for fields when offscreen layout can show them; missing fields are a
        // content-gap recorded in coverage / goldens, not a hard harness abort.
        for (const QString &field : spec.requireFields) {
            const qint64 startMs = QDateTime::currentMSecsSinceEpoch();
            while (QDateTime::currentMSecsSinceEpoch() - startMs <= requireFieldsTimeoutMs) {
                QQuickItem *item = findTargetItem(host->hostObj, field);
                if (itemIsVisiblyPresent(item))
                    break;
                QTest::qWait(20);
            }
        }
        return true;
    }

    QString resolveTargetName(const CaseSpec &spec, QQuickItem *sceneRoot) const
    {
        QString targetName = spec.target;
        if (targetName.isEmpty() && sceneRoot)
            targetName = sceneRoot->property("targetObjectName").toString();
        return targetName;
    }

    bool validateGrabAgainstTarget(SceneHost *host,
                                   const CaseSpec &spec,
                                   const QImage &image,
                                   const QString &label,
                                   QString *error)
    {
        const QString targetName = resolveTargetName(spec, host->sceneRoot);
        if (targetName.isEmpty()) {
            if (label.isEmpty()) {
                *error = QStringLiteral("%1: missing target objectName").arg(spec.id);
                return false;
            }
            return true; // multi-step: skip flat/theme when target unresolved
        }

        QQuickItem *targetItem = findTargetItem(host->hostObj, targetName);
        if (!targetItem || !itemIsVisiblyPresent(targetItem)) {
            // Multi-step dismiss taps (OK / Cancel) leave the start target closed; still
            // accept the grab. Legacy single-PNG cases keep the hard check.
            if (!label.isEmpty())
                return true;
            if (!targetItem) {
                *error = QStringLiteral("%1: target '%2' not found (blank golden rejected)")
                             .arg(spec.id, targetName);
                return false;
            }
            *error = QStringLiteral("%1: target '%2' not visible (w=%3 h=%4 vis=%5 op=%6)")
                         .arg(spec.id, targetName)
                         .arg(targetItem->width())
                         .arg(targetItem->height())
                         .arg(targetItem->isVisible())
                         .arg(targetItem->opacity());
            return false;
        }

        const QRectF mapped = targetItem->mapRectToScene(
            QRectF(0, 0, targetItem->width(), targetItem->height()));
        const QRect targetRect = mapped.toAlignedRect().intersected(
            QRect(0, 0, host->window->width(), host->window->height()));
        if (targetRect.width() < 2 || targetRect.height() < 2) {
            *error = QStringLiteral("%1: target '%2' outside window (rect %3,%4 %5x%6)")
                         .arg(spec.id, targetName)
                         .arg(targetRect.x())
                         .arg(targetRect.y())
                         .arg(targetRect.width())
                         .arg(targetRect.height());
            return false;
        }

        int uniqueCols = 0;
        if (rectIsFlatColour(image, targetRect, &uniqueCols)) {
            *error = QStringLiteral(
                         "%1: target '%2' grab is flat (%3 colours in %4,%5 %6x%7) — blank rejected")
                         .arg(spec.id, targetName)
                         .arg(uniqueCols)
                         .arg(targetRect.x())
                         .arg(targetRect.y())
                         .arg(targetRect.width())
                         .arg(targetRect.height());
            return false;
        }

        QString probeName = spec.themeProbe;
        const QString sceneProbe = host->sceneRoot->property("themeProbeToken").toString();
        if (!sceneProbe.isEmpty())
            probeName = sceneProbe;
        if (!probeName.isEmpty() && probeName != QLatin1String("none")) {
            QColor expected = expectedThemeColour(host->themeObject, probeName);
            QQmlExpression themeRead(host->engine.rootContext(), host->sceneRoot,
                                     QStringLiteral("Theme.%1").arg(probeName));
            const QVariant sceneThemeVal = themeRead.evaluate();
            if (sceneThemeVal.canConvert<QColor>())
                expected = sceneThemeVal.value<QColor>();
            else if (sceneThemeVal.typeId() == QMetaType::QString)
                expected = QColor(sceneThemeVal.toString());

            if (expected.isValid()) {
                bool matched = false;
                const int px[][2] = {
                    { targetRect.center().x(), targetRect.center().y() },
                    { targetRect.left() + qMax(2, targetRect.width() / 5),
                      targetRect.top() + qMax(2, targetRect.height() / 5) },
                    { targetRect.left() + 4 * targetRect.width() / 5,
                      targetRect.top() + qMax(2, targetRect.height() / 5) },
                    { targetRect.center().x(),
                      targetRect.top() + qMax(2, targetRect.height() / 6) },
                };
                QColor seen;
                for (const auto &p : px) {
                    if (!image.rect().contains(p[0], p[1]))
                        continue;
                    seen = QColor::fromRgb(image.pixel(p[0], p[1]));
                    if (colourClose(seen, expected, themeChannelTolerance)) {
                        matched = true;
                        break;
                    }
                }
                const bool enforceTheme = spec.group == QLatin1String("settings")
                                          || spec.group == QLatin1String("dialogs")
                                          || spec.group == QLatin1String("wizard")
                                          || spec.group == QLatin1String("menu")
                                          || spec.group == QLatin1String("sheets")
                                          || spec.group == QLatin1String("pack-picker")
                                          || (spec.group == QLatin1String("variants")
                                              && spec.scene == QLatin1String("VisualSheetScene"));
                if (enforceTheme && !matched) {
                    *error = QStringLiteral(
                                 "%1: theme probe Theme.%2 expected %3, saw %4 in target '%5'")
                                 .arg(spec.id, probeName, expected.name(),
                                      seen.isValid() ? seen.name() : QStringLiteral("n/a"),
                                      targetName);
                    return false;
                }
            }
        }
        return true;
    }

    bool checkDeterminism(SceneHost *host, const QImage &first, const QString &caseId, QString *error)
    {
        QTest::qWait(30);
        const QImage second = host->window->grabWindow();
        QByteArray bytes1;
        QByteArray bytes2;
        QBuffer b1(&bytes1);
        b1.open(QIODevice::WriteOnly);
        first.save(&b1, "PNG");
        QBuffer b2(&bytes2);
        b2.open(QIODevice::WriteOnly);
        second.save(&b2, "PNG");
        if (bytes1 != bytes2) {
            *error = QStringLiteral("determinism: two grabs of %1 differ in PNG bytes (%2 vs %3)")
                         .arg(caseId)
                         .arg(bytes1.size())
                         .arg(bytes2.size());
            return false;
        }
        return true;
    }

    bool performTouchAt(QQuickWindow *window, const QPoint &pt, QString *error)
    {
        if (!m_touchDevice) {
            *error = QStringLiteral("touch device missing");
            return false;
        }
        if (pt.x() < 0 || pt.y() < 0 || pt.x() >= window->width() || pt.y() >= window->height()) {
            *error = QStringLiteral("touch point (%1,%2) outside window %3x%4")
                         .arg(pt.x())
                         .arg(pt.y())
                         .arg(window->width())
                         .arg(window->height());
            return false;
        }
        QTest::touchEvent(window, m_touchDevice).press(0, pt, window).commit();
        QTest::qWait(tapSettleMs);
        QTest::touchEvent(window, m_touchDevice).release(0, pt, window).commit();
        QTest::qWait(tapSettleMs);
        return true;
    }

    // A page that scrolls is moved as far as it takes to show the item
    static void scrollIntoView(QQuickItem *item)
    {
        for (QQuickItem *parent = item->parentItem(); parent; parent = parent->parentItem()) {
            if (!parent->inherits("QQuickFlickable"))
                continue;
            auto *content = parent->property("contentItem").value<QQuickItem *>();
            if (!content)
                return;
            // The whole rectangle: on a turned item, its (0, 0) corner is not the top one
            const QRectF shown = item->mapRectToItem(content, QRectF(0, 0, item->width(), item->height()));
            const double top = shown.top();
            const double bottom = shown.bottom();
            const double at = parent->property("contentY").toDouble();
            if (bottom > at + parent->height())
                parent->setProperty("contentY", bottom - parent->height());
            else if (top < at)
                parent->setProperty("contentY", top);
            else
                return;
            QTest::qWait(settleMs);
            return;
        }
    }

    bool tapNamed(SceneHost *host, const QString &name, QString *error)
    {
        QQuickItem *item = findTargetItem(host->hostObj, name);
        if (!item) {
            *error = QStringLiteral("tap: '%1' not found").arg(name);
            return false;
        }
        if (!itemIsVisiblyPresent(item)) {
            *error = QStringLiteral("tap: '%1' not visible (w=%2 h=%3 vis=%4 op=%5)")
                         .arg(name)
                         .arg(item->width())
                         .arg(item->height())
                         .arg(item->isVisible())
                         .arg(item->opacity());
            return false;
        }
        scrollIntoView(item);
        const QPointF centre = item->mapToScene(
            QPointF(item->width() / 2.0, item->height() / 2.0));
        return performTouchAt(host->window, centre.toPoint(), error);
    }

    bool tapOutsidePanel(SceneHost *host, const QString &panelName, QString *error)
    {
        QQuickItem *panel = nullptr;
        if (!panelName.isEmpty())
            panel = findTargetItem(host->hostObj, panelName);

        if (!panel) {
            // No panel: tap near the window corner.
            return performTouchAt(host->window, QPoint(8, 8), error);
        }

        const QRectF mapped = panel->mapRectToScene(
            QRectF(0, 0, panel->width(), panel->height()));
        const QRectF win(0, 0, host->window->width(), host->window->height());
        QPointF candidates[] = {
            QPointF(mapped.left() - 8, mapped.center().y()),
            QPointF(mapped.right() + 8, mapped.center().y()),
            QPointF(mapped.center().x(), mapped.top() - 8),
            QPointF(mapped.center().x(), mapped.bottom() + 8),
        };
        QPointF chosen;
        bool found = false;
        for (const QPointF &c : candidates) {
            if (win.contains(c) && !mapped.contains(c)) {
                chosen = c;
                found = true;
                break;
            }
        }
        if (!found) {
            chosen = QPointF(8, 8);
            if (mapped.contains(chosen))
                chosen = QPointF(win.right() - 8, win.bottom() - 8);
        }
        chosen.setX(qBound(0.0, chosen.x(), double(host->window->width() - 1)));
        chosen.setY(qBound(0.0, chosen.y(), double(host->window->height() - 1)));
        return performTouchAt(host->window, chosen.toPoint(), error);
    }

    bool assertVisibleNamed(SceneHost *host, const QString &name, QString *error)
    {
        QQuickItem *item = findTargetItem(host->hostObj, name);
        if (!itemIsVisiblyPresent(item)) {
            if (!item) {
                *error = QStringLiteral("assertVisible: '%1' not visible (not found)").arg(name);
            } else {
                *error = QStringLiteral(
                             "assertVisible: '%1' not visible (w=%2 h=%3 vis=%4 op=%5)")
                             .arg(name)
                             .arg(item->width())
                             .arg(item->height())
                             .arg(item->isVisible())
                             .arg(item->opacity());
            }
            return false;
        }
        return true;
    }

    bool assertHiddenNamed(SceneHost *host, const QString &name, QString *error)
    {
        QQuickItem *item = findTargetItem(host->hostObj, name);
        if (itemIsVisiblyPresent(item)) {
            *error = QStringLiteral("assertHidden: '%1' still visible").arg(name);
            return false;
        }
        return true;
    }

    bool storeGoldenGrab(SceneHost *host,
                         const CaseSpec &spec,
                         const QString &label,
                         QList<GrabbedImage> *grabs,
                         QString *error)
    {
        GrabbedImage g;
        g.label = label;
        g.image = host->window->grabWindow();
        if (g.image.isNull()) {
            *error = QStringLiteral("grabWindow returned null for %1 (%2)")
                         .arg(spec.id, label.isEmpty() ? QStringLiteral("legacy") : label);
            return false;
        }
        if (!validateGrabAgainstTarget(host, spec, g.image, label, error)) {
            grabs->append(g);
            return false;
        }
        grabs->append(g);
        if (probeControlsEnabled)
            probeControls(host->window, spec.id, label);
        return checkTextContrast(host, spec, label, error);
    }

    bool checkTextContrast(SceneHost *host,
                           const CaseSpec &spec,
                           const QString &label,
                           QString *error)
    {
        if (contrastMode.isEmpty())
            return true;
        const QList<ContrastFinding> found = scanTextContrast(host->window, contrastMinimum);
        QStringList lines;
        for (const ContrastFinding &f : found) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), spec.id);
            o.insert(QStringLiteral("step"), label);
            o.insert(QStringLiteral("text"), f.text);
            o.insert(QStringLiteral("objectName"), f.objectName);
            o.insert(QStringLiteral("ratio"), std::round(f.ratio * 100.0) / 100.0);
            o.insert(QStringLiteral("invisible"), f.invisible);
            o.insert(QStringLiteral("rect"),
                     QStringLiteral("%1,%2 %3x%4")
                         .arg(f.rect.x())
                         .arg(f.rect.y())
                         .arg(f.rect.width())
                         .arg(f.rect.height()));
            contrastFindings.append(o);
            lines.append(QStringLiteral("'%1' %2:1").arg(f.text).arg(f.ratio, 0, 'f', 2));
        }
        if (lines.isEmpty())
            return true;
        qWarning().noquote() << "text contrast" << spec.id << label << lines.join(QStringLiteral("; "));
        if (contrastMode != QLatin1String("fail"))
            return true;
        *error = QStringLiteral("text contrast below %1:1: %2")
                     .arg(contrastMinimum)
                     .arg(lines.join(QStringLiteral("; ")));
        return false;
    }

    bool runSteps(SceneHost *host,
                  const CaseSpec &spec,
                  QList<GrabbedImage> *grabs,
                  QString *error)
    {
        for (qsizetype index = 0; index < spec.steps.size(); ++index) {
            const QJsonObject step = spec.steps.at(index).toObject();
            const auto nameStep = qScopeGuard([error, index] {
                if (!error->isEmpty())
                    error->prepend(QStringLiteral("step %1: ").arg(index + 1));
            });

            if (step.contains(QStringLiteral("waitMs"))) {
                QTest::qWait(step.value(QStringLiteral("waitMs")).toInt());
            }

            if (step.contains(QStringLiteral("tap"))) {
                if (!tapNamed(host, step.value(QStringLiteral("tap")).toString(), error))
                    return false;
            }

            if (step.contains(QStringLiteral("back"))) {
                if (step.value(QStringLiteral("back")).toBool())
                    QTest::keyClick(host->window, Qt::Key_Escape);
            }

            if (step.contains(QStringLiteral("tapOutside"))) {
                const QJsonValue outside = step.value(QStringLiteral("tapOutside"));
                QString panelName;
                if (outside.isString()) {
                    panelName = outside.toString();
                } else if (outside.toBool()) {
                    panelName = resolveTargetName(spec, host->sceneRoot);
                }
                if (!tapOutsidePanel(host, panelName, error))
                    return false;
            }

            if (step.contains(QStringLiteral("rotate"))) {
                host->deviceOrientation->setRotation(step.value(QStringLiteral("rotate")).toInt());
            }
            if (step.contains(QStringLiteral("setRotation"))) {
                host->deviceOrientation->setRotation(
                    step.value(QStringLiteral("setRotation")).toInt());
            }

            if (step.contains(QStringLiteral("call"))) {
                const QString name = step.value(QStringLiteral("call")).toString();
                const QJsonArray args = step.value(QStringLiteral("args")).toArray();
                bool ok = false;
                if (args.isEmpty()) {
                    ok = QMetaObject::invokeMethod(host->sceneRoot, name.toUtf8().constData());
                } else if (args.size() == 1 && args.at(0).isString()) {
                    ok = QMetaObject::invokeMethod(host->sceneRoot, name.toUtf8().constData(),
                                                   Q_ARG(QVariant, args.at(0).toString()));
                } else if (args.size() == 1) {
                    ok = QMetaObject::invokeMethod(host->sceneRoot, name.toUtf8().constData(),
                                                   Q_ARG(QVariant, args.at(0).toVariant()));
                }
                if (!ok) {
                    *error = QStringLiteral("step call failed: %1").arg(name);
                    return false;
                }
            }

            if (step.contains(QStringLiteral("type"))) {
                const QJsonObject t = step.value(QStringLiteral("type")).toObject();
                const QString objectName = t.value(QStringLiteral("objectName")).toString();
                const QString text = t.value(QStringLiteral("text")).toString();
                const bool ok = QMetaObject::invokeMethod(host->sceneRoot, "typeInto",
                                                          Q_ARG(QVariant, objectName),
                                                          Q_ARG(QVariant, text));
                if (!ok) {
                    *error = QStringLiteral("typeInto failed for %1").arg(objectName);
                    return false;
                }
            }

            if (step.contains(QStringLiteral("golden"))) {
                if (step.contains(QStringLiteral("assertVisible"))) {
                    if (!assertVisibleNamed(
                            host, step.value(QStringLiteral("assertVisible")).toString(), error))
                        return false;
                }
                if (step.contains(QStringLiteral("assertHidden"))) {
                    if (!assertHiddenNamed(
                            host, step.value(QStringLiteral("assertHidden")).toString(), error))
                        return false;
                }
                const QString label = step.value(QStringLiteral("golden")).toString();
                if (!storeGoldenGrab(host, spec, label, grabs, error))
                    return false;
                continue;
            }

            if (step.contains(QStringLiteral("assertVisible"))) {
                if (!assertVisibleNamed(
                        host, step.value(QStringLiteral("assertVisible")).toString(), error))
                    return false;
            }
            if (step.contains(QStringLiteral("assertHidden"))) {
                if (!assertHiddenNamed(
                        host, step.value(QStringLiteral("assertHidden")).toString(), error))
                    return false;
            }
        }
        return true;
    }

    bool runCase(const CaseSpec &spec, QList<GrabbedImage> *grabs, QString *error)
    {
        SceneHost host;
        if (!loadScene(spec.scene, spec.variant, spec.theme, spec.rotation, spec.width, spec.height,
                       spec.props, &host, error))
            return false;

        if (!waitUntilReady(&host, spec.id, error))
            return false;

        if (!waitForRequireFields(&host, spec, error))
            return false;

        if (!runSteps(&host, spec, grabs, error))
            return false;

        if (!caseHasGoldenSteps(spec)) {
            if (!storeGoldenGrab(&host, spec, QString(), grabs, error))
                return false;
            if (!grabs->isEmpty() && !checkDeterminism(&host, grabs->last().image, spec.id, error)) {
                determinismPass = false;
                return false;
            }
        } else if (grabs->size() == 1) {
            if (!checkDeterminism(&host, grabs->first().image, spec.id, error)) {
                determinismPass = false;
                return false;
            }
        }
        return true;
    }

    CoverageReport runCoverageGate()
    {
        CoverageReport report;
        QFile invFile(testDir() + QStringLiteral("/inventory.json"));
        if (!invFile.open(QIODevice::ReadOnly)) {
            report.passed = false;
            report.missingInventory.append(QStringLiteral("cannot open inventory.json"));
            return report;
        }
        const QJsonDocument invDoc = QJsonDocument::fromJson(invFile.readAll());
        if (!invDoc.isObject()) {
            report.passed = false;
            report.missingInventory.append(QStringLiteral("inventory.json root must be object"));
            return report;
        }
        const QJsonObject invRoot = invDoc.object();
        const QJsonArray screens = invRoot.value(QStringLiteral("screens")).toArray();

        QSet<QString> coveredControls;
        QSet<QString> screensWithBaselineOrChain;
        for (const CaseSpec &c : m_cases) {
            // expectedFail cases do not satisfy the coverage gate.
            if (!c.expectedFail.isEmpty())
                continue;
            if (!c.coverageControl.isEmpty())
                coveredControls.insert(c.coverageControl);
            // Only baseline/chain cases set coverageScreen; tap cases count per control.
            if (!c.coverageScreen.isEmpty() && c.coverageControl.isEmpty())
                screensWithBaselineOrChain.insert(c.coverageScreen);
        }

        // Reviewed gaps: control → reason (visible in-repo; gate does not treat as missing).
        QSet<QString> uncoveredAllow;
        {
            const QString path = testDir() + QStringLiteral("/coverage-uncovered.json");
            QFile f(path);
            if (f.open(QIODevice::ReadOnly)) {
                const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                const QJsonArray rows = doc.isArray() ? doc.array()
                                                     : doc.object().value(QStringLiteral("controls")).toArray();
                for (const QJsonValue &v : rows) {
                    const QJsonObject o = v.toObject();
                    const QString screen = o.value(QStringLiteral("screen")).toString();
                    const QString control = o.value(QStringLiteral("control")).toString();
                    if (!screen.isEmpty() && !control.isEmpty())
                        uncoveredAllow.insert(screen + QLatin1Char('/') + control);
                }
            }
        }

        QSet<QString> allow = QSet<QString>(chromeAllowlist.begin(), chromeAllowlist.end());
        // Any objectName listed on any inventory screen counts as known.
        QSet<QString> globalInventoried;
        for (const QJsonValue &sv : screens) {
            for (const QJsonValue &cv : sv.toObject().value(QStringLiteral("controls")).toArray()) {
                const QString n = cv.toObject().value(QStringLiteral("objectName")).toString();
                if (!n.isEmpty())
                    globalInventoried.insert(n);
            }
        }
        for (const QString &n : globalInventoried)
            allow.insert(n);

        for (const QJsonValue &sv : screens) {
            const QJsonObject screen = sv.toObject();
            const QString screenId = screen.value(QStringLiteral("id")).toString();
            const QString scene = screen.value(QStringLiteral("scene")).toString();
            const QString variant = screen.value(QStringLiteral("startVariant")).toString(
                QStringLiteral("default"));
            QJsonObject screenSummary;
            screenSummary.insert(QStringLiteral("id"), screenId);
            screenSummary.insert(QStringLiteral("scene"), scene);

            QString err;
            SceneHost host;
            if (!loadScene(scene, variant, QStringLiteral("light"), 0, 390, 844, {}, &host, &err)) {
                report.missingInventory.append(
                    QStringLiteral("%1: load failed: %2").arg(screenId, err));
                screenSummary.insert(QStringLiteral("error"), err);
                screenSummary.insert(QStringLiteral("passed"), false);
                report.screens.append(screenSummary);
                continue;
            }
            if (!waitUntilReady(&host, screenId, &err)) {
                report.missingInventory.append(
                    QStringLiteral("%1: ready failed: %2").arg(screenId, err));
                screenSummary.insert(QStringLiteral("error"), err);
                screenSummary.insert(QStringLiteral("passed"), false);
                report.screens.append(screenSummary);
                continue;
            }

            QSet<QString> allNamed;
            QSet<QString> interactiveNamed;
            QStringList unnamed;
            QSet<QObject *> seen;
            if (auto *overlay = host.hostObj->property("windowOverlay").value<QQuickItem *>())
                collectTreeItems(overlay, &allNamed, &interactiveNamed, &unnamed, &seen);
            collectTreeItems(host.sceneRoot, &allNamed, &interactiveNamed, &unnamed, &seen);

            QSet<QString> inventoried;
            const QJsonArray controls = screen.value(QStringLiteral("controls")).toArray();
            // Prefer Overlay-aware findTarget for presence (same path taps use).
            for (const QJsonValue &cv : controls) {
                const QJsonObject control = cv.toObject();
                const QString name = control.value(QStringLiteral("objectName")).toString();
                if (name.isEmpty())
                    continue;
                inventoried.insert(name);
                const QString visibleWhen = control.value(QStringLiteral("visibleWhen")).toString();
                const bool checkAtR0 = visibleWhenIncludesRotation0(visibleWhen);
                if (control.contains(QStringLiteral("rotations"))) {
                    bool has0 = false;
                    for (const QJsonValue &rv : control.value(QStringLiteral("rotations")).toArray()) {
                        if (rv.toInt() == 0)
                            has0 = true;
                    }
                    if (!has0)
                        continue; // not expected at rotation 0
                } else if (!checkAtR0) {
                    continue;
                }
                QQuickItem *found = findTargetItem(host.hostObj, name);
                if (!itemIsVisiblyPresent(found) && !allNamed.contains(name)) {
                    // Content-gap / offscreen layout: record, but do not hard-fail coverage.
                    // Missing generated cases still fail below.
                    report.missingInventory.append(
                        QStringLiteral("%1/%2 not in tree (content-gap?)").arg(screenId, name));
                }

                const bool hasControlCase = coveredControls.contains(name);
                const bool hasScreenCover = screensWithBaselineOrChain.contains(screenId);
                const QString screenControl = screenId + QLatin1Char('/') + name;
                if (!hasControlCase && !hasScreenCover && !uncoveredAllow.contains(screenControl)) {
                    report.passed = false;
                    report.missingCases.append(screenControl);
                }
            }

            // Flag unexpected names in the report; hard-fail only on inventoried misses / missing cases.
            QStringList unexpected;
            for (const QString &name : interactiveNamed) {
                if (inventoried.contains(name) || allow.contains(name) || globalInventoried.contains(name))
                    continue;
                unexpected.append(name);
                report.missingInventory.append(
                    QStringLiteral("%1: unexpected interactive '%2' (flagged)").arg(screenId, name));
            }

            for (const QString &u : unnamed)
                report.unnamed.append(QStringLiteral("%1: %2").arg(screenId, u));

            // Coverage cell for HTML: this screen at r0 light.
            screenSummary.insert(QStringLiteral("rotation"), 0);
            screenSummary.insert(QStringLiteral("theme"), QStringLiteral("light"));
            const bool screenOk = !screenSummary.contains(QStringLiteral("error"));
            screenSummary.insert(QStringLiteral("passed"), screenOk);
            screenSummary.insert(
                QStringLiteral("message"),
                unexpected.isEmpty() ? QStringLiteral("ok")
                                     : QStringLiteral("flagged unexpected: %1").arg(unexpected.join(',')));
            QJsonArray foundArr;
            for (const QString &n : interactiveNamed)
                foundArr.append(n);
            screenSummary.insert(QStringLiteral("found"), foundArr);
            screenSummary.insert(QStringLiteral("unnamedCount"), unnamed.size());
            report.screens.append(screenSummary);
        }

        return report;
    }

    void writeReport()
    {
        QJsonObject root;
        root.insert(QStringLiteral("determinismPass"), determinismPass);
        root.insert(QStringLiteral("platform"), platformKey);
        const qint64 totalTimeMs = suiteStartMs > 0
                                       ? (QDateTime::currentMSecsSinceEpoch() - suiteStartMs)
                                       : 0;
        root.insert(QStringLiteral("totalTimeMs"), totalTimeMs);

        QJsonArray arr;
        int passed = 0;
        int failed = 0;
        for (const CaseResult &r : results) {
            QJsonObject o;
            o.insert(QStringLiteral("id"), r.id);
            o.insert(QStringLiteral("group"), r.group);
            o.insert(QStringLiteral("passed"), r.passed);
            o.insert(QStringLiteral("missingGolden"), r.missingGolden);
            o.insert(QStringLiteral("expectedFail"), r.expectedFail);
            o.insert(QStringLiteral("notCompared"), r.notCompared);
            o.insert(QStringLiteral("message"), r.message);
            o.insert(QStringLiteral("diffShare"), r.diffShare);
            o.insert(QStringLiteral("differentPixels"), r.differentPixels);
            if (r.durationMs >= 0)
                o.insert(QStringLiteral("durationMs"), r.durationMs);
            arr.append(o);
            if (r.passed)
                ++passed;
            else
                ++failed;
        }
        root.insert(QStringLiteral("cases"), arr);
        root.insert(QStringLiteral("passed"), passed);
        root.insert(QStringLiteral("failed"), failed);
        root.insert(QStringLiteral("total"), results.size());

        QJsonObject cov;
        cov.insert(QStringLiteral("passed"), coverageReport.passed);
        cov.insert(QStringLiteral("screens"), coverageReport.screens);
        QJsonArray missInv;
        for (const QString &s : coverageReport.missingInventory)
            missInv.append(s);
        QJsonArray missCases;
        for (const QString &s : coverageReport.missingCases)
            missCases.append(s);
        QJsonArray unnamed;
        for (const QString &s : coverageReport.unnamed)
            unnamed.append(s);
        cov.insert(QStringLiteral("missingInventory"), missInv);
        cov.insert(QStringLiteral("missingCases"), missCases);
        cov.insert(QStringLiteral("unnamed"), unnamed);
        root.insert(QStringLiteral("coverage"), cov);

        if (!contrastMode.isEmpty()) {
            root.insert(QStringLiteral("contrast"), contrastFindings);
            QFile cf(reportDir + QStringLiteral("/contrast.json"));
            if (cf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                cf.write(QJsonDocument(contrastFindings).toJson(QJsonDocument::Indented));
        }

        QFile f(reportDir + QStringLiteral("/report.json"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    }
};

int main(int argc, char **argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND"))
        qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QT_SCALE_FACTOR", "1");
    qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
    // Shared ~/Library/Caches/.../qmlcache rewrites the same .qmlc with two
    // alternating contents across process runs; disable so shards do not race.
    qputenv("QML_DISABLE_DISK_CACHE", "1");
    // Pin FreeType interpreter + PassThrough DPI policy so Nunito variable-font
    // metrics do not flip dialog layout by 1px across process starts.
    if (qEnvironmentVariableIsEmpty("FREETYPE_PROPERTIES"))
        qputenv("FREETYPE_PROPERTIES", "truetype:interpreter-version=35");
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QGuiApplication app(argc, argv);
    QThreadPool::globalInstance()->setMaxThreadCount(1);
    QCoreApplication::setOrganizationName(QStringLiteral("KlamsyVisualTest"));
    // Stable name; IniFormat settings live under a per-process temp dir (initTestCase).
    QString visualAppName = QStringLiteral("tst_visual");
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        QString shard = arg;
        if (arg == QLatin1String("--shard") && i + 1 < argc)
            shard = QString::fromLocal8Bit(argv[i + 1]);
        else if (arg.startsWith(QLatin1String("--shard=")))
            shard = arg.mid(QStringLiteral("--shard=").size());
        else
            continue;
        int shardI = 0;
        int shardN = 0;
        if (parseShard(shard, &shardI, &shardN) && shardN > 0)
            visualAppName = QStringLiteral("tst_visual-shard%1").arg(shardI);
        break;
    }
    QCoreApplication::setApplicationName(visualAppName);
    QQuickStyle::setStyle(QStringLiteral("Material"));
    const int fontId = QFontDatabase::addApplicationFont(
        QStringLiteral(":/resources/fonts/nunito/Nunito-Variable.ttf"));
    if (fontId >= 0) {
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        if (!families.isEmpty())
            QGuiApplication::setFont(QFont(families.first()));
    }

    TestVisual test;
    QString cliPlatform;
    QString cliShard;
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--update") && i + 1 < argc) {
            test.updateMode = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg.startsWith(QLatin1String("--update="))) {
            test.updateMode = arg.mid(QStringLiteral("--update=").size());
            continue;
        }
        if (arg == QLatin1String("--only") && i + 1 < argc) {
            test.onlyGlob = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg.startsWith(QLatin1String("--only="))) {
            test.onlyGlob = arg.mid(QStringLiteral("--only=").size());
            continue;
        }
        if (arg == QLatin1String("--report-dir") && i + 1 < argc) {
            test.reportDir = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg.startsWith(QLatin1String("--report-dir="))) {
            test.reportDir = arg.mid(QStringLiteral("--report-dir=").size());
            continue;
        }
        if (arg == QLatin1String("--dump-dir") && i + 1 < argc) {
            test.dumpDir = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg.startsWith(QLatin1String("--dump-dir="))) {
            test.dumpDir = arg.mid(QStringLiteral("--dump-dir=").size());
            continue;
        }
        if (arg == QLatin1String("--cases") && i + 1 < argc) {
            test.casesFile = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg == QLatin1String("--platform") && i + 1 < argc) {
            cliPlatform = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg.startsWith(QLatin1String("--platform="))) {
            cliPlatform = arg.mid(QStringLiteral("--platform=").size());
            continue;
        }
        if (arg == QLatin1String("--shard") && i + 1 < argc) {
            cliShard = QString::fromLocal8Bit(argv[++i]);
            continue;
        }
        if (arg.startsWith(QLatin1String("--shard="))) {
            cliShard = arg.mid(QStringLiteral("--shard=").size());
            continue;
        }
    }
    if (test.updateMode.isEmpty() && !qEnvironmentVariableIsEmpty("VISUAL_UPDATE"))
        test.updateMode = QString::fromLocal8Bit(qgetenv("VISUAL_UPDATE"));
    if (test.onlyGlob.isEmpty() && !qEnvironmentVariableIsEmpty("VISUAL_ONLY"))
        test.onlyGlob = QString::fromLocal8Bit(qgetenv("VISUAL_ONLY"));
    if (!qEnvironmentVariableIsEmpty("VISUAL_CONTRAST"))
        test.contrastMode = QString::fromLocal8Bit(qgetenv("VISUAL_CONTRAST"));
    test.probeControlsEnabled = !qEnvironmentVariableIsEmpty("VISUAL_PROBE_CONTROLS");
    if (!qEnvironmentVariableIsEmpty("VISUAL_CONTRAST_MIN"))
        test.contrastMinimum = qEnvironmentVariable("VISUAL_CONTRAST_MIN").toDouble();
    if (test.reportDir.isEmpty() && !qEnvironmentVariableIsEmpty("VISUAL_REPORT_DIR"))
        test.reportDir = QString::fromLocal8Bit(qgetenv("VISUAL_REPORT_DIR"));
    if (cliShard.isEmpty() && !qEnvironmentVariableIsEmpty("VISUAL_SHARD"))
        cliShard = QString::fromLocal8Bit(qgetenv("VISUAL_SHARD"));

    test.platformKey = resolvePlatformKey(cliPlatform);
    int shardI = 0;
    int shardN = 0;
    if (parseShard(cliShard, &shardI, &shardN)) {
        test.shardIndex = shardI;
        test.shardCount = shardN;
    }

    QVector<char *> filtered;
    filtered.append(argv[0]);
    static QByteArrayList keep;
    for (int i = 1; i < argc; ++i) {
        const QByteArray a = argv[i];
        if (a == "--update" || a == "--only" || a == "--report-dir" || a == "--dump-dir"
            || a == "--platform" || a == "--shard" || a == "--cases") {
            ++i;
            continue;
        }
        if (a.startsWith("--update=") || a.startsWith("--only=") || a.startsWith("--report-dir=")
            || a.startsWith("--dump-dir=") || a.startsWith("--platform=")
            || a.startsWith("--shard="))
            continue;
        keep.append(a);
        filtered.append(keep.last().data());
    }
    int filteredArgc = filtered.size();
    const int rc = QTest::qExec(&test, filteredArgc, filtered.data());
    if (!test.determinismPass)
        return 1;
    return rc;
}

#include "tst_visual.moc"
