#include <QPalette>
#include <QDateTime>
#include <QPalette>
#include <QDir>
#include <QDirIterator>
#include <QFontDatabase>
#include <QRawFont>
#include <QRegularExpression>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QJSValue>
#include <QPointingDevice>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQmlPropertyMap>
#include <qqml.h>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickView>
#include <QScopeGuard>
#include <QVariantMap>
#include <QtTest>

#include "appfeatures.h"
#include "brandtheme.h"
#include "classlistmodel.h"

#ifndef APP_DIR
#define APP_DIR TEST_DIR "/../.."
#endif

// Shows each QML page in a window of a phone's size, upright and on its side, and
//  1. measures it with scenes/Checks.js (nothing outside the window, dialogs centred, every button
//     reachable): the same answer on every machine, so it always runs;
//  2. when UI_LAYOUT_GOLDEN is set, compares the picture with golden/<case>.png:
//        UI_LAYOUT_GOLDEN=compare   fails when more than a small share of pixels differ
//        UI_LAYOUT_GOLDEN=update    writes the pictures again
//     The pictures depend on the fonts of the machine, so they are made and compared on one
//     machine and Qt version (see tests/ui-layout/README.md). The actual picture and a picture of
//     the differences are written to ui-out/ next to the executable.

namespace {

constexpr int channelTolerance = 24;       // a pixel differs when a channel differs by more than this
constexpr double allowedDifferentShare = 0.003; // of all the pixels
constexpr int settleMs = 700;              // the dialogs fade in

const QSize portrait(412, 915);
const QSize landscape(915, 412);
const QSize small(360, 640);

QString testDir() { return QStringLiteral(TEST_DIR); }

// Stubs Android DeviceOrientation for scenes that release the portrait lock for IME.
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

    Q_INVOKABLE void setPortraitScreen(bool active)
    {
        ++m_setPortraitCalls;
        m_lastPortraitActive = active;
        if (!active) {
            ++m_unlockCalls;
            if (m_rotation != 0) {
                m_savedRotation = m_rotation;
                setRotation(0);
            }
        } else {
            ++m_lockCalls;
            if (m_savedRotation != 0) {
                const int restore = m_savedRotation;
                m_savedRotation = 0;
                setRotation(restore);
            }
        }
    }

    Q_INVOKABLE int setPortraitCallCount() const { return m_setPortraitCalls; }
    Q_INVOKABLE int unlockCallCount() const { return m_unlockCalls; }
    Q_INVOKABLE int lockCallCount() const { return m_lockCalls; }
    Q_INVOKABLE bool lastPortraitActive() const { return m_lastPortraitActive; }

signals:
    void rotationChanged();

private:
    int m_rotation = 0;
    int m_savedRotation = 0;
    int m_setPortraitCalls = 0;
    int m_unlockCalls = 0;
    int m_lockCalls = 0;
    bool m_lastPortraitActive = true;
};

// Binding TypeErrors (parent.width after removeItem) go through qWarning, not only QQmlEngine::warnings.
QStringList *activeWarningSink = nullptr;
QtMessageHandler previousMessageHandler = nullptr;

bool isLogicWarning(const QString &msg)
{
    return msg.contains(QStringLiteral("TypeError"), Qt::CaseInsensitive)
           || msg.contains(QStringLiteral("width of null"))
           || msg.contains(QStringLiteral("Insufficient arguments"))
           || msg.contains(QStringLiteral("Unable to assign"))
           || msg.contains(QStringLiteral("Error:"));
}

void sinkSceneWarnings(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    if (activeWarningSink && (type == QtWarningMsg || type == QtCriticalMsg) && isLogicWarning(msg)) {
        const QString where = context.file
                                  ? QString::fromUtf8(context.file) + QLatin1Char(':')
                                        + QString::number(context.line) + QLatin1Char(' ')
                                  : QString();
        activeWarningSink->append(where + msg);
    }
    if (previousMessageHandler)
        previousMessageHandler(type, context, msg);
}

QStringList problemsFromVariant(const QVariant &found, bool *ok, QString *error)
{
    *ok = false;
    if (!found.isValid()) {
        *error = QStringLiteral("problems() threw or returned an invalid value");
        return {};
    }
    if (found.metaType() == QMetaType::fromType<QJSValue>()) {
        const QJSValue js = found.value<QJSValue>();
        if (!js.isArray()) {
            *error = QStringLiteral("problems() must return a list (QML array), got a non-array QJSValue");
            return {};
        }
        QStringList out;
        const int n = js.property(QStringLiteral("length")).toInt();
        for (int i = 0; i < n; ++i)
            out.append(js.property(i).toString());
        *ok = true;
        return out;
    }
    if (found.canConvert<QStringList>()) {
        *ok = true;
        return found.toStringList();
    }
    *error = QStringLiteral("problems() must return a list, got %1").arg(QString::fromUtf8(found.typeName()));
    return {};
}

}

class TestUiLayout : public QObject
{
    Q_OBJECT

public:
    TestUiLayout()
    {
        m_touchDevice = QTest::createTouchDevice();
    }

private:
    QPointingDevice *m_touchDevice = nullptr;

    bool deliverTouchRequest(QQuickView *view, QQuickItem *root, const QVariantMap &req, QString *error)
    {
        if (!m_touchDevice) {
            *error = QStringLiteral("touch device missing");
            return false;
        }
        if (!view) {
            *error = QStringLiteral("no window for touch");
            return false;
        }
        QWindow *window = view;
        const QString op = req.value(QStringLiteral("op")).toString();
        const QPoint pt(int(req.value(QStringLiteral("x")).toDouble()),
                        int(req.value(QStringLiteral("y")).toDouble()));
        if (pt.x() < 0 || pt.y() < 0 || pt.x() >= window->width() || pt.y() >= window->height()) {
            *error = QStringLiteral("touch point (%1,%2) outside window %3x%4")
                         .arg(pt.x())
                         .arg(pt.y())
                         .arg(window->width())
                         .arg(window->height());
            return false;
        }
        // Window-level mouse at the mapped visual centre (rotation-aware via the scene).
        // Offscreen QQuickView delivers these to MouseArea the same way a finger's synthesized
        // mouse stream does on device; QTest::touchEvent alone often skips MouseArea moves here.
        if (op == QLatin1String("tap")) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pt);
            QTest::qWait(40);
            return true;
        }
        // A finger, as on a phone: Controls take touch events directly, not the mouse.
        if (op == QLatin1String("fingerTap")) {
            QTest::touchEvent(window, m_touchDevice).press(0, pt);
            QTest::qWait(20);
            QTest::touchEvent(window, m_touchDevice).release(0, pt);
            QTest::qWait(40);
            return true;
        }
        if (op == QLatin1String("press")) {
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, pt);
            QTest::qWait(20);
            return true;
        }
        if (op == QLatin1String("move")) {
            QTest::mouseMove(window, pt);
            QTest::qWait(20);
            return true;
        }
        if (op == QLatin1String("release")) {
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, pt);
            QTest::qWait(40);
            return true;
        }
        if (op == QLatin1String("drag")) {
            const int dx = int(req.value(QStringLiteral("dx")).toDouble());
            const int dy = int(req.value(QStringLiteral("dy")).toDouble());
            const QPoint end(pt.x() + dx, pt.y() + dy);
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, pt);
            QTest::qWait(20);
            // Keep the button down across moves (QTest::mouseMove alone can drop it).
            const QPoint first(pt.x() + (dx == 0 ? 0 : (dx > 0 ? 1 : -1)),
                               pt.y() + (dy == 0 ? 0 : (dy > 0 ? 1 : -1)));
            if (first != pt) {
                QTest::mouseEvent(QTest::MouseMove, window, Qt::LeftButton, Qt::NoModifier, first);
                QTest::qWait(15);
            }
            if (end != first) {
                QTest::mouseEvent(QTest::MouseMove, window, Qt::LeftButton, Qt::NoModifier, end);
                QTest::qWait(20);
            }
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, end);
            QTest::qWait(40);
            return true;
        }
        *error = QStringLiteral("unknown touch op '%1'").arg(op);
        return false;
    }

private slots:
    // A character the bundled font lacks is left to the device's fonts, and on some phones
    // that is an empty box: draw such a mark as a shape instead
    void qmlTextHasGlyphs()
    {
        const QDir root(QStringLiteral(APP_DIR));
        const QRawFont font(root.filePath(QStringLiteral("resources/fonts/nunito/Nunito-Variable.ttf")), 16);
        QVERIFY(font.isValid());
        QStringList files{root.filePath(QStringLiteral("Main.qml"))};
        QDirIterator it(root.filePath(QStringLiteral("qml")), {QStringLiteral("*.qml")}, QDir::Files,
                        QDirIterator::Subdirectories);
        while (it.hasNext())
            files.append(it.next());
        const QRegularExpression literal(QString::fromLatin1("\"((?:[^\"\\\\]|\\\\.)*)\""));
        const QRegularExpression escape(QString::fromLatin1("\\\\u([0-9a-fA-F]{4})"));
        QVERIFY(literal.isValid() && escape.isValid());
        QStringList missing;
        for (const QString &path : std::as_const(files)) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            int number = 0;
            while (!file.atEnd()) {
                const QString line = QString::fromUtf8(file.readLine());
                ++number;
                if (line.trimmed().startsWith(QLatin1String("//")))
                    continue;
                for (auto found = literal.globalMatch(line); found.hasNext();) {
                    QString text = found.next().captured(1);
                    for (auto code = escape.match(text); code.hasMatch(); code = escape.match(text))
                        text.replace(code.capturedStart(), code.capturedLength(),
                                     QChar(code.captured(1).toUShort(nullptr, 16)));
                    for (const uint character : text.toUcs4()) {
                        if (character > 0x7f && !font.supportsCharacter(character))
                            missing.append(QStringLiteral("%1:%2 U+%3")
                                               .arg(root.relativeFilePath(path))
                                               .arg(number)
                                               .arg(character, 4, 16, QLatin1Char('0')));
                    }
                }
            }
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
    }

    void pages_data()
    {
        QTest::addColumn<QString>("scene");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("number"); // the page of the scene, when it has several
        QTest::addColumn<QString>("profile"); // brandProfile for ProfileGuardScene; empty = full
        QTest::addColumn<bool>("cloud"); // AppFeatures cloudSync gate (bundled cloud-config)
        QTest::addColumn<QString>("services"); // "all", "classes" (only the class list), "none"

        const auto add = [](const QString &name, const QString &scene, QSize size, int number = 0,
                            const QString &profile = QString(), bool cloud = true,
                            const QString &services = QStringLiteral("all")) {
            QTest::newRow(qPrintable(name)) << scene << size << number << profile << cloud << services;
        };
        const struct { const char *label; QSize size; } sizes[] = {
            {"portrait", portrait}, {"landscape", landscape}, {"small", small}};
        for (const auto &s : sizes) {
            const QString suffix = QStringLiteral("-") + QLatin1String(s.label);
            for (int tab = 0; tab < 6; ++tab)
                add(QStringLiteral("settings-tab%1").arg(tab) + suffix, "SettingsScene", s.size, tab);
            add("settings-back" + suffix, "SettingsBackScene", s.size);
            add("projects-back" + suffix, "ProjectsBackScene", s.size);
            add("sheet-inset" + suffix, "SheetInsetScene", s.size);
            add("projects-long-name" + suffix, "ProjectsLongNameScene", s.size);
            add("shutter-no-model" + suffix, "ShutterNoModelScene", s.size);
            add("pack-edit" + suffix, "PackEditScene", s.size);
            add("settings-huggingface" + suffix, "HuggingFaceSettingsScene", s.size);
            add("class-properties" + suffix, "ClassPropsScene", s.size);
            for (int step = 0; step < 4; ++step)
                add(QStringLiteral("wizard-step%1").arg(step) + suffix, "WizardScene", s.size, step);
            add("buttons" + suffix, "ButtonsScene", s.size);
            add("components" + suffix, "ComponentsScene", s.size);
            // AnnotationEditorDialog needs the AppTypes QML module from the app; not loaded here
        }
        // Detection label flips at the photo edges (above / below / inside)
        add("turned-sheets-small-phone", "TurnedSheetsScene", small);
        add("turned-sheets-narrow-phone", "TurnedSheetsScene", QSize(320, 568));
        add("label-flip", "LabelFlipScene", portrait);
        // Brand profile guard: simple hides pack edit / wizard / debug / log; full shows them
        add("profile-full", "ProfileGuardScene", portrait, 0, QStringLiteral("full"));
        add("profile-simple", "ProfileGuardScene", portrait, 0, QStringLiteral("simple"));
        // Simple without cloud: Sync / Send images gone; no cloud-only entries left
        add("profile-simple-nocloud", "ProfileGuardScene", portrait, 0, QStringLiteral("simple"),
            false);
        // A brand without cloud packs and with only some addresses in its cloud-config
        add("profile-full-classes-only", "ProfileGuardScene", portrait, 0, QStringLiteral("full"),
            true, QStringLiteral("classes"));
        add("profile-full-no-services", "ProfileGuardScene", portrait, 0, QStringLiteral("full"),
            true, QStringLiteral("none"));
        for (const char *services : {"all", "classes", "none"})
            add(QStringLiteral("registration-") + QLatin1String(services), "RegistrationScene",
                portrait, 0, QStringLiteral("full"), true, QLatin1String(services));
        // The public build has no cloud config: own targets stay, our account does not
        add("settings-tab0-nocloud", "SettingsScene", portrait, 0, QStringLiteral("full"), false);
        add("settings-tab2-nocloud", "SettingsScene", portrait, 2, QStringLiteral("full"), false);
        // Only our cloud as a target and no cloud config: nothing can send
        add("settings-tab0-nothing-to-send", "SettingsScene", portrait, 0, QStringLiteral("full"),
            false, QStringLiteral("cloud-targets"));
        // Send images is a MenuItem that opens the sheet; AppFeatures.sending false removes it
        add("send-menu-cloud", "SendMenuScene", portrait, 0, QStringLiteral("full"), true);
        add("send-menu-nocloud", "SendMenuScene", portrait, 0, QStringLiteral("full"), false);
        add("send-menu-nothing-to-send", "SendMenuScene", portrait, 0, QStringLiteral("full"),
            false, QStringLiteral("cloud-targets"));
        // Pack rows + radios fit 360 dp; 3+ rows, mode toggle, active pack checked
        add("send-sheet-small", "SendSheetScene", small, 0, QStringLiteral("full"), true);
        // Close and reopen: every pack row still present and the list still scrolls
        add("send-sheet-reopen", "SendSheetReopenScene", small, 0, QStringLiteral("full"), true);
        // Dedicated Send sheet clarity surfaces (labels / help / active-first / disabled reason)
        add("send-sheet-labels", "SendSheetLabelsScene", small, 0, QStringLiteral("full"), true);
        add("send-sheet-size-quality", "SendSheetSizeQualityScene", small, 0, QStringLiteral("full"),
            true);
        add("send-sheet-active-first", "SendSheetActiveFirstScene", small, 0, QStringLiteral("full"),
            true);
        add("send-sheet-disabled-reason", "SendSheetDisabledReasonScene", small, 0,
            QStringLiteral("full"), true);
        add("project-send", "ProjectSendScene", small, 0, QStringLiteral("full"), true);
        add("project-class-about", "ProjectClassAboutScene", small, 0, QStringLiteral("full"), true);
        // Sheet closed before run; destroy only after handlers return (callLater)
        add("send-sheet-lifecycle", "SendSheetLifecycleScene", portrait, 0, QStringLiteral("full"),
            true);
        // Fatal stop signal reaches SendingPopup banner
        add("sending-popup-fatal", "SendingPopupScene", portrait, 0, QStringLiteral("full"), true);
        // Pack/server strings must use PlainText so markup like <img src=…> is literal
        add("notice-plaintext", "NoticePlainTextScene", portrait, 0, QStringLiteral("full"), true);
        // Result message with a long unbroken file name wraps inside a panel sized to it
        add("popup-message-fit", "PopupMessageFitScene", small, 0, QStringLiteral("full"), true);
        // Main photo view: landscape fills width, portrait fills height of the available area
        add("photo-preview-fit", "PhotoPreviewFitScene", portrait, 0, QStringLiteral("full"), true);
        // Free-hand outline → bounding box / clamp / reject tiny gestures
        add("lasso-geometry", "LassoGeometryScene", portrait, 0, QStringLiteral("full"), true);
        // New-box press at 10/25/50% of painted photo height (portrait, both source orientations)
        add("photo-box-press", "PhotoBoxPressScene", portrait, 0, QStringLiteral("full"), true);
        // boxGesture.js: nested hit order, tap slop, offset resize
        add("box-gesture", "BoxGestureScene", portrait, 0, QStringLiteral("full"), true);
        // Synthetic touch through the window: tap/edit/draw/nested/smooth resize (r0/90/270)
        add("box-edit-touch", "BoxEditTouchScene", portrait, 0, QStringLiteral("full"), true);
        // Nested A/B under medium/big: finger stack + tap-slop (r0/90/270)
        add("nested-box-tap", "NestedBoxTapScene", portrait, 0, QStringLiteral("full"), true);
        // The selected box keeps its look at every zoom of the photo; the scene lists the zooms
        for (int step = 0; step < 4; ++step)
            add(QStringLiteral("selected-box-zoom%1").arg(step), "SelectedBoxZoomScene", portrait, step);
        // cameraframe.js: Full / 1:1 / 4:3 / 16:9 portrait + landscape + clamp
        // + frameRectForImage for all four image×screen orientations
        add("camera-frame", "CameraFrameScene", portrait, 0, QStringLiteral("full"), true);
        // Camera viewfinder and annotated photo share one media rectangle (no jump)
        add("camera-photo-rect", "CameraPhotoRectScene", QSize(390, 844), 0, QStringLiteral("full"),
            true);
        // Photo annotate layout survives landscape → portrait
        add("photo-rotate-layout", "PhotoRotateLayoutScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Real AnnotateToolbar reparent + photoBottomStack Binding: portrait → landscape → portrait
        add("annotate-toolbar-rotate", "AnnotateToolbarRotateScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Ratio pill: each option tap applies and closes; portrait height <= 48
        add("camera-ratio-pill", "CameraRatioPillScene", QSize(390, 844), 0, QStringLiteral("full"),
            true);
        // Pack chip: top-centre at r0; hidden when turned (pack row in ⋮ menu)
        add("camera-pack-chip", "CameraPackChipScene", QSize(360, 640), 0, QStringLiteral("full"),
            true);
        // Camera ⋮: opens shared menu; turned pack header; no Clear; Back reopens
        add("camera-more-menu", "CameraMoreMenuScene", QSize(390, 844), 0, QStringLiteral("full"),
            true);
        // Mascot tour: first launch, Skip, Replay, missing target skips step
        add("mascot-tour", "MascotTourScene", QSize(390, 844), 0, QStringLiteral("full"), true);
        // Annotate toolbar + landscape rails (D2 gaps)
        add("annotate-toolbar", "AnnotateToolbarScene", QSize(390, 844), 0, QStringLiteral("full"),
            true);
        add("camera-quick-strip", "CameraQuickStripScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Icons rotate with fake deviceOrientation; x/y stay fixed
        add("device-icon-rotation", "DeviceIconRotationScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        add("actions-menu-anchor", "ActionsMenuAnchorScene", QSize(360, 800), 0,
            QStringLiteral("full"), true);
        add("actions-menu-rotated", "ActionsMenuRotatedScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        add("pack-picker-dropdown", "PackPickerDropDownScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        add("all-popups-rotate", "AllPopupsRotateScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        add("landscape-rails", "LandscapeRailScene", QSize(915, 412), 0, QStringLiteral("full"),
            true);
        // Landscape status-bar insets: title / pack chip / thumb / demo pill clear top:33
        add("landscape-insets", "LandscapeInsetsScene", QSize(915, 412), 0, QStringLiteral("full"),
            true);
        // Box edit exits keep existing annotations; only explicit delete removes one
        add("annotation-edit", "AnnotationEditScene", portrait, 0, QStringLiteral("full"), true);
        // Settings / class editor / Photo info upright when the phone is turned
        add("big-dialogs-rotate", "BigDialogsRotateScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Turned-layout dialog wrappers must forward form implicit size (portrait fields visible)
        add("dialog-form-height", "DialogFormHeightScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Camera chrome positions survive landscape window → portrait restore
        add("camera-portrait-restore", "CameraPortraitRestoreScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Annotation box follows painted image across 0→90→0
        add("box-rotate-drift", "BoxRotateDriftScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Turned landscape photo: zoom keeps host rotation; boxes stay mapped
        add("photo-landscape-zoom", "PhotoLandscapeZoomScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Left cutout + bottom nav: portrait photo rect equals pre-zoom-host formula
        add("photo-portrait-insets", "PhotoPortraitInsetsScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Zoom+pan then new photo: fitted geometry at rot 0/90/270
        add("photo-zoom-reset", "PhotoZoomResetScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // "What is it?" class list: inner padding inside the yellow frame
        add("class-list-padding", "ClassListPaddingScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Capture handoff: annotate icons already at the settled device angle
        add("capture-icon-rotation", "CaptureIconRotationScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Rapid shutter while locked: one capture, flags clear, chrome visible
        add("capture-rapid-shutter", "CaptureRapidShutterScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Dialog Theme.space3 insets + landscape width/height (Task 20)
        add("dialog-padding-portrait", "DialogPaddingScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        add("dialog-padding-landscape", "DialogPaddingScene", QSize(844, 390), 0,
            QStringLiteral("full"), true);
        // Thumbnail strip keeps currentIndex in view across width flips
        add("thumbnail-keep-in-view", "ThumbnailKeepInViewScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Android Back / outside / item must not stick the ⋮ menu / sheets closed
        add("popup-back-reopen", "PopupBackReopenScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // The ⋮ menu through a turn, and a service action tapped in Settings
        add("service-actions", "ServiceActionsScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Empty camera chrome must not pass taps to the screen under it
        add("camera-tap-through", "CameraTapThroughScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // ⓘ sheet: tap beside panel / Back closes; reopen works at 0/90/270
        add("sheet-outside-close", "SheetOutsideCloseScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // "What is it?" list fills the sheet (≤70% screen); shots at 0/90/270
        add("what-is-it-layout", "WhatIsItLayoutScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        add("class-create", "ClassCreateScene", QSize(390, 844), 0, QStringLiteral("full"), true);
        add("snap-offer", "SnapOfferScene", QSize(360, 640), 0, QStringLiteral("full"), true);
        // Dialogs stay rotated in the portrait window; TextField focus does not unlock
        add("dialogs-stay-portrait", "DialogsStayPortraitScene", QSize(390, 844), 0,
            QStringLiteral("full"), true);
        // Turned "What is it?" letter strip + LetterIndex.js helper
        add("letter-index", "LetterIndexScene", QSize(390, 844), 0, QStringLiteral("full"), true);
        // KButton label contrast on its fill, every style the app uses, light and dark theme
        add("button-contrast", "ButtonContrastScene", portrait, 0, QStringLiteral("full"), true);
        // Strip ticks follow the strip: a photo that leaves it loses its tick
        add("strip-selection", "StripSelectionScene", portrait, 0, QStringLiteral("full"), true);
        add("turned-sheet-fit", "TurnedSheetFitScene", portrait, 0, QStringLiteral("full"), true);
#ifdef BRAND_UI_LAYOUT_SCENES
        add("brand-results-panel", "ResultsPanelScene", QSize(390, 844), 0, QStringLiteral("full"), true);
#endif
    }

    // Markdown and rich text links take the theme's colour, not the platform's blue.
    void linksTakeTheThemeColour()
    {
        QQuickView view;
        BrandTheme brandTheme;
        QQmlComponent component(view.engine());
        component.setData("import QtQuick\nRectangle { width: 300; height: 120; color: 'white'\n"
                          "Column {\n"
                          "Text { textFormat: Text.MarkdownText; font.pixelSize: 40; text: '[WWWW](http://x)' }\n"
                          "Text { textFormat: Text.RichText; font.pixelSize: 40; text: '<a href=\"x\">WWWW</a>' }\n"
                          "} }", QUrl());
        const QPalette before = QGuiApplication::palette();
        brandTheme.setLinkColor(Qt::red);
        auto *root = qobject_cast<QQuickItem *>(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        view.setContent(QUrl(), &component, root);
        view.resize(300, 120);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        const QImage picture = view.grabWindow();
        QGuiApplication::setPalette(before);
        const auto has = [&](int top, int bottom) {
            for (int y = top; y < bottom; ++y) {
                for (int x = 0; x < picture.width(); ++x) {
                    const QColor pixel = picture.pixelColor(x, y);
                    if (pixel.red() > 200 && pixel.green() < 60 && pixel.blue() < 60)
                        return true;
                }
            }
            return false;
        };
        QVERIFY(has(0, picture.height() / 2));
        QVERIFY(has(picture.height() / 2, picture.height()));
    }

    void pages()
    {
        QFETCH(QString, scene);
        QFETCH(QSize, size);
        QFETCH(int, number);
        QFETCH(QString, profile);
        QFETCH(bool, cloud);

        // engineWarnings is captured by the warnings lambda; activeWarningSink is cleared
        // on every exit path (including QVERIFY) via the scope guard.
        QStringList typeErrorWarnings;
        QStringList engineWarnings;
        activeWarningSink = &typeErrorWarnings;
        const auto clearWarningSink = qScopeGuard([] { activeWarningSink = nullptr; });

        QQuickView view;
        QObject::connect(view.engine(), &QQmlEngine::warnings, &view,
                         [&](const QList<QQmlError> &warnings) {
                             for (const QQmlError &err : warnings) {
                                 const QString text = err.toString();
                                 if (isLogicWarning(text))
                                     engineWarnings.append(text);
                             }
                         });
        // Brand tokens (Klamsy theme.json) before Theme.qml imports BrandLayer.
        auto *brandTheme = new BrandTheme(view.engine());
        const QString themePath = QStringLiteral(APP_DIR) + QStringLiteral("/brand/klamsy/theme.json");
        QVERIFY2(brandTheme->loadFromFile(themePath), qPrintable(themePath));
        qmlRegisterSingletonInstance("BrandLayer", 1, 0, "BrandTheme", brandTheme);
        // AnnotationEditorDialog → ClassList needs ClassListModel (same registration as main.cpp).
        qmlRegisterType<ClassListModel>("AppTypes", 1, 0, "ClassListModel");

        // Theme context property so qml/components/* (subdir types) see tokens too
        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(APP_DIR) + QStringLiteral("/qml/style/Theme.qml")),
                                 "DesignTokens", 1, 0, "Theme");
        QObject *themeObject = view.engine()->singletonInstance<QObject *>(
            QStringLiteral("DesignTokens"), QStringLiteral("Theme"));
        QVERIFY2(themeObject, "DesignTokens.Theme singleton missing");
        view.engine()->rootContext()->setContextProperty(QStringLiteral("Theme"), themeObject);

        qmlRegisterSingletonType(QUrl::fromLocalFile(QStringLiteral(APP_DIR) + QStringLiteral("/qml/style/Motion.qml")),
                                 "DesignTokens", 1, 0, "Motion");
        QObject *motionObject = view.engine()->singletonInstance<QObject *>(
            QStringLiteral("DesignTokens"), QStringLiteral("Motion"));
        QVERIFY2(motionObject, "DesignTokens.Motion singleton missing");
        view.engine()->rootContext()->setContextProperty(QStringLiteral("Motion"), motionObject);

        QQmlComponent mocks(view.engine(), QUrl::fromLocalFile(testDir() + "/mocks/Mocks.qml"));
        QScopedPointer<QObject> mock(mocks.create());
        QVERIFY2(mock, qPrintable(mocks.errorString()));
        QQmlContext *context = view.engine()->rootContext();
        QObject *packManager = mock->property("packManager").value<QObject *>();
        QVERIFY(packManager);
        context->setContextProperty("packManager", packManager);
        QObject *uploadManager = mock->property("uploadManager").value<QObject *>();
        QVERIFY(uploadManager);
        context->setContextProperty("uploadManager", uploadManager);
        QObject *dataController = mock->property("dataController").value<QObject *>();
        QVERIFY(dataController);
        context->setContextProperty("dataController", dataController);
        QObject *controller = mock->property("controller").value<QObject *>();
        QVERIFY(controller);

        context->setContextProperty("controller", controller);
        QObject *settingsManager = mock->property("settingsManager").value<QObject *>();
        QVERIFY(settingsManager);
        context->setContextProperty("SettingsManager", settingsManager);
        QObject *appLanguage = mock->property("appLanguage").value<QObject *>();
        QVERIFY(appLanguage);
        context->setContextProperty("appLanguage", appLanguage);
        context->setContextProperty("clipboard", QVariant::fromValue<QObject *>(nullptr));
        // The app's system-bar insets; a desktop window has none
        auto *insets = new QQmlPropertyMap(&view);
        for (const char *side : {"top", "bottom", "left", "right"})
            insets->insert(QLatin1String(side), 0);
        context->setContextProperty("systemBarsInsets", insets);
        // Physical device rotation stub (Android OrientationEventListener in the app).
        auto *deviceOrientation = new DeviceOrientationStub(&view);
        context->setContextProperty("deviceOrientation", deviceOrientation);
        // Registration dialog is owned by Main in the app; tests use a stub Popup.
        context->setContextProperty("registrationDialog", QVariant::fromValue<QObject *>(nullptr));
        // Feature table for the row's profile + cloud (QML binds AppFeatures, not profile strings).
        const QString resolvedProfile = profile.isEmpty() ? QStringLiteral("full") : profile;
        QFETCH(QString, services);
        const bool allServices = services == QLatin1String("all");
        BrandServices brandServices;
        brandServices.cloudPacks = brandServices.backup = brandServices.userSettings
            = brandServices.log = allServices;
        brandServices.classList = services != QLatin1String("none");
        // A brand whose only upload target is our cloud
        brandServices.ownTargets = services != QLatin1String("cloud-targets");
        if (services == QLatin1String("cloud-targets"))
            brandServices.cloudPacks = brandServices.backup = brandServices.userSettings
                = brandServices.log = true;
        auto *features = new AppFeatures(resolvedProfile, cloud, &view, brandServices);
        context->setContextProperty("AppFeatures", features);
        context->setContextProperty(QStringLiteral("brandAppName"), QStringLiteral("Klamsy"));
        context->setContextProperty(QStringLiteral("brandResultsPanelUrl"), QString());
        context->setContextProperty(QStringLiteral("appBuildId"), QStringLiteral("testhash"));
        context->setContextProperty(QStringLiteral("appBuildDate"), QStringLiteral("2026-12-14"));
        context->setContextProperty(QStringLiteral("appLicense"), QStringLiteral("Apache-2.0"));
        context->setContextProperty(QStringLiteral("appProjectUrl"),
                                    QStringLiteral("https://github.com/klamsy-app/klamsy"));
        QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));

        QVariantMap initial;
        if (scene == "SettingsScene")
            initial.insert("tab", number);
        if (scene == "WizardScene")
            initial.insert("step", number);
        if (scene == "SelectedBoxZoomScene")
            initial.insert("step", number);
        if (scene == "AllPopupsRotateScene") {
            const QByteArray shotDir = qgetenv("ALL_POPUPS_SHOT_DIR");
            if (!shotDir.isEmpty())
                initial.insert(QStringLiteral("shotDir"), QString::fromLocal8Bit(shotDir));
            else {
                const QByteArray task18 = qgetenv("TASK18_SHOT_DIR");
                if (!task18.isEmpty())
                    initial.insert(QStringLiteral("shotDir"), QString::fromLocal8Bit(task18));
            }
        }
        if (scene == "BigDialogsRotateScene"
            || scene == "CameraPortraitRestoreScene"
            || scene == "BoxRotateDriftScene"
            || scene == "ClassListPaddingScene"
            || scene == "CaptureIconRotationScene"
            || scene == "DialogPaddingScene"
            || scene == "DialogsStayPortraitScene"
            || scene == "AllPopupsRotateScene"
            || scene == "WhatIsItLayoutScene") {
            const QByteArray shotDir = scene == "BigDialogsRotateScene"
                                           ? qgetenv("BIG_DIALOGS_SHOT_DIR")
                                           : (scene == "DialogPaddingScene"
                                                  ? qgetenv("SHOTS20_DIR")
                                                  : (scene == "AllPopupsRotateScene"
                                                         ? qgetenv("ALL_POPUPS_SHOT_DIR")
                                                         : (scene == "WhatIsItLayoutScene"
                                                                ? qgetenv("SHOTS22_DIR")
                                                                : qgetenv("SHOTS21_DIR"))));
            const QByteArray task18 = qgetenv("TASK18_SHOT_DIR");
            const QByteArray shots21 = qgetenv("SHOTS21_DIR");
            const QByteArray shots22 = qgetenv("SHOTS22_DIR");
            if (!shotDir.isEmpty())
                initial.insert(QStringLiteral("shotDir"), QString::fromLocal8Bit(shotDir));
            else if (!shots22.isEmpty())
                initial.insert(QStringLiteral("shotDir"), QString::fromLocal8Bit(shots22));
            else if (!shots21.isEmpty())
                initial.insert(QStringLiteral("shotDir"), QString::fromLocal8Bit(shots21));
            else if (!task18.isEmpty())
                initial.insert(QStringLiteral("shotDir"), QString::fromLocal8Bit(task18));
        }
        view.setInitialProperties(initial);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(size);
        QString sceneFile = testDir() + "/scenes/" + scene + ".qml";
#ifdef BRAND_UI_LAYOUT_SCENES
        if (!QFile::exists(sceneFile))
            sceneFile = QStringLiteral(BRAND_UI_LAYOUT_SCENES) + QLatin1Char('/') + scene + QStringLiteral(".qml");
#endif
        view.setSource(QUrl::fromLocalFile(sceneFile));
        QVERIFY2(view.status() == QQuickView::Ready, qPrintable(view.errors().value(0).toString()));
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QTest::qWait(settleMs);

        QQuickItem *root = view.rootObject();
        QVERIFY(root);
        QCOMPARE(QSize(int(root->width()), int(root->height())), size);

        // Scenes that handshake for QQuickWindow::grabWindow (popups included).
        const bool shotHandshake = scene == QLatin1String("BigDialogsRotateScene")
                                   || scene == QLatin1String("AllPopupsRotateScene")
                                   || scene == QLatin1String("CameraPortraitRestoreScene")
                                   || scene == QLatin1String("BoxRotateDriftScene")
                                   || scene == QLatin1String("ClassListPaddingScene")
                                   || scene == QLatin1String("CaptureIconRotationScene")
                                   || scene == QLatin1String("DialogPaddingScene")
                                   || scene == QLatin1String("DialogsStayPortraitScene")
                                   || scene == QLatin1String("WhatIsItLayoutScene");
        if (shotHandshake) {
            QByteArray shotDirBytes;
            if (scene == QLatin1String("BigDialogsRotateScene"))
                shotDirBytes = qgetenv("BIG_DIALOGS_SHOT_DIR");
            else if (scene == QLatin1String("AllPopupsRotateScene"))
                shotDirBytes = qgetenv("ALL_POPUPS_SHOT_DIR");
            else if (scene == QLatin1String("DialogPaddingScene"))
                shotDirBytes = qgetenv("SHOTS20_DIR");
            else if (scene == QLatin1String("DialogsStayPortraitScene"))
                shotDirBytes = qgetenv("SHOTS21_DIR");
            else if (scene == QLatin1String("WhatIsItLayoutScene"))
                shotDirBytes = qgetenv("SHOTS22_DIR");
            if (shotDirBytes.isEmpty())
                shotDirBytes = qgetenv("SHOTS22_DIR");
            if (shotDirBytes.isEmpty())
                shotDirBytes = qgetenv("SHOTS21_DIR");
            if (shotDirBytes.isEmpty())
                shotDirBytes = qgetenv("TASK18_SHOT_DIR");
            const QString shotDir = QString::fromLocal8Bit(shotDirBytes);
            if (!shotDir.isEmpty())
                QVERIFY(QDir().mkpath(shotDir));
            const int deadlineMs = 30000;
            const qint64 startMs = QDateTime::currentMSecsSinceEpoch();
            while (!root->property("ready").toBool()) {
                if (QDateTime::currentMSecsSinceEpoch() - startMs > deadlineMs)
                    break;
                if (root->property("captureReady").toBool()) {
                    const QString name = root->property("pendingShot").toString();
                    if (!name.isEmpty() && !shotDir.isEmpty()) {
                        const QImage img = view.grabWindow();
                        QVERIFY2(img.save(shotDir + QLatin1Char('/') + name + QStringLiteral(".png")),
                                 qPrintable(name));
                    }
                    root->setProperty("shotCaptured", true);
                    root->setProperty("captureReady", false);
                }
                QTest::qWait(30);
            }
            QVERIFY2(root->property("ready").toBool(),
                     qPrintable(scene + QStringLiteral(" did not become ready")));
        }

        // SendSheetScene / lifecycle / SettingsScene (tab 0) run async checks on a Timer.
        // BoxEditTouchScene also asks C++ to deliver synthetic touches through the window.
        const bool waitReady = scene == QLatin1String("SendSheetScene")
            || scene == QLatin1String("SheetInsetScene")
            || scene == QLatin1String("ProjectsLongNameScene")
            || scene == QLatin1String("ShutterNoModelScene")
            || scene == QLatin1String("SendSheetLifecycleScene")
            || scene == QLatin1String("SendSheetReopenScene")
            || scene == QLatin1String("SendSheetLabelsScene")
            || scene == QLatin1String("SendSheetSizeQualityScene")
            || scene == QLatin1String("SendSheetActiveFirstScene")
            || scene == QLatin1String("SendSheetDisabledReasonScene")
            || scene == QLatin1String("ProjectSendScene")
            || scene == QLatin1String("PhotoPreviewFitScene")
            || scene == QLatin1String("LassoGeometryScene")
            || scene == QLatin1String("PhotoBoxPressScene")
            || scene == QLatin1String("BoxGestureScene")
            || scene == QLatin1String("BoxEditTouchScene")
            || scene == QLatin1String("NestedBoxTapScene")
            || scene == QLatin1String("LabelFlipScene")
            || scene == QLatin1String("CameraQuickStripScene")
            || scene == QLatin1String("ActionsMenuAnchorScene")
            || scene == QLatin1String("ActionsMenuRotatedScene")
            || scene == QLatin1String("PackPickerDropDownScene")
            || scene == QLatin1String("AllPopupsRotateScene")
            || scene == QLatin1String("MascotTourScene")
            || scene == QLatin1String("CameraRatioPillScene")
            || scene == QLatin1String("CameraPackChipScene")
            || scene == QLatin1String("CameraMoreMenuScene")
            || scene == QLatin1String("DeviceIconRotationScene")
            || scene == QLatin1String("PhotoRotateLayoutScene")
            || scene == QLatin1String("LandscapeInsetsScene")
            || scene == QLatin1String("AnnotationEditScene")
            || scene == QLatin1String("DialogFormHeightScene")
            || scene == QLatin1String("CameraPortraitRestoreScene")
            || scene == QLatin1String("BoxRotateDriftScene")
            || scene == QLatin1String("PhotoLandscapeZoomScene")
            || scene == QLatin1String("PhotoPortraitInsetsScene")
            || scene == QLatin1String("PhotoZoomResetScene")
            || scene == QLatin1String("ClassListPaddingScene")
            || scene == QLatin1String("CaptureIconRotationScene")
            || scene == QLatin1String("CaptureRapidShutterScene")
            || scene == QLatin1String("DialogPaddingScene")
            || scene == QLatin1String("ThumbnailKeepInViewScene")
            || scene == QLatin1String("PopupBackReopenScene")
            || scene == QLatin1String("ServiceActionsScene")
            || scene == QLatin1String("CameraTapThroughScene")
            || scene == QLatin1String("SheetOutsideCloseScene")
            || scene == QLatin1String("WhatIsItLayoutScene")
            || scene == QLatin1String("DialogsStayPortraitScene")
            || scene == QLatin1String("LetterIndexScene")
            || scene == QLatin1String("HuggingFaceSettingsScene")
            || scene == QLatin1String("TurnedSheetFitScene")
            || scene == QLatin1String("TurnedSheetsScene")
            || scene.endsWith(QLatin1String("BackScene"))
            || (scene == QLatin1String("SettingsScene") && number == 0);
        if (waitReady) {
            const int deadlineMs =
                scene == QLatin1String("AllPopupsRotateScene")
                        || scene == QLatin1String("DialogPaddingScene")
                        || scene == QLatin1String("DialogsStayPortraitScene")
                        || scene == QLatin1String("PopupBackReopenScene")
                        || scene == QLatin1String("ServiceActionsScene")
                        || scene == QLatin1String("CameraTapThroughScene")
                        || scene == QLatin1String("CameraMoreMenuScene")
                        || scene == QLatin1String("SheetOutsideCloseScene")
                        || scene == QLatin1String("WhatIsItLayoutScene")
                        || scene == QLatin1String("LetterIndexScene")
                        || scene == QLatin1String("TurnedSheetFitScene")
                        || scene == QLatin1String("TurnedSheetsScene")
                        || scene.endsWith(QLatin1String("BackScene"))
                        || scene == QLatin1String("BoxEditTouchScene")
                        || scene == QLatin1String("NestedBoxTapScene")
                    ? 45000
                    : 5000;
            const qint64 startMs = QDateTime::currentMSecsSinceEpoch();
            while (!root->property("ready").toBool()) {
                if (QDateTime::currentMSecsSinceEpoch() - startMs > deadlineMs)
                    break;
                if ((scene == QLatin1String("BoxEditTouchScene")
                     || scene == QLatin1String("NestedBoxTapScene")
                     || scene == QLatin1String("CameraTapThroughScene"))
                    && root->property("touchPending").toBool()) {
                    const QVariantMap req = root->property("touchRequest").toMap();
                    QString touchError;
                    QVERIFY2(deliverTouchRequest(&view, root, req, &touchError),
                             qPrintable(touchError));
                    root->setProperty("touchDone", true);
                    root->setProperty("touchPending", false);
                }
                if (scene.endsWith(QLatin1String("BackScene")) && root->property("keyPending").toBool()) {
                    QTest::keyClick(&view, Qt::Key(root->property("keyRequest").toInt()));
                    root->setProperty("keyPending", false);
                }
                QTest::qWait(20);
            }
            QVERIFY2(root->property("ready").toBool(),
                     qPrintable(scene + QStringLiteral(" did not become ready")));
        }

        QVariant found;
        QVERIFY2(QMetaObject::invokeMethod(root, "problems", Q_RETURN_ARG(QVariant, found)),
                 "problems() could not be invoked");
        bool listOk = false;
        QString listError;
        QStringList problems = problemsFromVariant(found, &listOk, &listError);
        QVERIFY2(listOk, qPrintable(listError));

        for (const QString &w : typeErrorWarnings)
            problems.append(QStringLiteral("QML warning: ") + w);
        for (const QString &w : engineWarnings)
            problems.append(QStringLiteral("QML warning: ") + w);

        if (root->metaObject()->indexOfMethod("pixelChecks()") >= 0) {
            QVariant checks;
            QVERIFY2(QMetaObject::invokeMethod(root, "pixelChecks", Q_RETURN_ARG(QVariant, checks)),
                     "pixelChecks() could not be invoked");
            problems.append(pixelProblems(view.grabWindow(), checks));
        }

        QVERIFY2(problems.isEmpty(), qPrintable(QStringLiteral("\n  ") + problems.join(QStringLiteral("\n  "))));

        comparePicture(QString::fromLatin1(QTest::currentDataTag()), view.grabWindow());
    }

private:
    // Each check is { what, x, y, color }: the colour the scene expects at a point of the window.
    static QStringList pixelProblems(const QImage &picture, const QVariant &checks)
    {
        const QVariantList list = checks.metaType() == QMetaType::fromType<QJSValue>()
                                      ? checks.value<QJSValue>().toVariant().toList()
                                      : checks.toList();
        if (list.isEmpty())
            return {QStringLiteral("pixelChecks() returned no checks")};
        QStringList out;
        for (const QVariant &entry : list) {
            const QVariantMap check = entry.toMap();
            const QPointF point = QPointF(check.value(QStringLiteral("x")).toDouble(),
                                          check.value(QStringLiteral("y")).toDouble())
                                  * picture.devicePixelRatio();
            const QColor expected = check.value(QStringLiteral("color")).value<QColor>();
            const QColor actual = picture.pixelColor(int(point.x()), int(point.y()));
            if (!expected.isValid() || qAbs(actual.red() - expected.red()) > channelTolerance
                || qAbs(actual.green() - expected.green()) > channelTolerance
                || qAbs(actual.blue() - expected.blue()) > channelTolerance) {
                out.append(QStringLiteral("%1: %2 instead of %3")
                               .arg(check.value(QStringLiteral("what")).toString(), actual.name(),
                                    expected.name()));
            }
        }
        return out;
    }

    static void comparePicture(const QString &name, const QImage &actual)
    {
        const QByteArray mode = qgetenv("UI_LAYOUT_GOLDEN");
        if (mode.isEmpty())
            return;
        const QString goldenPath = testDir() + "/golden/" + name + ".png";
        if (mode == "update") {
            QVERIFY(QDir().mkpath(testDir() + "/golden"));
            QVERIFY(actual.save(goldenPath));
            return;
        }
        QVERIFY2(mode == "compare", "UI_LAYOUT_GOLDEN is compare or update");
        const QString outDir = QDir(QCoreApplication::applicationDirPath()).filePath("ui-out");
        QDir().mkpath(outDir);
        QImage golden(goldenPath);
        QVERIFY2(!golden.isNull(), qPrintable("no golden picture " + goldenPath + "; make it with UI_LAYOUT_GOLDEN=update"));
        const QImage a = actual.convertToFormat(QImage::Format_RGB32);
        const QImage g = golden.convertToFormat(QImage::Format_RGB32);
        if (a.size() != g.size()) {
            actual.save(outDir + "/" + name + "-actual.png");
            QFAIL(qPrintable(QStringLiteral("the picture is %1x%2, the golden one %3x%4")
                                 .arg(a.width()).arg(a.height()).arg(g.width()).arg(g.height())));
        }
        QImage diff(a.size(), QImage::Format_RGB32);
        diff.fill(Qt::white);
        qint64 different = 0;
        for (int y = 0; y < a.height(); ++y) {
            for (int x = 0; x < a.width(); ++x) {
                const QRgb p = a.pixel(x, y), q = g.pixel(x, y);
                if (qAbs(qRed(p) - qRed(q)) > channelTolerance || qAbs(qGreen(p) - qGreen(q)) > channelTolerance
                    || qAbs(qBlue(p) - qBlue(q)) > channelTolerance) {
                    ++different;
                    diff.setPixel(x, y, qRgb(255, 0, 0));
                }
            }
        }
        const double share = double(different) / (double(a.width()) * a.height());
        if (share > allowedDifferentShare) {
            actual.save(outDir + "/" + name + "-actual.png");
            diff.save(outDir + "/" + name + "-diff.png");
            QFAIL(qPrintable(QStringLiteral("%1% of the pixels differ from the golden picture (allowed %2%); see %3")
                                 .arg(share * 100, 0, 'f', 2).arg(allowedDifferentShare * 100, 0, 'f', 2).arg(outDir)));
        }
    }
};

int main(int argc, char **argv)
{
    // No screen needed, and no graphics card: the software renderer draws the same everywhere
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND"))
        qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    // Without fonts every text is measured wrong, and the failures look like faults of the screens
    if (QFontDatabase::families().isEmpty()) {
        qCritical("No fonts found, so no text can be measured. On Windows set QT_QPA_FONTDIR "
                  "to the folder of the system's fonts.");
        return 1;
    }
    QQuickStyle::setStyle("Material"); // the style of the app on Android
    previousMessageHandler = qInstallMessageHandler(sinkSceneWarnings);
    TestUiLayout test;
    const int rc = QTest::qExec(&test, argc, argv);
    qInstallMessageHandler(previousMessageHandler);
    return rc;
}

#include "tst_uilayout.moc"
