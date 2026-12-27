#include <memory>

#include <QStandardPaths>
#include <QStorageInfo>
#include <QFileInfo>
#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QtQuick/qquickitem.h>
#include <QtQuick/qquickview.h>

#include <QFont>
#include <QFontDatabase>
#include <QTranslator>
#include <QtConcurrentRun>

#include "classlistmodel.h"
#include "aimodelcontroller.h"
#include "filehandler.h"
#include "dataobject.h"
#include <QQmlContext>
#include <QQmlEngine>
#include <qqml.h>
#include <QVariantList>
#include "settingsmanager.h"

#include "sqldatamanager.h"
#include "cameracontroller.h"
#include "internetconnectivitychecker.h"
#include "permissionsmanager.h"
#include "systembarsinsets.h"
#include "deviceorientation.h"
#include "clipboardproxy.h"
#include "devicefiledeleter.h"
#include "licensetexts.h"
#include "startupsplash.h"
#include "appfeatures.h"
#include "applanguage.h"
#include "cloudconfig.h"
#include "brandtheme.h"
#include "projectstore.h"
#include "packmanager.h"
#include "uploadmanager.h"
#include "cloudrecognizer.h"
#include "onnxdetector.h"
#include "brand.h"
#include "appinfo.h"
#include "buildstamp.h"
#ifdef KLAMSY_APP_CHECK
#include "appcheck.h"
#endif


int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
#ifdef KLAMSY_APP_CHECK
    AppCheck::isolateStorage(QString::fromUtf8(Brand::organizationName()),
                             QString::fromUtf8(Brand::appName()));
#endif

    // Brand tokens from :/brand/theme.json (Klamsy defaults when missing). Registered
    // before any QML so Theme.qml can import BrandLayer 1.0.
    auto *brandTheme = new BrandTheme(&app);
    brandTheme->loadFromResource();
    qmlRegisterSingletonInstance("BrandLayer", 1, 0, "BrandTheme", brandTheme);

    // Application font from the brand theme (files listed in theme.json).
    // Fall back to the bundled Nunito resource when a brand font file is not packaged yet.
    auto loadAppFont = [](const QString &fontPath) -> bool {
        const int fontId = QFontDatabase::addApplicationFont(fontPath);
        if (fontId < 0)
            return false;
        const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
        if (families.isEmpty())
            return false;
        QFont appFont(families.first());
        appFont.setPixelSize(16);
        QGuiApplication::setFont(appFont);
        return true;
    };
    bool fontLoaded = false;
    for (const QString &fontPath : brandTheme->fontFiles()) {
        if (loadAppFont(fontPath)) {
            fontLoaded = true;
            break;
        }
        qWarning("Brand font failed to load from %s", qPrintable(fontPath));
    }
    if (!fontLoaded && loadAppFont(QStringLiteral(":/resources/fonts/nunito/Nunito-Variable.ttf"))) {
        qWarning("Using Nunito fallback; brand font files were missing");
        fontLoaded = true;
    }
    if (!fontLoaded)
        qWarning("No brand font loaded; Qt default typeface will be used");


    // Translator for the application's UI strings
    QTranslator appTranslator;
    //QString translationsPath = QCoreApplication::applicationDirPath() + "/translations/";
 /*   QString translationFileName ("klamsy_translation_ua.qm"); // Assuming the Ukrainian translation file name
    QFile file(translationFileName);
    if (file.exists()) {
        qDebug() << "file exists";
    } else {
        qDebug() << "file DOES NOT exist";
    }

    if (appTranslator.load(translationFileName)) {
        app.installTranslator(&appTranslator);
        qDebug() << "Successfully loaded application translator for Ukrainian.";
    } else {
        qDebug() << "Failed to load application translator for Ukrainian. Looked in:" << translationFileName;
    }
*/
    // The language chosen in Settings, else that of the device. Any Ukrainian locale (uk_UA,
    // uk_CA, …) gets the Ukrainian translation and any Polish one the Polish translation;
    // everyone else reads the source text, which is English, with a translation that only gives
    // it its plural forms. On Android the system locale is the phone language that the APK has
    // resources for (android/res/values-uk, values-pl), or the per-app language from system
    // settings.
    AppLanguage appLanguage(QString::fromUtf8(Brand::organizationName()),
                            QString::fromUtf8(Brand::appName()));
    appLanguage.applyToDefaultLocale();
    // BRAND_TRANSLATIONS_BASENAME is the brand's Ukrainian file; the others are named the same
    // with their own ending, <name>_<language>
    const QString translationsBase = QString::fromUtf8(Brand::translationsBaseName());
    const QString translationsStem =
        QStringLiteral(":/translations/") + translationsBase.left(translationsBase.lastIndexOf(u'_') + 1);
    const QString suffix = appLanguage.translationSuffix();
    const QString translationFile = suffix == QLatin1String("ua")
                                        ? QStringLiteral(":/translations/") + translationsBase
                                        : translationsStem + suffix;
    // A brand without a file for the language shows English
    if (appTranslator.load(translationFile)
        || appTranslator.load(translationsStem + QStringLiteral("en")))
        app.installTranslator(&appTranslator);
    else
        qWarning() << "Failed to load a translation";


    // Register the ClassListModel type for QML
    qmlRegisterType<ClassListModel>("AppTypes", 1, 0, "ClassListModel");
    qmlRegisterSingletonType<RoleNamesProvider>("AppTypes", 1, 0, "RoleNamesProvider", [](QQmlEngine *engine, QJSEngine *scriptEngine) -> QObject* {
        Q_UNUSED(engine)
        Q_UNUSED(scriptEngine)
        return new RoleNamesProvider();
    });

    qmlRegisterType<InternetConnectionChecker>("AppTypes", 1, 0, "InternetConnectionChecker");

    //qmlRegisterType<ClassListModel>("AppTypes", 1, 0, "RoleNames");

    // Create an instance of the QML engine
    QQmlApplicationEngine engine;

    QPointer<SqlDataManager> sqlManager = new SqlDataManager();
    if (!sqlManager->initialize()) {
        return -1; // Failed to initialize the database
    }


    CameraController cameraController;
    engine.rootContext()->setContextProperty("cameraController", &cameraController);

    SettingsManager settingsManager;
    settingsManager.setSqlDataManager(sqlManager);

    // Feature flags for the resolved brand profile (QML binds these, not profile name strings).
    // CloudConfig gates cloudSync; logging stays off when the table disables it (simple).
    const auto hasEndpoint = [](const char *name) {
        return !CloudConfig::endpoint(QString::fromLatin1(name)).isEmpty();
    };
    BrandServices services;
    services.cloudPacks = Brand::cloudPacks();
    services.ownTargets = UploadDestination::hasOwnKeyTarget();
    services.backup = hasEndpoint("database");
    services.classList = hasEndpoint("objectsList");
    services.userSettings = hasEndpoint("userSettings");
    services.log = hasEndpoint("uploadLog");
    auto *appFeatures = new AppFeatures(QString::fromUtf8(Brand::profile()),
                                        CloudConfig::isConfigured(), &app, services);
    settingsManager.setLoggingFeatureEnabled(appFeatures->logging());

    DataController dataController(sqlManager); // settings not ready now, will be ready after loadSettings()
    AiModelController controller(dataController, sqlManager);
    controller.setSendingAllowed(appFeatures->sending());
    PermissionsManager permissionsManager;
    SystemBarsInsets systemBarsInsets;
    DeviceOrientation deviceOrientation;
    StartupSplash startupSplash;
    DeviceFileDeleter deviceFileDeleter;
    LicenseTexts licenseTexts;

    engine.rootContext()->setContextProperty("appLanguage", &appLanguage);
    engine.rootContext()->setContextProperty("permissionsManager", &permissionsManager);
    engine.rootContext()->setContextProperty("systemBarsInsets", &systemBarsInsets);
    engine.rootContext()->setContextProperty("deviceOrientation", &deviceOrientation);
    engine.rootContext()->setContextProperty("startupSplash", &startupSplash);
    engine.rootContext()->setContextProperty("deviceFileDeleter", &deviceFileDeleter);
    engine.rootContext()->setContextProperty("licenseTexts", &licenseTexts);
    engine.rootContext()->setContextProperty("appQtVersion", QString::fromLatin1(qVersion()));

    engine.rootContext()->setContextProperty("controller", &controller);

    engine.rootContext()->setContextProperty("dataController", &dataController);

    QCoreApplication::setOrganizationName(QString::fromUtf8(Brand::organizationName()));
    QCoreApplication::setApplicationName(QString::fromUtf8(Brand::appName()));
    QCoreApplication::setApplicationVersion(QString::fromUtf8(AppInfo::version()));
    // Localized product name for the window title (Brand context in the .ts file).
    const QString brandAppName = QCoreApplication::translate("Brand", Brand::displayName());
    engine.rootContext()->setContextProperty("brandAppName", brandAppName);
    engine.rootContext()->setContextProperty(
        "brandResultsPanelUrl",
        QString::fromUtf8(Brand::resultsPanelUrl()));
    // Splash / About: version is also Qt.application.version; build id may be empty.
    engine.rootContext()->setContextProperty(
        "appBuildId", QString::fromUtf8(BuildStamp::buildId()));
    engine.rootContext()->setContextProperty(
        "appBuildDate", QString::fromUtf8(BuildStamp::buildDate()));
    engine.rootContext()->setContextProperty(
        "appBuildTime", QString::fromUtf8(BuildStamp::buildTime()));
    engine.rootContext()->setContextProperty(
        "appLicense", QString::fromUtf8(AppInfo::license()));
    engine.rootContext()->setContextProperty(
        "appProjectUrl", QString::fromUtf8(AppInfo::projectUrl()));
    engine.rootContext()->setContextProperty("AppFeatures", appFeatures);

    // The model packs and the one in use (its labels, info links and notice for QML)
    PackManager packManager;
    dataController.setPackManager(&packManager);
    // Without projects photos are still labelled, but classes cannot be added or changed
    {
        QString error;
        if (!ProjectStore::migrate(sqlManager->database(), dataController.projectPacks(),
                                   QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), &error)) {
            qWarning() << "Projects not created:" << error;
            // The app writes the new layout only: with the old one it says so and does nothing else
            if (!ProjectStore::isCurrent(sqlManager->database())) {
                QObject::connect(&engine, &QQmlApplicationEngine::quit, &QGuiApplication::quit);
                const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
                const QString copy = ProjectStore::backupPath(dataDir);
                engine.rootContext()->setContextProperty(
                    "storageDiskFull",
                    ProjectStore::isOutOfSpace(error, QStorageInfo(dataDir).bytesAvailable(),
                                               QFileInfo(sqlManager->database().databaseName()).size()));
                engine.rootContext()->setContextProperty(
                    "storageCopy", QFileInfo::exists(copy) ? QDir::toNativeSeparators(copy) : QString());
                engine.load(QUrl("qrc:/qml/StorageProblem.qml"));
                return engine.rootObjects().isEmpty() ? 1 : app.exec();
            }
        }
    }
    QObject::connect(&controller, &AiModelController::sendRunActiveChanged, &dataController,
                     [&]() { dataController.setProjectLocked(controller.sendRunActive()); });
    dataController.restoreProject();
    engine.rootContext()->setContextProperty("packManager", &packManager);
    engine.rootContext()->setContextProperty("SettingsManager", &settingsManager);

    // Where annotated photos are uploaded (per pack); after org name so QSettings keys match
    UploadManager uploadManager;
    uploadManager.migrateInstalledPacks(packManager.packIds());
    uploadManager.setEditingPackId(packManager.activeId());
    QObject::connect(&packManager, &PackManager::packsChanged, &uploadManager, [&]() {
        uploadManager.migrateInstalledPacks(packManager.packIds());
    });
    QObject::connect(&packManager, &PackManager::activeChanged, &uploadManager, [&]() {
        uploadManager.setEditingPackId(packManager.activeId());
    });
    // Detector NMS IoU: the user's value from the active pack's settings; unset leaves the
    // pack's own postprocess.iou in charge.
    const auto applyNmsIouOverride = [&]() {
        const double stored = uploadManager.duplicateBoxesIouForPack(packManager.activeId());
        OnnxDetector::setNmsIouOverride(DuplicateBoxes::inRange(stored) ? float(stored) : -1.f);
    };
    applyNmsIouOverride();
    // A project's other models are loaded again when they are next needed. Freed off the main
    // thread, which must not wait for a recognition that is running
    QObject::connect(&app, &QGuiApplication::applicationStateChanged, &app, [](Qt::ApplicationState state) {
        if (state == Qt::ApplicationSuspended)
            static_cast<void>(QtConcurrent::run([]() { OnnxDetector::keepOnly({}); }));
    });
    QObject::connect(&packManager, &PackManager::activeChanged, &app, applyNmsIouOverride);
    QObject::connect(&uploadManager, &UploadManager::destinationChanged, &app, applyNmsIouOverride);
    // A project of one's own sends with its own settings
    const auto projectSettingsKey = [](int projectId) {
        return projectId > 0 ? QStringLiteral("project-%1").arg(projectId) : QString();
    };
    const auto useProjectSettings = [&]() {
        const int projectId = dataController.currentProject();
        const QString key = projectSettingsKey(projectId);
        if (!key.isEmpty())
            uploadManager.ensureProjectSettings(key, dataController.firstModelOfProject(projectId));
        uploadManager.setProjectKey(key);
    };
    QObject::connect(&dataController, &DataController::currentProjectChanged, &uploadManager, useProjectSettings);
    QObject::connect(&dataController, &DataController::projectDeleted, &uploadManager, [&](int projectId) {
        uploadManager.forgetProjectSettings(projectSettingsKey(projectId));
    });
    useProjectSettings();
    controller.setUploadManager(&uploadManager);
    controller.setPackManager(&packManager);
    engine.rootContext()->setContextProperty("uploadManager", &uploadManager);

    FileHandler fileHandler; // TODO - check if this is needed in QML
    engine.rootContext()->setContextProperty("fileHandler", &fileHandler);

    QClipboardProxy *clipboardProxy = new QClipboardProxy(QGuiApplication::clipboard());
    engine.rootContext()->setContextProperty("clipboard", clipboardProxy);

    // Settings must be in memory before any QML Component.onCompleted can saveSettings().
    QObject::connect(&settingsManager, SIGNAL(settingsUpdated(const Settings&)),
                     &controller, SLOT(updateSettings(const Settings&)));
    QObject::connect(&settingsManager, SIGNAL(settingsUpdated(const Settings&)),
                     &dataController, SLOT(updateSettings(const Settings&)));
    settingsManager.loadSettings();

#ifdef KLAMSY_APP_CHECK
    AppCheck::showMessages();
#endif
    // Load your QML file that uses the predictions variable
    const QUrl url("qrc:/Main.qml");
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed,
        &app, []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);
    engine.load(url);

    // The engine has already said why
    if (engine.rootObjects().isEmpty()) {
        qCritical("Main.qml could not be loaded");
        return 1;
    }
    QObject *item = engine.rootObjects().first();

    QObject::connect(item, SIGNAL(qmlProcessFirstImage(QString,bool)),
                     &dataController, SLOT(processFirstImage(QString,bool)));

    QObject::connect(item, SIGNAL(qmlSendImagesForProcessing(QVariant,bool)),
                     &dataController, SLOT(processAndSaveImages(QVariant,bool)));

    // There is a new image opened, AString holds Base64 of an image to analyse
    QObject::connect(item, SIGNAL(qmlSendCurrentImageToRecognize()),
                     &controller, SLOT(sendCurrentImageToRecognize()));

    // On-device recognition finishes after the photo is shown; redraw the boxes then.
    QObject::connect(&dataController, &DataController::predictionsComputed,
                     &controller, &AiModelController::predictionsReady);

    // If The Model Server replies that the image was already uploaded, we can replace annotations,
    // this connections serves to replace Model Server's annotations to Client's suggestion
    QObject::connect(item, SIGNAL(qmlForceSendAnnotationToSave()),
                     &controller, SLOT(forceSendAnnotationToSave()));

    // There is a new image captured, A String holds Base64 of an image to analyse
    QObject::connect(item, SIGNAL(qmlSaveCaptureButtonClickedSignal(QString)),
                     &controller, SLOT(saveCapturedPictureButtonClicked(QString)));

    QObject::connect(item, SIGNAL(qmlImportXmlAnnotations(QString)),
                     &dataController, SLOT(importXmlAnnotations(QString)));// TODOTODO no such slot

    QObject::connect(item, SIGNAL(qmlRemoveImage(QString)),
                     &dataController, SLOT(scheduleRemoveImage(QString)));

    QObject::connect(&engine, &QQmlApplicationEngine::quit, &QGuiApplication::quit);

    QObject::connect(&dataController, &DataController::settingsFetched,
                     [&](const QJsonObject& newSettingsJson, bool overrideAll) {
                         settingsManager.setSettingsFromJson(newSettingsJson, overrideAll);
                     });

    QObject::connect(item, SIGNAL(qmlSendAllImagesMenuItemSignal(bool)),
                     &controller, SLOT(sendUpdatedFullImagesDeferWrapper(bool)));
    /*
    // Workaround for using lambda with QML signal, possibly to move QTimer to SignaRouter, but let it be as is
    SignalRouter signalRouter;
    QObject::connect(item, SIGNAL(qmlSendAllImagesMenuItemSignal(bool)),
                     &signalRouter, SLOT(sendUpdatedFullImagesToSignalRouter(bool)));
    // QTimer needed to defer a bit launch of sending files, giving QML component from SendingPopup.qml time to construct
    // Otherwise it appears after the sending the files
    QObject::connect(&signalRouter, &SignalRouter::sendUpdatedFullImagesFromSignalRouter,
                     [&controller](bool resized) {
                         QTimer::singleShot(500, [resized, &controller]() {
                             controller.sendUpdatedFullImages(resized);
                         });
                     });*/
    //setOpenedFilesList

    // connection for sending annotations to Server side if they have been changed on Client
    // in this case we replace Server's predictions to Clients Annotations, we put confidence of Client's annotations as 100%
    /*QObject::connect(item, SIGNAL(qmlSendAnnotationsIfChangedSignal(QList<QVariant>)),
                     &controller, SLOT(changePredictionsToAnnotations(QList<QVariant>)));
*/
    // Quitting does not wait for a cloud pack's server, nor send the photos still queued
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [] { CloudRecognizer::cancelAll(); });

#ifdef KLAMSY_APP_CHECK
    return AppCheck::run(item);
#else
    return app.exec();
#endif
}
