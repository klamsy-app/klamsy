#include "appcheck.h"
#include "applanguage.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QUrl>
#include <QXmlStreamReader>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>

namespace AppCheck {
namespace {

constexpr int splashMs = 17000;     // past the splash, which waits 15 s for a camera
constexpr int openMs = 500;         // a page or sheet opening or closing
constexpr int thumbnailMs = 2000;   // a photo's thumbnail and record are made on another thread
constexpr int editStepMs = 200;
constexpr int mostClassesOfAModel = 1000;

QtMessageHandler defaultHandler = nullptr;
QStringList qmlErrors;

// What the QML engine only warns about, though something on screen is then wrong
void keepQmlErrors(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
    static const char *const errors[] = {"TypeError", "ReferenceError", "Unable to assign",
                                         "non-existent", "is not defined",
                                         "Binding loop", "as a selected file"};
    for (const char *error : errors) {
        if (message.contains(QLatin1String(error))) {
            qmlErrors << message;
            break;
        }
    }
    defaultHandler(type, context, message);
}

void wait(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
}

// Runs a line of JavaScript as Main.qml would, with its ids and functions
QVariant inWindow(QObject *window, const QString &code)
{
    QQmlExpression expression(qmlContext(window), window, code);
    const QVariant result = expression.evaluate();
    if (expression.hasError())
        qmlErrors << expression.error().toString();
    return result;
}

bool waitFor(QObject *window, const QString &condition)
{
    constexpr int timeoutMs = 10000;
    QElapsedTimer timer;
    timer.start();
    while (!inWindow(window, condition).toBool()) {
        if (timer.elapsed() > timeoutMs)
            return false;
        wait(50);
    }
    return true;
}

int failures = 0;

// Whether this run is in a language whose texts are not the source ones
bool startsTranslated()
{
    const QString language = qEnvironmentVariable("KLAMSY_APP_CHECK_LANGUAGE");
    return !language.isEmpty() && language != QLatin1String("en");
}

void check(bool passed, const char *what)
{
    if (passed) {
        qInfo("PASS: %s", what);
    } else {
        ++failures;
        qCritical("FAIL: %s", what);
    }
}

// The pages and sheets that are only created when asked for
void openEveryPage(QObject *window)
{
    static const char *const pages[] = {
        "actionsMenu.openFrom(null)", "actionsMenu.openSettings(\"models\")", "actionsMenu.openSettings(\"send\")",
        "actionsMenu.openSettings(\"photos\")", "actionsMenu.openSettings(\"boxes\")",
        "actionsMenu.openSettings(\"model\")", "actionsMenu.openSettings(\"modelClasses\")",
        "actionsMenu.openSettings(\"project\", dataController.currentProject)",
        "actionsMenu.openSettings(\"look\")",
        "actionsMenu.openSettings(\"\")", "projectsSheet.show()", "packPicker.open()",
    };
    for (const char *page : pages) {
        const int before = qmlErrors.size();
        inWindow(window, QLatin1String(page));
        wait(openMs);
        check(qmlErrors.size() == before, page);
    }
}

// The x of the first box stored for the open photo, -1 without one
double storedX(QObject *window)
{
    return inWindow(window, QStringLiteral(
        "(function() { const boxes = dataController.getImagesPredictionsByFileName(imageUrl);"
        " return boxes.length ? Number(boxes[0].x) : -1 })()")).toDouble();
}

// Opening a project lists all its photos and reads only the one shown. With
// KLAMSY_APP_CHECK_PHOTOS set to a large number the time of opening is worth reading
void aStripReadsOnlyWhatIsShown(QObject *window)
{
    bool asked = false;
    const int wanted = qEnvironmentVariableIntValue("KLAMSY_APP_CHECK_PHOTOS", &asked);
    const int added = asked && wanted > 2 ? wanted : 2;
    QStringList paths;
    for (int i = 0; i < added; ++i) {
        QImage image(640, 480, QImage::Format_RGB32);
        image.fill(QColor::fromHsv(i % 360, 120, 200));
        for (int bit = 0; bit < 16; ++bit)
            image.setPixel(10 + 8 * bit, 10, (i >> bit) & 1 ? qRgb(0, 0, 0) : qRgb(255, 255, 255));
        for (int x = 0; x < 40; ++x)
            for (int y = 0; y < 40; ++y)
                image.setPixel(20 + x + (i % 14) * 40, 40 + y + (i / 14 % 10) * 40, qRgb(0, 0, 0));
        const QString file = QDir::current().filePath(QStringLiteral("strip-%1.jpg").arg(i));
        if (!image.save(file))
            check(false, "a photo for the strip is written");
        paths.append(QUrl::fromLocalFile(file).toString());
        inWindow(window, QStringLiteral("dataController.ensurePhotoOpened(\"%1\")").arg(paths.last()));
    }
    inWindow(window, QStringLiteral(
        "dataController.insertOrUpdatePrediction(\"%1\", [{x: 100, y: 100, width: 60, height: 40,"
        " confidence: 1.0, class: \"0\"}])").arg(paths.first()));
    const auto open = QStringLiteral(
        "dataController.openProject(dataController.ownProjects().find(p => p.name === \"%1\").projectId)");
    const QString back = inWindow(window, QStringLiteral("dataController.currentProjectName")).toString();
    inWindow(window, open.arg(QStringLiteral("check")));
    wait(thumbnailMs);
    QElapsedTimer timer;
    timer.start();
    inWindow(window, open.arg(back));
    const int count = added + 1;
    check(waitFor(window, QStringLiteral("imageListView.count === %1").arg(count)),
          "a project lists all its photos at once");
    check(inWindow(window, QStringLiteral("controller.sendSheetPhotoCount(\"project\") === %1").arg(count)).toBool(),
          "the send sheet counts every photo of the project, read or not");
    check(inWindow(window, QStringLiteral("controller.sendSheetPhotos(\"project\").length === %1"
                                          " && dataController.photosOfProject().length === %1").arg(count)).toBool(),
          "and asks for as many as the database has");
    qInfo() << "Opened a project of" << count << "photos in" << timer.elapsed() << "ms";
    check(inWindow(window, QStringLiteral("dataController.getImagesPredictionsByFileName(\"%1\").length === 0")
                               .arg(paths.first())).toBool(),
          "a photo not shown has not been read");
    inWindow(window, QStringLiteral("openListedPhoto(\"%1\")").arg(paths.first()));
    check(waitFor(window, QStringLiteral("annotations.length === 1")),
          "a photo shown later brings its boxes");
    // What main() connects for recognition: without it boxes are saved and never drawn
    const auto answers = QStringLiteral(
        "(function() { let rang = false; const hear = () => rang = true; controller.%1.connect(hear);"
        " %2(); controller.%1.disconnect(hear); return rang })()");
    check(inWindow(window, answers.arg(QStringLiteral("predictionsReady"),
                                       QStringLiteral("dataController.predictionsComputed"))).toBool(),
          "a finished recognition tells the screen");
    check(inWindow(window, answers.arg(QStringLiteral("predictionsNotAskedReady"),
                                       QStringLiteral("mainWindow.qmlSendCurrentImageToRecognize"))).toBool(),
          "an opened photo asks for its recognition");
    // A project opened again shows the photo it was left on, not the newest
    inWindow(window, open.arg(QStringLiteral("check")));
    wait(thumbnailMs);
    inWindow(window, open.arg(back));
    check(waitFor(window, QStringLiteral("imageListView.count === %1 && String(imageUrl) === \"%2\""
                                         " && imageListView.currentIndex < imageListView.count - 1")
                              .arg(count).arg(paths.first())),
          "a project opens where it was left");
    // Photos ticked among all photos are sent, copied and removed by the same means as one photo
    inWindow(window, QStringLiteral("showAllPhotos(); allPhotosPage.selecting = true; allPhotosPage.selectAll()"));
    check(waitFor(window, QStringLiteral("allPhotosPage.opened && allPhotosPage.tickedPaths.length === %1").arg(count)),
          "Select all ticks every photo of the filter");
    check(waitFor(window, QStringLiteral(
              "(function() { let ticks = 0; const walk = item => {"
              " if (item.objectName === \"tileTick\" && item.visible) ++ticks;"
              " for (const child of item.children) walk(child) };"
              " walk(allPhotosPage.contentItem); return ticks > 0 })()")),
          "a chosen photo shows a tick");
    inWindow(window, QStringLiteral("allPhotosPage.goBack()"));
    check(inWindow(window, QStringLiteral("allPhotosPage.opened && !allPhotosPage.selecting")).toBool(),
          "Back ends the selection first");
    check(inWindow(window, QStringLiteral(
              "(controller.setSelectedPhotos([\"%1\"]), controller.sendSheetPhotoCount(\"selected\") === 1)")
                               .arg(paths.first())).toBool(),
          "the send sheet takes the ticked photos only");
    inWindow(window, QStringLiteral("allPhotosPage.selecting = true; allPhotosPage.toggle(\"%1\");"
                                    " allPhotosPage.act(paths => allPhotosPage.removeRequested(paths))")
                         .arg(paths.first()));
    check(waitFor(window, QStringLiteral("!allPhotosPage.visible && imageListView.count === %1"
                                         " && removedPhotos !== null").arg(count - 1)),
          "a ticked photo is removed with Undo offered");
    inWindow(window, QStringLiteral("undoRemovePhotos()"));
    check(waitFor(window, QStringLiteral("imageListView.count === %1").arg(count)), "and Undo brings it back");
    inWindow(window, QStringLiteral("openListedPhoto(\"%1\")").arg(paths.first()));
    // With a filter the strip and the arrows keep to its photos; the whole project stays listed
    inWindow(window, QStringLiteral("setStripFilter(2); openListedPhoto(filteredPaths[0])"));
    check(waitFor(window, QStringLiteral("stripFilter === 2 && filteredPaths.length === 2 && filteredStrip.visible"
                                         " && imageListView.count === %1").arg(count)),
          "a filter shows its photos in the strip");
    // With nowhere to send, a small window says so in place of Send
    inWindow(window, QStringLiteral("actionsMenu.openSendSheet()"));
    check(waitFor(window, QStringLiteral("noDestinationSheet.opened && actionsMenu.activeSendSheet === null")),
          "Send without a destination asks for one");
    inWindow(window, QStringLiteral("noDestinationSheet.close(); actionsMenu.openDestination()"));
    wait(openMs);
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.goUp()"));
    check(waitFor(window, QStringLiteral("!actionsMenu.settingsPage.opened")),
          "Back from the destination's setting leaves it");
    // A destination of its own for the checks below
    inWindow(window, QStringLiteral(
        "uploadManager.editingPackId = \"project-\" + dataController.currentProject;"
        " uploadManager.destinationId = \"http\"; uploadManager.httpFileUrl = \"https://example.test/photo\";"
        " uploadManager.allowed = true"));
    inWindow(window, QStringLiteral("actionsMenu.openSendSheet()"));
    check(waitFor(window, QStringLiteral("actionsMenu.activeSendSheet !== null"
                                         " && actionsMenu.activeSendSheet.filterCount === 2"
                                         " && controller.sendSheetPhotoCount(\"filtered\") === 2")),
          "the send window offers the photos of the filter");
    check(inWindow(window, QStringLiteral(
              "(function() { const body = actionsMenu.activeSendSheet.contentItem;"
              " return body.contentItem.children[0].width <= body.width - 12 })()")).toBool(),
          "the send window leaves its scroll bar a strip of its own");
    inWindow(window, QStringLiteral("actionsMenu.activeSendSheet.close()"));
    wait(openMs);
    inWindow(window, QStringLiteral("moveToTheRightItemInListView()"));
    check(inWindow(window, QStringLiteral("String(imageUrl) === \"%1\"").arg(paths.first())).toBool(),
          "the next photo is one of the filter");
    inWindow(window, QStringLiteral("removeCurrentPhoto(false)"));
    check(waitFor(window, QStringLiteral("stripFilter === 2 && filteredPaths.length === 1"
                                         " && String(imageUrl) === filteredPaths[0]"
                                         " && imageListView.count === %1").arg(count - 1)),
          "a photo taken out leaves the filter and its neighbour there opens");
    inWindow(window, QStringLiteral("undoRemovePhotos()"));
    check(waitFor(window, QStringLiteral("stripFilter === 0 && imageListView.count === %1").arg(count)),
          "Undo brings it back and shows the whole project");
}

// Puts one box on the open photo, takes it into edit mode and moves it
// Settings saves on the way out: a name it cannot save keeps the page open once
void aNameThatIsTakenIsNotDroppedSilently(QObject *window)
{
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject)"));
    check(waitFor(window, QStringLiteral("actionsMenu.settingsPage.opened && actionsMenu.settingsPage.projectEditor.nameText !== \"\"")),
          "the page of the project is open");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.projectEditor.nameText = \"check\"; actionsMenu.settingsPage.goUp()"));
    check(inWindow(window, QStringLiteral("actionsMenu.settingsPage.opened && actionsMenu.settingsPage.projectEditor.message !== \"\""))
              .toBool(),
          "a name that is taken is said and the page stays");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.goUp()"));
    check(waitFor(window, QStringLiteral("!actionsMenu.settingsPage.visible")), "a second Back leaves without the change");
}

bool moveABoxInEditMode(QObject *window)
{
    inWindow(window, QStringLiteral(
        "annotations = [{x: 100, y: 100, width: 60, height: 40, confidence: 1.0, class: \"0\"}];"
        "dataController.insertOrUpdatePrediction(imageUrl, annotations);"
        "drawRectangles(annotations);"
        "onCreateResizableRectangle((mainImage.width - scaledImageWidth) / 2 + 70 * widthScaleFactor,"
        " (mainImage.height - scaledImageHeight) / 2 + 80 * heightScaleFactor,"
        " 60 * widthScaleFactor, 40 * heightScaleFactor, \"0\", 0, false);"
        "selectedRectangle.x += 40 * widthScaleFactor"));
    wait(editStepMs);
    return inWindow(window, QStringLiteral("selectedRectangle !== null")).toBool()
           && qAbs(storedX(window) - 100) < 1;
}

// The system finished deleting a photo's file while a box of it was still under edit: the photo
// stays deleted, and the box is not written back to it
void aDeletedPhotoIsNotBroughtBackByItsBoxUnderEdit(QObject *window)
{
    inWindow(window, QStringLiteral("updateAndProcessImage(imageListView.model.get(0).originalImage)"));
    check(waitFor(window, QStringLiteral("mainImage.status === Image.Ready && scaledImageWidth > 0 && widthScaleFactor > 0")),
          "the photo is open to be deleted");
    wait(thumbnailMs);
    check(moveABoxInEditMode(window), "a box is under edit on the photo");
    const QString gonePath = inWindow(window, QStringLiteral(
        "(function() { const path = String(imageListView.model.get(imageListView.currentIndex).originalImage);"
        " deviceFileDeleter.finished([path], 0, []); return path })()")).toString();
    check(!gonePath.isEmpty(), "the photo's file was reported deleted");
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "selectedRectangle === null && dataController.boxesInAllProjects([\"%1\"]) === 0").arg(gonePath)).toBool(),
          "no box is written back to a photo deleted from the device");
    check(inWindow(window, QStringLiteral("stripPaths().map(String).indexOf(\"%1\") < 0").arg(gonePath)).toBool(),
          "the deleted photo is not in the strip");
}

// A disk without a trash: nothing is forgotten before the question is answered
void deletingForGoodIsAskedWhenTheTrashRefuses(QObject *window)
{
    const int photos = inWindow(window, QStringLiteral("imageListView.model.count")).toInt();
    inWindow(window, QStringLiteral("deviceFileDeleter.finished([], 1, [\"/no-trash/photo.jpg\"])"));
    check(waitFor(window, QStringLiteral("noTrashSheet.opened")), "deleting for good is asked when the trash refuses");
    check(photos > 0 && inWindow(window, QStringLiteral("imageListView.model.count")).toInt() == photos,
          "no photo leaves before the answer");
    inWindow(window, QStringLiteral("noTrashSheet.close()"));
    check(waitFor(window, QStringLiteral("!noTrashSheet.visible")), "the question closes");
}

// Whatever leaves the photo's project or its classes saves the box under edit first
void editedBoxIsSaved(QObject *window)
{
    static const char *const ways[][2] = {
        {"packPicker.open()", "the box under edit is saved when the model list opens"},
        {"showProjects()", "the box under edit is saved when the projects open"},
        {"actionsMenu.classesRequested()", "the box under edit is saved when the classes open"},
    };
    for (const auto &way : ways) {
        check(moveABoxInEditMode(window), "a box is under edit");
        inWindow(window, QLatin1String(way[0]));
        wait(openMs);
        check(inWindow(window, QStringLiteral("selectedRectangle === null")).toBool()
              && storedX(window) > 120, way[1]);
        inWindow(window, QStringLiteral("packPicker.close(); projectsSheet.close();"
                                        "annotatePackEdit.close(); projectClassesSheet.close()"));
        wait(openMs);
    }
}

// A deleted box cannot come back once the classes have changed: its class may be gone
void undoIsDroppedWithTheClasses(QObject *window)
{
    moveABoxInEditMode(window);
    inWindow(window, QStringLiteral("deleteCurrentAnnotationInDialog()"));
    check(inWindow(window, QStringLiteral("canUndoRemove")).toBool(), "a deleted box can be given back");
    inWindow(window, QStringLiteral("refreshClasses()"));
    check(!inWindow(window, QStringLiteral("canUndoRemove")).toBool(),
          "no Undo after the classes were refreshed");
}

// A project without a model searches nothing, and says it has none
void aProjectWithoutAModel(QObject *window, const QString &url)
{
    inWindow(window, QStringLiteral("dataController.createProject(\"bare\", \"\", \"\")"));
    check(!inWindow(window, QStringLiteral("dataController.projectHasModel")).toBool()
          && inWindow(window, QStringLiteral("workTitle !== \"bare\" && workTitle.indexOf(\"bare\") === 0")).toBool(),
          "a project without a model says so in the header");
    check(inWindow(window, QStringLiteral("imageListView.model.count === 0")).toBool(),
          "a new project shows no photos of another");
    inWindow(window, QStringLiteral("beginCaptureTimeline()"));
    check(inWindow(window, QStringLiteral("!processing && !captureDetectPending")).toBool(),
          "nothing is searched for after a shot without a model");
    inWindow(window, QStringLiteral("clearCaptureHandoffFlags(); packPicker.choose(\"other\", \"Other\")"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("dataController.currentProjectName === \"bare\""
                                          " && projectModelSheet.visible")).toBool(),
          "choosing a model in a project asks first");
    inWindow(window, QStringLiteral("projectModelSheet.close(); imageUrl = \"%1\"").arg(url));
    wait(openMs);
    inWindow(window, QStringLiteral("annotations = [{x: 1, y: 1, width: 9, height: 9, class: 0}]"));
    check(inWindow(window, QStringLiteral("annotations.length === 1 && photoPackNotice === \"\"")).toBool(),
          "boxes in a project without a model bring no model notice");
    inWindow(window, QStringLiteral("annotations = []"));
}

void tap(QObject *window, const QString &item);

// The visible item of that name, over the window or on the Settings page
QString shown(const char *name)
{
    return QStringLiteral(
               "(function find(item) { if (!item) return null;"
               " if (item.objectName === \"%1\" && item.visible) return item;"
               " for (const child of item.children) { const found = find(child); if (found) return found }"
               " return null })(mainWindow.Overlay.overlay)")
        .arg(QLatin1String(name));
}

// Models is a row of Settings and of the title panel; a project lists its own, each can be taken out and added again
void takingAModelOutAndAddingIt(QObject *window)
{
    const auto ofProject = QStringLiteral("dataController.isModelOfProject(packManager.packs[0].id)");
    inWindow(window, QStringLiteral("actionsMenu.activateEntry(\"models\")"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("actionsMenu.settingsPage.currentSection === \"models\""
                                          " && actionsMenu.settingsPage.entrySection === \"models\"")).toBool(),
          "Model in the title panel opens the models, and Back leaves them");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.goUp()"));
    wait(openMs);
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject)"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("!!%1 && !!%2").arg(shown("projectModelRemove"), shown("projectModelAdd"))).toBool(),
          "a model of the project can be taken out, and one added");
    tap(window, shown("projectModelRemove"));
    wait(openMs);
    const QString question =
        inWindow(window, shown("projectModelRemoveText") + QStringLiteral(".text")).toString();
    bool classesGo = false;
    for (int count = 1; count <= mostClassesOfAModel && !classesGo; ++count) {
        classesGo = question.contains(QCoreApplication::translate(
            "ProjectPage", "%n of its classes without boxes go with it.", nullptr, count));
    }
    check(classesGo, "the question says that the classes without boxes go");
    tap(window, shown("projectModelRemoveCancel"));
    wait(openMs);
    check(inWindow(window, ofProject).toBool(), "Cancel keeps the model");
    tap(window, shown("projectModelRemove"));
    wait(openMs);
    tap(window, shown("projectModelRemoveConfirm"));
    wait(openMs);
    check(!inWindow(window, ofProject).toBool() && !inWindow(window, shown("projectModelCheck")).toBool(),
          "taken out, the model is not on the project's page");
    tap(window, shown("projectModelAdd"));
    wait(openMs);
    inWindow(window, QStringLiteral("%1.clicked()").arg(shown("projectModelOffer")));
    wait(openMs);
    check(inWindow(window, QStringLiteral("dataController.recognisingModels.length > 0 && !!%1 && %1.checked")
                               .arg(shown("projectModelCheck"))).toBool(),
          "a model added to the project comes in switched on");
    // The way from there to install one more, and back to the project
    tap(window, shown("projectModelAdd"));
    wait(openMs);
    if (inWindow(window, QStringLiteral("!!%1").arg(shown("projectModelInstall"))).toBool()) {
        tap(window, shown("projectModelInstall"));
        wait(openMs);
        check(inWindow(window, QStringLiteral("actionsMenu.settingsPage.currentSection === \"models\"")).toBool(),
              "from there a model can be added to the app");
        inWindow(window, QStringLiteral("actionsMenu.settingsPage.goUp()"));
        wait(openMs);
        check(inWindow(window, QStringLiteral("actionsMenu.settingsPage.currentSection === \"project\"")).toBool(),
              "Back from it returns to the project");
    } else {
        inWindow(window, QStringLiteral("%1.clicked()").arg(shown("projectModelAddCancel")));
        wait(openMs);
    }
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
    wait(openMs);
}

void pressBack(QObject *window)
{
    for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, Qt::Key_Back, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &event);
    }
}

// The classes of a model are in the project as soon as it is added, and stay when it is unticked
void aModelsClassesComeAndGoWithIt(QObject *window)
{
    inWindow(window, QStringLiteral("dataController.createProject(\"with model\", \"\", \"\")"));
    const auto classes = QStringLiteral(
        "dataController.ownProjects().find(p => p.name === \"with model\").classes");
    const auto use = QStringLiteral(
        "dataController.setModelOfProject(dataController.currentProject, packManager.packs[0].id, %1)");
    check(inWindow(window, classes).toInt() == 0 && inWindow(window, use.arg(QStringLiteral("true"))).toBool()
          && inWindow(window, classes).toInt() > 0,
          "a model brings its classes at once");
    // Unticked, the model stays with its classes and nothing is recognised or said of it
    const auto tick = QStringLiteral(
        "dataController.setAllModelsTicked(dataController.currentProject, %1)");
    inWindow(window, QStringLiteral("dataController.openProject(dataController.ownProjects()"
                                    ".find(p => p.name === \"with model\").projectId)"));
    wait(openMs);
    check(inWindow(window, tick.arg(QStringLiteral("false"))).toBool()
          && inWindow(window, QStringLiteral("!dataController.projectHasModel && photoPackNotice === \"\""
                                             " && dataController.isModelOfProject(packManager.packs[0].id)")).toBool()
          && inWindow(window, classes).toInt() > 0,
          "a model that is not ticked stays and does not recognise");
    check(inWindow(window, tick.arg(QStringLiteral("true"))).toBool()
          && inWindow(window, QStringLiteral("dataController.projectHasModel")).toBool(),
          "ticked again it recognises");
    check(inWindow(window, use.arg(QStringLiteral("false"))).toBool() && inWindow(window, classes).toInt() > 0
          && inWindow(window, QStringLiteral(
                 "dataController.recognisingModels.indexOf(packManager.packs[0].id) < 0"
                 " && dataController.isModelOfProject(packManager.packs[0].id)")).toBool(),
          "a model unticked on the project's page stays with its classes");

    // The project's page and the title panel show the same ticks, whichever changed them
    const auto pageCheck = QStringLiteral(
        "(function find(item) { if (item.objectName === \"projectModelCheck\" && item.visible) return item;"
        " for (const child of item.children) { const found = find(child); if (found) return found }"
        " return null })(actionsMenu.settingsPage.contentItem)");
    const auto panelTicks = QStringLiteral(
        "packPicker.ticked.indexOf(packManager.packs[0].id) >= 0");
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject)"));
    wait(openMs);
    check(!inWindow(window, pageCheck + QStringLiteral(".checked")).toBool(), "the page shows the model unticked");
    check(inWindow(window, QStringLiteral(
              "dataController.projectDetails(dataController.currentProject).models"
              ".every(m => m.inProject === dataController.isModelOfProject(m.packId) && (m.inProject || !m.used))")).toBool(),
          "a model the project has not is told apart from one switched off");
    tap(window, pageCheck);
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "dataController.recognisingModels.indexOf(packManager.packs[0].id) >= 0")).toBool(),
          "ticked on the page it recognises");
    inWindow(window, QStringLiteral("packPicker.open()"));
    wait(openMs);
    check(inWindow(window, panelTicks).toBool(), "the panel shows the tick made on the page");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close(); packPicker.open()"));
    wait(openMs);
    tap(window, QStringLiteral(
        "(function find(item) { if (item.objectName === \"packPickerModelLink\" && item.visible) return item;"
        " for (const child of item.children) { const found = find(child); if (found) return found }"
        " return null })(mainWindow.Overlay.overlay)"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "!packPicker.opened && actionsMenu.settingsPage.currentSection === \"models\"")).toBool(),
          "the word Model opens Models");
    pressBack(window);
    wait(openMs);
    // The page is destroyed once it has closed
    check(inWindow(window, QStringLiteral("!actionsMenu.settingsPage || !actionsMenu.settingsPage.opened")).toBool(),
          "one Back from it returns to the photo");
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject); packPicker.open()"));
    wait(openMs);
    inWindow(window, QStringLiteral("packPicker.toggle(packManager.packs[0].id)"));
    wait(openMs);
    check(!inWindow(window, panelTicks).toBool()
          && !inWindow(window, pageCheck + QStringLiteral(".checked")).toBool(),
          "unticked in the panel, the page follows at once");
    inWindow(window, QStringLiteral("packPicker.toggle(packManager.packs[0].id)"));
    wait(openMs);
    check(inWindow(window, pageCheck + QStringLiteral(".checked")).toBool(),
          "ticked in the panel, the page follows at once");
    inWindow(window, QStringLiteral("packPicker.close(); actionsMenu.settingsPage.close()"));
    wait(openMs);
    takingAModelOutAndAddingIt(window);
    const auto firstFact = QStringLiteral(
        "projectsSheet.facts(dataController.ownProjects().find(p => p.name === \"with model\"))"
        ".split(\"\\n\")[0]");
    check(inWindow(window, firstFact + QStringLiteral(".indexOf(packManager.packs[0].name) >= 0")).toBool(),
          "the facts start with the model that recognises");
    inWindow(window, tick.arg(QStringLiteral("false")));
    check(inWindow(window, firstFact + QStringLiteral(
              " === projectsSheet.recognisedBy(dataController.recognisingModels"
              ".map(id => packManager.packInfo(id).name))")).toBool()
          && inWindow(window, firstFact + QStringLiteral(".indexOf(packManager.packs[0].name) < 0")).toBool(),
          "unticked, they do not name it");
}

// This build has no server of its own, so Settings has no Account
void noAccountWithoutAServer(QObject *window)
{
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"\")"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "AppFeatures.cloudSync"
              " || !actionsMenu.settingsPage.sections.some(s => s.id === \"account\")")).toBool(),
          "Settings offers no account without a server");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
    wait(openMs);
}

// On a phone the screens of projects take the whole window, and Back goes one level up
void theScreensOfAPhoneArePages(QObject *window)
{
    inWindow(window, QStringLiteral("projectsSheet.phoneLook = true; projectsSheet.show()"));
    check(waitFor(window, QStringLiteral("projectsSheet.opened && projectsSheet.visualRect().y === 0"
                                         " && projectsSheet.visualRect().height >= projectsSheet.parent.height - 1")),
          "the list of projects takes the window from the top");
    check(inWindow(window, QStringLiteral(
              "projectsSheet.projects.every(p => p.yours + p.fromModels === p.classes"
              " && projectsSheet.facts(p).split(\"\\n\").length === (p.fromModels > 0 ? 5 : 4))")).toBool(),
          "a project's facts tell its own classes from those of its models");
    // The name has the row to itself: a long line of classes used to push it out
    check(inWindow(window, QStringLiteral(
              "(function() { const list = projectsSheet.contentItem; let rows = [];"
              " (function walk(item) { if (item.objectName === \"projectsRow\") rows.push(item);"
              " for (const child of item.children) walk(child) })(projectsSheet.contentItem);"
              " return rows.length > 0 && rows.every(row => row.note === \"\" && row.width > 100) })()")).toBool(),
          "a project's row in the list is its name");
    inWindow(window, QStringLiteral("projectsSheet.startNew(); projectsSheet.goBack()"));
    check(inWindow(window, QStringLiteral("projectsSheet.opened && projectsSheet.step === \"list\"")).toBool(),
          "Back from a new project returns to the list");
    inWindow(window, QStringLiteral("projectsSheet.edit(dataController.currentProject)"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("projectsSheet.opened && actionsMenu.settingsPage.opened")).toBool(),
          "the page of a project opens over the list");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.goUp()"));
    check(waitFor(window, QStringLiteral("projectsSheet.opened")), "Back from a project returns to the list");
    wait(openMs);
    inWindow(window, QStringLiteral("projectsSheet.choose(dataController.currentProject)"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("projectsSheet.opened")).toBool(),
          "tapping a project opens it and leaves the list on screen");
    inWindow(window, QStringLiteral("projectsSheet.close(); projectsSheet.phoneLook = false"));
    wait(openMs);
}

// What a project says of its classes, and a model of each of its own
void classesSayWhereTheyComeFrom(QObject *window)
{
    inWindow(window, QStringLiteral("projectClassesSheet.show(\"\")"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "projectClassesSheet.totals === \"\" ? projectClassesSheet.classes.length === 0"
              " : /\\d+.*\\(.*\\d+/.test(projectClassesSheet.totals)")).toBool(),
          "the classes are totalled above their list");
    inWindow(window, QStringLiteral("projectClassesSheet.startRename({classId: 0, name: \"gift\"})"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "(function() { let found = false; (function walk(item) {"
              " if (item.objectName === \"projectClassesRenameScope\") found = item.visible;"
              " for (const child of item.children) walk(child) })(projectClassesSheet.contentItem);"
              " return found })()")).toBool(),
          "renaming says it changes this project only");
    inWindow(window, QStringLiteral("projectClassesSheet.close()"));
    wait(openMs);
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"models\");"
                                    " actionsMenu.settingsPage.openModel(packManager.activeId)"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "(function() { let add = false; (function walk(item) {"
              " if (item.objectName === \"modelAdd\") add = true;"
              " for (const child of item.children) walk(child) })(actionsMenu.settingsPage.contentItem);"
              " return !add })()")).toBool(),
          "a model's page adds nothing to a project");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
    wait(openMs);
}

// A finger on the middle of an item, delivered through the window as a touch of a person is
void tap(QObject *window, const QString &item)
{
    const QVariantList at = inWindow(window, QStringLiteral(
        "(function() { const item = %1; const p = item.mapToItem(null, item.width / 2, item.height / 2);"
        " return [p.x, p.y] })()").arg(item)).toList();
    auto *view = qobject_cast<QQuickWindow *>(window);
    if (!view || at.size() != 2)
        return;
    const QPointF point(at.at(0).toDouble(), at.at(1).toDouble());
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent event(type, point, view->mapToGlobal(point), Qt::LeftButton,
                          type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(view, &event);
    }
}

// One press is one step: a section of Settings goes to the list, and the list leaves
void theBackKeyGoesOneStepInSettings(QObject *window)
{
    for (const char *section : {"models", "send", "photos"}) {
        inWindow(window, QStringLiteral("actionsMenu.openSettings()"));
        wait(openMs);
        inWindow(window, QStringLiteral("actionsMenu.settingsPage.currentSection = \"%1\"").arg(QLatin1String(section)));
        wait(openMs);
        pressBack(window);
        wait(openMs);
        check(inWindow(window, QStringLiteral("actionsMenu.settingsPage.opened"
                                              " && actionsMenu.settingsPage.currentSection === \"list\"")).toBool(),
              "one Back in a section of Settings returns to its list");
        pressBack(window);
        check(waitFor(window, QStringLiteral("!actionsMenu.settingsPage.opened")), "Back at the list leaves Settings");
        wait(openMs);
    }
    inWindow(window, QStringLiteral("actionsMenu.openSettings(); aboutSheet.open()"));
    wait(openMs);
    pressBack(window);
    wait(openMs);
    check(inWindow(window, QStringLiteral("!aboutSheet.opened && actionsMenu.settingsPage.opened")).toBool(),
          "Back closes About over Settings and no more");
    pressBack(window);
    wait(openMs);
}

// With the cursor in a field one Back is still one step: the keyboard itself is the system's to close
void theBackKeyGoesOneStepFromATextField(QObject *window)
{
    const struct { const char *open; const char *root; const char *after; const char *says; } fields[] = {
        {"projectsSheet.show(); projectsSheet.startNew()", "projectsSheet.contentItem",
         "projectsSheet.opened && projectsSheet.step === \"list\"", "Back from a new project's name is one step"},
        {"projectClassesSheet.show(\"\"); projectClassesSheet.startRename({classId: \"0\", name: \"gift\"})",
         "projectClassesSheet.contentItem",
         "projectClassesSheet.opened && projectClassesSheet.step === \"list\"", "Back from a class's name is one step"},
        {"actionsMenu.openSettings(\"project\", dataController.currentProject)", "actionsMenu.settingsPage.contentItem",
         "!actionsMenu.settingsPage.opened || actionsMenu.settingsPage.currentSection === \"list\"",
         "Back from a project's name is one step"},
        {"actionsMenu.openSettings(); actionsMenu.settingsPage.currentSection = \"send\";"
         " uploadManager.destinationId = \"http\"", "actionsMenu.settingsPage.contentItem",
         "actionsMenu.settingsPage.opened && actionsMenu.settingsPage.currentSection === \"list\"",
         "Back from a field of Settings is one step"},
    };
    for (const auto &field : fields) {
        inWindow(window, QLatin1String(field.open));
        wait(openMs);
        const bool focused = inWindow(window, QStringLiteral(
            "(function find(item) { if (item.visible && item.cursorPosition !== undefined && item.enabled) {"
            " item.forceActiveFocus(); return item.activeFocus }"
            " for (const child of item.children) if (child.visible && find(child)) return true;"
            " return false })(%1)").arg(QLatin1String(field.root))).toBool();
        pressBack(window);
        wait(openMs);
        check(focused && inWindow(window, QLatin1String(field.after)).toBool(), field.says);
        inWindow(window, QStringLiteral("projectClassesSheet.close(); projectsSheet.close();"
                                        " if (actionsMenu.settingsPage) actionsMenu.settingsPage.close()"));
        wait(openMs);
    }
}

// The licences are opened from About
void backFromTheLicencesReturnsToAbout(QObject *window)
{
    inWindow(window, QStringLiteral("aboutSheet.open()"));
    wait(openMs);
    inWindow(window, QStringLiteral("aboutSheet.licensesRequested()"));
    wait(openMs);
    pressBack(window);
    check(waitFor(window, QStringLiteral("!licensesSheet.opened && aboutSheet.opened")),
          "Back from the licences returns to About");
    inWindow(window, QStringLiteral("aboutSheet.close()"));
    wait(openMs);
}

// The Back key closes each panel by itself, without the window being asked to close
void theBackKeyClosesEveryPanel(QObject *window)
{
    const struct { const char *open; const char *opened; const char *says; } panels[] = {
        {"packPicker.open()", "packPicker.opened", "the Back key closes the panel under the title"},
        {"projectsSheet.show()", "projectsSheet.opened", "the Back key closes Projects"},
        {"projectClassesSheet.show(\"\")", "projectClassesSheet.opened", "the Back key closes Classes"},
        {"aboutSheet.open()", "aboutSheet.opened", "the Back key closes About"},
        {"licensesSheet.open()", "licensesSheet.opened", "the Back key closes the licences"},
        {"allPhotosPage.show(0)", "allPhotosPage.opened", "the Back key closes all photos"},
        {"noDestinationSheet.ask(\"NotSetUp\")", "noDestinationSheet.opened",
         "the Back key closes the word on a missing destination"},
        {"actionsMenu.openSettings()", "actionsMenu.settingsPage.opened", "the Back key leaves Settings"},
    };
    for (const auto &panel : panels) {
        inWindow(window, QLatin1String(panel.open));
        wait(openMs);
        const bool opened = inWindow(window, QLatin1String(panel.opened)).toBool();
        pressBack(window);
        check(opened && waitFor(window, QStringLiteral("!(%1)").arg(QLatin1String(panel.opened))), panel.says);
        wait(openMs);
        // Back from the licences opens About, which they belong to
        inWindow(window, QStringLiteral("aboutSheet.close()"));
        wait(openMs);
    }
}

// The three dots open one page. What opens from a row is one level above it, and Back from the
// page returns to the photo
// Boxes drawn with no model ticked are filed under a name of the project's own, which is no model
void boxesOfNoModelNameNoModel(QObject *window)
{
    check(inWindow(window, QStringLiteral(
              "(function find(item) { if (item.objectName === \"photoNoticeText\") return item.text;"
              " for (const child of item.children) { const found = find(child); if (found !== undefined) return found } })"
              "(mainWindow.contentItem).indexOf(\"project-\") < 0 && mainWindow.photoPackId.startsWith(\"project-\")")).toBool(),
          "a photo with no model's boxes is not said to have a model called by a project's number");
}

// The pages of Settings there are, all of them or those on the screen
int settingsPages(QObject *window, bool onScreenOnly = false)
{
    // A page destroyed by a step of this check waits for the event loop the check never returns to
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    int pages = 0;
    for (const QObject *object : window->findChildren<QObject *>()) {
        if (QByteArray(object->metaObject()->className()).startsWith("SettingsPage_QMLTYPE")
            && (!onScreenOnly || object->property("visible").toBool()))
            ++pages;
    }
    return pages;
}

// A page is made at every opening, so the old ones are destroyed, but none that is still in use
void settingsPagesGoOnlyWhenNothingUsesThem(QObject *window)
{
    const auto dots = QStringLiteral(
        "(function find(item) { if (item.objectName === \"photoMoreButton\" && item.visible) return item;"
        " for (const child of item.children) { const found = find(child); if (found) return found }"
        " return null })(mainWindow.contentItem)");
    const auto onList = QStringLiteral("actionsMenu.settingsPage.opened"
                                       " && actionsMenu.settingsPage.currentSection === \"list\"");
    const auto gone = QStringLiteral("!actionsMenu.settingsPage.visible");
    const auto openAndLeave = [&]() {
        tap(window, dots);
        wait(openMs);
        pressBack(window);
        wait(openMs);
    };
    for (int round = 0; round < 5; ++round)
        openAndLeave();
    check(settingsPages(window) == 1, "Settings opened and left over and over keeps one page, not all of them");

    tap(window, dots);
    tap(window, dots);
    wait(openMs);
    check(settingsPages(window, true) == 1 && inWindow(window, onList).toBool(),
          "a quick double tap on the three dots opens one page");
    pressBack(window);
    check(waitFor(window, gone), "one Back leaves what a double tap opened");

    // While the page before is still on its way out
    tap(window, dots);
    wait(openMs);
    pressBack(window);
    inWindow(window, QStringLiteral("actionsMenu.openSettings()"));
    wait(2 * openMs);
    check(settingsPages(window, true) == 1 && inWindow(window, onList).toBool(),
          "Settings asked for while it closes opens, and stays usable");
    pressBack(window);
    check(waitFor(window, gone), "and Back leaves it");

    // With the keyboard in a field of the page underneath
    const auto openProject = QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject)");
    const QString name = inWindow(window, QStringLiteral("dataController.currentProjectName")).toString();
    inWindow(window, openProject);
    wait(openMs);
    inWindow(window, QStringLiteral("%1.forceActiveFocus(); %1.text = %1.text + \" typed\"").arg(shown("projectName")));
    inWindow(window, QStringLiteral("actionsMenu.openSettings()"));
    wait(openMs);
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("!!%1 && %1.text.endsWith(\" typed\")").arg(shown("projectName"))).toBool(),
          "a page under another keeps what is being typed in it");
    pressBack(window);
    wait(openMs);
    check(inWindow(window, QStringLiteral("dataController.currentProjectName")).toString()
              == name + QStringLiteral(" typed"),
          "leaving it saves what was typed, the keyboard still in the field");
    inWindow(window, QStringLiteral("dataController.saveProject(dataController.currentProject, \"%1\", \"\")").arg(name));

    // With a question of the page underneath still open
    const bool had = inWindow(window, QStringLiteral("dataController.isModelOfProject(packManager.packs[0].id)")).toBool();
    inWindow(window, QStringLiteral("dataController.setModelOfProject(dataController.currentProject,"
                                    " packManager.packs[0].id, true)"));
    inWindow(window, openProject);
    wait(openMs);
    inWindow(window, QStringLiteral("%1.clicked()").arg(shown("projectModelRemove")));
    wait(openMs);
    inWindow(window, QStringLiteral("actionsMenu.openSettings()"));
    wait(openMs);
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("!!%1").arg(shown("projectModelRemoveCancel"))).toBool(),
          "a question of a page under another is still there to answer");
    inWindow(window, QStringLiteral("%1.clicked()").arg(shown("projectModelRemoveCancel")));
    wait(openMs);
    pressBack(window);
    wait(openMs);
    openAndLeave();
    check(settingsPages(window) == 1, "the pages that were under another are destroyed once left");
    if (!had)
        inWindow(window, QStringLiteral("dataController.removeModelFromProject(dataController.currentProject,"
                                        " packManager.packs[0].id)"));
}

// The fields of one Settings page or dialog under a stand-in keyboard. They are found by what they
// are, not by name, so that a field added later is checked too. Returns how many were checked
int fieldsStandAboveTheKeyboard(QObject *window, QObject *owner, const QString &host)
{
    constexpr int keyboardHeight = 260;
    const auto fields = QStringLiteral(
        "(function find(item, out) { if (!item.visible) return out;"
        " if (item.cursorRectangle !== undefined && item.readOnly === false && item.enabled) out.push(item);"
        " for (const child of item.children) find(child, out); return out })(keyboard.flick.contentItem, [])");
    const auto top = QStringLiteral("(keyboard.host.height - %1)").arg(keyboardHeight);
    inWindow(owner, QStringLiteral("keyboard.keyboardArea = Qt.rect(0, %1, keyboard.host.width, %2)")
                        .arg(top).arg(keyboardHeight));
    wait(openMs);
    const int count = inWindow(owner, fields + QStringLiteral(".length")).toInt();
    int hidden = 0;
    int unpasted = 0;
    for (int i = 0; i < count; ++i) {
        const auto field = QStringLiteral("%1[%2]").arg(fields).arg(i);
        inWindow(owner, field + QStringLiteral(".forceActiveFocus()"));
        wait(openMs / 3);
        const bool seen = inWindow(owner, QStringLiteral(
            "(function(field, flick) {"
            " const tall = field.height > 96;"
            " const at = field.mapToItem(null, tall ? field.cursorRectangle : Qt.rect(0, 0, field.width, field.height));"
            " const room = flick.mapToItem(null, Qt.rect(0, 0, flick.width, flick.height));"
            " return at.y + at.height <= %1 + 0.5 && at.y >= room.y - 0.5"
            " && at.y + at.height <= room.y + room.height + 0.5 })(%2, keyboard.flick)").arg(top, field)).toBool();
        if (!seen) {
            ++hidden;
            qWarning("field %d of %s is not above the keyboard", i, qPrintable(host));
        }
        if (!inWindow(owner, field + QStringLiteral(".echoMode === 2")).toBool()) // TextInput.Password
            continue;
        const auto button = QStringLiteral(
            "Array.from(%1.children).find(child => child.objectName === \"pasteButton\" && child.visible)").arg(field);
        const QString before = inWindow(owner, field + QStringLiteral(".text")).toString();
        QGuiApplication::clipboard()->clear();
        inWindow(owner, button + QStringLiteral(".clicked()"));
        const bool kept = inWindow(owner, field + QStringLiteral(".text")).toString() == before;
        QGuiApplication::clipboard()->setText(QStringLiteral("copied-key"));
        inWindow(owner, button + QStringLiteral(".clicked()"));
        if (!kept || inWindow(owner, field + QStringLiteral(".text")).toString() != QLatin1String("copied-key"))
            ++unpasted;
    }
    check(hidden == 0, "every field with the cursor stands above the keyboard");
    check(unpasted == 0, "a key field takes the copied key from its button, and an empty clipboard leaves it");
    check(inWindow(owner, QStringLiteral(
              "(function(flick) { flick.contentY = Math.max(0, flick.contentHeight - flick.height);"
              " return flick.mapToItem(null, Qt.rect(0, 0, flick.width, flick.height)).y >= -0.5"
              " && flick.mapToItem(null, Qt.rect(0, 0, flick.width, flick.height)).y"
              " + flick.mapToItem(null, Qt.rect(0, 0, flick.width, flick.height)).height <= %1 + 0.5 })(keyboard.flick)")
              .arg(top)).toBool(),
          "with the keyboard open the page scrolls to its last row");
    inWindow(owner, QStringLiteral("keyboard.keyboardArea = Qt.rect(0, 0, 0, 0)"));
    wait(openMs);
    check(inWindow(owner, QStringLiteral("keyboard.flick.contentY <= Math.max(0, keyboard.flick.contentHeight"
                                         " - keyboard.flick.height) + 0.5")).toBool(),
          "nothing is left scrolled past the end once the keyboard closes");
    QGuiApplication::clipboard()->clear();
    return count;
}

void theKeyboardCoversNoField(QObject *window)
{
    const int width = inWindow(window, QStringLiteral("mainWindow.width")).toInt();
    const int height = inWindow(window, QStringLiteral("mainWindow.height")).toInt();
    inWindow(window, QStringLiteral("mainWindow.width = 320; mainWindow.height = 568"));
    const QString destination = inWindow(window, QStringLiteral("uploadManager.destinationId")).toString();
    const QString cloud = inWindow(window, QStringLiteral(
        "(function() { packManager.createCloudPack({ service: \"roboflow\", name: \"Keyboard check\","
        " classNames: \"one\", model: \"project/1\", url: \"\", body: \"\", keyHeader: \"\","
        " responseList: \"\", apiKey: \"old-key\", allowed: true });"
        " const found = Array.from(packManager.packs).find(pack => pack.name === \"Keyboard check\");"
        " return found ? found.id : \"\" })()")).toString();
    check(!cloud.isEmpty(), "a cloud model for the keyboard check is made");

    const auto page = [&]() {
        return inWindow(window, QStringLiteral("actionsMenu.settingsPage")).value<QObject *>();
    };
    for (const bool turned : {false, true}) {
        const auto turn = [&](QObject *item) {
            if (turned)
                inWindow(item, QStringLiteral("openRotation = 90; layoutTurned()"));
            wait(openMs);
        };
        const auto ofDialog = QStringLiteral(
            "(function find(item) { if (item.objectName === \"%1\") return item;"
            " for (const child of item.children) { const found = find(child); if (found) return found } })"
            "(keyboard.flick.contentItem)");
        int checked = 0;
        inWindow(window, QStringLiteral("actionsMenu.openSettings()"));
        wait(openMs);
        turn(page());
        for (const char *service : {"http", "roboflow-dataset", "huggingface-dataset"}) {
            inWindow(window, QStringLiteral("uploadManager.destinationId = \"%1\";"
                                            " actionsMenu.settingsPage.currentSection = \"send\"")
                                 .arg(QLatin1String(service)));
            wait(openMs);
            checked += fieldsStandAboveTheKeyboard(window, page(), QLatin1String(service));
        }
        for (const char *section : {"user", "project", "look", "camera", "boxes", "photos"}) {
            inWindow(window, QStringLiteral("actionsMenu.settingsPage.projectId = dataController.currentProject;"
                                            " actionsMenu.settingsPage.currentSection = \"%1\"")
                                 .arg(QLatin1String(section)));
            wait(openMs);
            checked += fieldsStandAboveTheKeyboard(window, page(), QLatin1String(section));
        }
        check(checked >= 9, "the fields of the Settings pages were found");

        inWindow(window, QStringLiteral("actionsMenu.settingsPage.currentSection = \"models\""));
        wait(openMs);
        QObject *wizard = page()->findChild<QObject *>(QStringLiteral("cloudPackWizard"));
        check(wizard != nullptr, "the wizard of a cloud model is there");
        if (wizard) {
            checked = 0;
            inWindow(wizard, QStringLiteral("resetWizard(); open()"));
            wait(openMs);
            turn(wizard);
            for (int service = 0; service < 3; ++service) {
                for (int step = 0; step < 4; ++step) {
                    inWindow(wizard, ofDialog.arg(QStringLiteral("wizardServiceCombo"))
                                         + QStringLiteral(".currentIndex = %1; step = %2").arg(service).arg(step));
                    wait(openMs / 3);
                    checked += fieldsStandAboveTheKeyboard(window, wizard, QStringLiteral("wizard"));
                }
            }
            check(checked >= 8, "the fields of the wizard were found");
            inWindow(wizard, QStringLiteral("close()"));
        }
        inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
        wait(openMs);

        inWindow(window, QStringLiteral("annotatePackEdit.openFor(\"%1\")").arg(cloud));
        wait(openMs);
        QObject *editor = inWindow(window, QStringLiteral("annotatePackEdit")).value<QObject *>();
        turn(editor);
        inWindow(editor, ofDialog.arg(QStringLiteral("packEditAsText")) + QStringLiteral(".checked = true"));
        wait(openMs);
        check(fieldsStandAboveTheKeyboard(window, editor, QStringLiteral("model editor")) >= 2,
              "the fields of the model's editor were found");
        inWindow(window, QStringLiteral("annotatePackEdit.close()"));
        wait(openMs);
    }

    // The frame stands clear of the status bar on some screens; the page must not add it again
    const auto arrow = QStringLiteral(
        "(function find(item) { if (item.objectName === \"settingsBack\") return item.mapToItem(null, 0, 0).y;"
        " for (const child of item.children) { const y = find(child); if (y !== undefined) return y } })"
        "(actionsMenu.settingsPage.contentItem)");
    qreal at[2] = {};
    for (int i = 0; i < 2; ++i) {
        inWindow(window, QStringLiteral("frame.anchors.topMargin = %1").arg(i * 29));
        inWindow(window, QStringLiteral("actionsMenu.openSettings()"));
        wait(openMs);
        at[i] = inWindow(window, arrow).toReal();
        check(inWindow(window, QStringLiteral(
                  "actionsMenu.settingsPage.contentItem.mapToItem(null, 0, 0).y === 0"
                  " && actionsMenu.settingsPage.contentItem.height === actionsMenu.settingsPage.height")).toBool(),
              "the page of Settings takes the window from edge to edge, in every style");
        inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
        wait(openMs);
    }
    check(qAbs(at[0] - at[1]) < 0.5, "the Settings title stands as far down whether or not the frame is inset");
    inWindow(window, QStringLiteral(
        "frame.anchors.topMargin = Qt.binding(() => mainWindow.photoChromeShown ? 0 : systemBarsInsets.top)"));

    inWindow(window, QStringLiteral("projectModelSheet.close()")); // asked about the model made above
    inWindow(window, QStringLiteral("packManager.removePack(\"%1\"); uploadManager.destinationId = \"%2\";"
                                    " mainWindow.width = %3; mainWindow.height = %4")
                         .arg(cloud, destination).arg(width).arg(height));
    wait(openMs);
}

// What is painted, not what says it is visible: the progress of a send must be on the screen
bool progressIsPainted(QQuickWindow *window)
{
    const QImage shot = window->grabWindow();
    const QColor surface = inWindow(window, QStringLiteral("Theme.surface")).value<QColor>();
    for (const qreal x : {0.1, 0.5, 0.9}) {
        for (const qreal y : {0.45, 0.65}) {
            if (shot.pixelColor(int(x * shot.width()), int(y * shot.height())).rgb() != surface.rgb())
                return false;
        }
    }
    return true;
}

void theSendIsSeen(QQuickWindow *window)
{
    QTcpServer silent; // takes the photo and never answers
    check(silent.listen(QHostAddress::LocalHost), "a server that does not answer is there");
    inWindow(window, QStringLiteral(
        "uploadManager.editingPackId = \"project-\" + dataController.currentProject;"
        " uploadManager.destinationId = \"http\"; uploadManager.httpFileUrl = \"http://127.0.0.1:%1/photo\";"
        " uploadManager.allowed = true").arg(silent.serverPort()));
    const auto ofSheet = QStringLiteral(
        "(function find(item) { if (item.objectName === \"sendButton\") return item;"
        " for (const child of item.children) { const found = find(child); if (found) return found } })"
        "(mainWindow.Overlay.overlay)");
    const auto stop = QStringLiteral(
        "(function find(item) { if (item.objectName === \"sendingOkButton\") return item;"
        " for (const child of item.children) { const found = find(child); if (found) return found } })"
        "(sendingFilesPopup)");
    for (const bool fromSettings : {true, false}) {
        if (fromSettings) {
            inWindow(window, QStringLiteral("actionsMenu.openSettings()"));
            wait(openMs);
            inWindow(window, QStringLiteral(
                "(function find(item) { if (item.objectName === \"settingsSection-send\") { item.clicked(); return true }"
                " for (const child of item.children) if (find(child)) return true; return false })"
                "(actionsMenu.settingsPage.contentItem)"));
        } else {
            inWindow(window, QStringLiteral("actionsMenu.openSendSheet()")); // as the results panel does
        }
        check(waitFor(window, QStringLiteral("actionsMenu.activeSendSheet !== null && actionsMenu.activeSendSheet.opened")),
              "the send window opens");
        check(!progressIsPainted(window), "nothing of the progress is on the screen before Send");
        tap(window, ofSheet);
        wait(openMs);
        check(waitFor(window, QStringLiteral("sendingFilesPopup.listViewModel.count > 0")), "Send starts a send");
        const auto line = QStringLiteral(
            "(function find(item) { if (item.objectName === \"keepOpenLine\") return item;"
            " for (const child of item.children) { const found = find(child); if (found) return found } })"
            "(sendingFilesPopup)");
        if (inWindow(window, QStringLiteral("controller.sendRunActive")).toBool())
            check(inWindow(window, line + QStringLiteral(".visible")).toBool(), "while photos go, the list says to keep the app open");
        check(progressIsPainted(window), fromSettings ? "after Send from Settings the progress is on the screen"
                                                      : "after Send from the results the progress is on the screen");
        pressBack(window);
        wait(openMs);
        check(progressIsPainted(window), "Back does not hide a send that is going on");
        if (inWindow(window, QStringLiteral("controller.sendRunActive")).toBool())
            tap(window, stop); // Stop
        check(waitFor(window, QStringLiteral("!controller.sendRunActive")), "the send ends");
        check(waitFor(window, QStringLiteral("sendingFilesPopup.failReason.length > 0"
                                              " || sendingFilesPopup.fatalStopMessage.length > 0")),
              "a photo that did not go says why on the progress list");
        wait(openMs);
        tap(window, stop); // OK
        check(waitFor(window, QStringLiteral("!sendingFilesPopup.visible")) && !progressIsPainted(window),
              "OK takes the progress off the screen");
    }
    inWindow(window, QStringLiteral("uploadManager.destinationId = \"\""));
}

void theThreeDotsOpenOnePage(QObject *window)
{
    const auto open = [&]() {
        tap(window, QStringLiteral(
                "(function find(item) { if (item.objectName === \"photoMoreButton\" && item.visible) return item;"
                " for (const child of item.children) { const found = find(child); if (found) return found }"
                " return null })(mainWindow.contentItem)"));
        wait(openMs);
    };
    const auto onList = QStringLiteral("actionsMenu.settingsPage.opened"
                                       " && actionsMenu.settingsPage.currentSection === \"list\"");
    inWindow(window, QStringLiteral("mascotTour.skip()")); // the first-run tour takes every tap
    wait(openMs);
    open();
    check(inWindow(window, onList).toBool(), "the three dots of the screen open Settings at once");
    check(inWindow(window, QStringLiteral(
              "actionsMenu.settingsPage.sections.map(s => s.id).filter(id => id !== \"account\"&& id !== \"diagnostics\").join()"
              " === \"send,export,projects,models,boxes,look,camera,about\"")).toBool(),
          "the rows of Settings stand in their order");
    check(inWindow(window, QStringLiteral("%1.visible && %1.text === dataController.currentProjectName")
                               .arg(shown("settingsProjectHeading"))).toBool(),
          "the first group is headed by the open project");
    check(inWindow(window, QStringLiteral("%1.enabled && %2.enabled")
                               .arg(shown("settingsSection-send"), shown("settingsSection-export"))).toBool(),
          "a project with photos can send and export them");
    const struct { const char *row; const char *opened; const char *says; } sheets[] = {
        {"settingsSection-projects", "projectsSheet.opened", "Projects opens over Settings, and Back returns there"},
        {"settingsAboutButton", "aboutSheet.opened", "the i beside the title opens About, and Back returns"},
        {"settingsSection-about", "aboutSheet.opened", "About opens over Settings, and Back returns there"},
    };
    for (const auto &sheet : sheets) {
        // The last rows may be below the screen's edge, where a tap does not reach
        inWindow(window, shown(sheet.row) + QStringLiteral(".clicked()"));
        wait(openMs);
        const bool opened = inWindow(window, QLatin1String(sheet.opened)).toBool();
        pressBack(window);
        check(opened && waitFor(window, QStringLiteral("!(%1) && %2").arg(QLatin1String(sheet.opened), onList)),
              sheet.says);
        wait(openMs);
    }
    for (const char *section : {"models", "boxes", "look", "camera"}) {
        const QByteArray row = QByteArray("settingsSection-") + section;
        inWindow(window, QStringLiteral("%1.clicked()").arg(shown(row.constData())));
        wait(openMs);
        const bool opened = inWindow(window, QStringLiteral("actionsMenu.settingsPage.currentSection === \"%1\"")
                                                     .arg(QLatin1String(section))).toBool();
        pressBack(window);
        wait(openMs);
        check(opened && inWindow(window, onList).toBool(), "Back from a page of Settings returns to its rows");
    }
    pressBack(window);
    check(waitFor(window, QStringLiteral("!actionsMenu.settingsPage.opened")), "Back from Settings returns to the photo");
    wait(openMs);
    settingsPagesGoOnlyWhenNothingUsesThem(window);

    // The page of the open project exports it too
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject)"));
    wait(openMs);
    inWindow(window, QStringLiteral("%1.clicked()").arg(shown("projectExportRow")));
    wait(openMs);
    check(inWindow(window, QStringLiteral("actionsMenu.exportDialog.visible")).toBool(),
          "the page of a project exports it");
    inWindow(window, QStringLiteral("actionsMenu.exportDialog.close(); actionsMenu.settingsPage.close()"));
    wait(openMs);
    // The window of the file dialog takes the keys along, and offscreen nobody gives them back
    qobject_cast<QQuickWindow *>(window)->requestActivate();
    wait(openMs);
    // While the phone is turned the title over the photo is hidden, and Settings offers it
    inWindow(window, QStringLiteral("actionsMenu.showPhotoHeader = true; actionsMenu.openSettings()"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "actionsMenu.settingsPage.sections.map(s => s.id).filter(id => id !== \"account\" && id !== \"diagnostics\").join()"
              " === \"send,export,projects,models,boxes,look,camera,about\""
              " && %1.enabled && %1.height >= 48").arg(shown("settingsProjectHeading"))).toBool(),
          "turned, the rows stand as upright and the heading is a link a finger can hit");
    inWindow(window, QStringLiteral("%1.clicked()").arg(shown("settingsProjectHeading")));
    check(waitFor(window, QStringLiteral("packPicker.opened || packPicker.overlayOpen")),
          "the project's heading opens the panel under the title");
    inWindow(window, QStringLiteral("packPicker.close(); actionsMenu.showPhotoHeader = Qt.binding("
                                    "() => mainWindow.photoChromeRotated)"));
    wait(openMs);
    // Scrolled to its end, the page leaves under the last card the space there is between cards
    const int tall = inWindow(window, QStringLiteral("mainWindow.height")).toInt();
    inWindow(window, QStringLiteral("mainWindow.height = 568; actionsMenu.openSettings()"));
    wait(openMs);
    inWindow(window, QStringLiteral(
        "(function(f) { f.contentY = f.contentHeight - f.height })(%1)").arg(shown("settingsPagesFlick")));
    check(inWindow(window, QStringLiteral("%1.contentY > 0 && %1.height - %2.mapToItem(%1, 0, %2.height).y >= Theme.space3 - 0.5")
                               .arg(shown("settingsPagesFlick"), shown("settingsSection-about"))).toBool(),
          "the last card stands clear of the screen's edge");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close(); mainWindow.height = %1").arg(tall));
    wait(openMs);
    // Classes are on the page of the project, and Back returns there
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject)"));
    wait(openMs);
    inWindow(window, QStringLiteral("%1.clicked()").arg(shown("projectClassesRow")));
    wait(openMs);
    const bool classes = inWindow(window, QStringLiteral("projectClassesSheet.opened")).toBool();
    pressBack(window);
    check(classes && waitFor(window, QStringLiteral("!projectClassesSheet.opened && actionsMenu.settingsPage.opened"
                                                     " && actionsMenu.settingsPage.currentSection === \"project\"")),
          "Classes open from the page of the project, and Back returns to it");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
    wait(openMs);
    // About from the i and from the last row leaves the page where it was scrolled to
    const int height = inWindow(window, QStringLiteral("mainWindow.height")).toInt();
    inWindow(window, QStringLiteral("mainWindow.height = 568; actionsMenu.openSettings()"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("%1.width >= 48 && %1.height >= 48 && %1.Accessible.name === %2.text")
                               .arg(shown("settingsAboutButton"), shown("settingsSection-about"))).toBool(),
          "the i is a button a finger can hit, named as the row it doubles");
    check(inWindow(window, QStringLiteral("%1.mapToItem(%2, 0, 0).y < 0.5")
                               .arg(shown("settingsProjectHeading"), shown("settingsPagesFlick"))).toBool(),
          "nothing empty stands between the title and the first group");
    for (const char *way : {"settingsAboutButton", "settingsSection-about"}) {
        inWindow(window, QStringLiteral("%1.contentY = 40").arg(shown("settingsPagesFlick")));
        inWindow(window, shown(way) + QStringLiteral(".clicked()"));
        wait(openMs);
        const bool about = inWindow(window, QStringLiteral("aboutSheet.opened")).toBool();
        pressBack(window);
        wait(openMs);
        check(about && inWindow(window, QStringLiteral("!aboutSheet.opened && %1.contentY === 40")
                                            .arg(shown("settingsPagesFlick"))).toBool(),
              "Back from About returns to the same place of Settings");
    }
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close(); mainWindow.height = %1").arg(height));
    wait(openMs);
    // With nothing to send or export the rows say so
    const int project = inWindow(window, QStringLiteral("dataController.currentProject")).toInt();
    inWindow(window, QStringLiteral("dataController.openProject(dataController.createProject(\"bare\", \"\", \"\"));"
                                    " actionsMenu.openSettings()"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("!%1.enabled && %1.note !== \"\" && !%2.enabled && %2.note !== \"\"")
                               .arg(shown("settingsSection-send"), shown("settingsSection-export"))).toBool(),
          "with no photos Send and Export say so");
    inWindow(window, QStringLiteral("actionsMenu.settingsPage.close(); dataController.openProject(%1);"
                                    " dataController.deleteProject(dataController.ownProjects()"
                                    ".find(p => p.name === \"bare\").projectId, 0)").arg(project));
    wait(openMs);
    // A step inside a page goes to the step before it, not out
    inWindow(window, QStringLiteral(
        "projectsSheet.show(); projectClassesSheet.show(\"\");"
        " projectClassesSheet.startRename({classId: \"0\", name: \"gift\"})"));
    wait(openMs);
    inWindow(window, QStringLiteral("projectClassesSheet.goBack()"));
    check(inWindow(window, QStringLiteral("projectClassesSheet.opened && projectClassesSheet.step === \"list\"")).toBool(),
          "Back from renaming a class returns to the classes");
    inWindow(window, QStringLiteral("projectClassesSheet.close(); projectsSheet.close()"));
    wait(openMs);
}

// The panel under the title is about the open project, not about every pack installed
void theTitlePanelShowsTheProject(QObject *window)
{
    inWindow(window, QStringLiteral("packPicker.open()"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "packPicker.title === dataController.currentProjectName"
              " && packPicker.rows.every(pack => dataController.isModelOfProject(pack.id))"
              " && JSON.stringify(packPicker.rows.map(pack => pack.id)) === JSON.stringify("
              "dataController.projectDetails(dataController.currentProject).models"
              ".filter(m => m.inProject).map(m => m.packId))")).toBool(),
          "the panel names the project and lists only its models, as its page does");
    check(inWindow(window, QStringLiteral("packPicker.otherChoices.length === 0")).toBool(),
          "the other projects are folded when the panel opens");
    // The words Project and Model lead to their pages, and Back returns to the photo
    const auto linkOf = [&](const char *name) {
        return QStringLiteral(
                   "(function find(item) { if (item.objectName === \"%1\" && item.visible) return item;"
                   " for (const child of item.children) { const found = find(child); if (found) return found }"
                   " return null })(mainWindow.Overlay.overlay)")
                .arg(QLatin1String(name));
    };
    check(inWindow(window, linkOf("packPickerTitleLink") + QStringLiteral(
              ".height >= 48 && ") + linkOf("packPickerTitleLink") + QStringLiteral(
              ".contentItem.font.underline")).toBool(),
          "the word Project is a link a finger can hit");
    tap(window, linkOf("packPickerTitleLink"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("projectsSheet.opened && !packPicker.opened")).toBool(),
          "the word Project opens Projects");
    inWindow(window, QStringLiteral("projectsSheet.goBack()"));
    wait(openMs);
    check(inWindow(window, QStringLiteral("!projectsSheet.opened && !(actionsMenu.settingsPage && actionsMenu.settingsPage.visible)")).toBool(),
          "Back from it returns to the photo");
    inWindow(window, QStringLiteral("packPicker.open()"));
    wait(openMs);
    inWindow(window, QStringLiteral("packPicker.projectsUnfolded = true"));
    check(inWindow(window, QStringLiteral(
              "packPicker.otherChoices.length === dataController.ownProjects().length")).toBool(),
          "the title unfolds the projects");
    // The row is taken down when the panel closes: what it said has to be read before
    const QString from = inWindow(window, QStringLiteral("dataController.currentProjectName")).toString();
    const QString other = inWindow(window, QStringLiteral(
        "(function() { const to = packPicker.otherChoices.find(p => p.name !== dataController.currentProjectName);"
        " const column = packPicker.findRow(\"packPickerProject\").parent;"
        " for (const row of column.children) if (row.objectName === \"packPickerProject\" && row.text === to.name)"
        " { row.clicked(); break } return to.name })()")).toString();
    check(waitFor(window, QStringLiteral("!packPicker.opened && dataController.currentProjectName === \"%1\"")
                              .arg(other)),
          "a project tapped in the panel is opened");
    inWindow(window, QStringLiteral(
        "dataController.openProject(dataController.ownProjects().find(p => p.name === \"%1\").projectId)").arg(from));
    wait(openMs);
    inWindow(window, QStringLiteral("packPicker.open(); packPicker.projectsUnfolded = true"));
    wait(openMs);
    // Models under a list of their own, never open together with the projects
    check(inWindow(window, QStringLiteral(
              "(function() { const model = packPicker.findRow(\"packPickerModel\");"
              " if (!model.visible) return packPicker.findRow(\"packPickerNoModel\").visible;"
              " model.clicked(); const one = packPicker.modelsUnfolded && !packPicker.projectsUnfolded;"
              " packPicker.findRow(\"packPickerTitle\").clicked();"
              " return one && packPicker.projectsUnfolded && !packPicker.modelsUnfolded })()")).toBool(),
          "the panel has a list of projects and a list of models, one unfolded at a time");
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "(function() { const box = packPicker.visualRect();"
              " const flick = packPicker.findRow(\"packPickerTitle\").parent.parent.parent;"
              " return flick.contentHeight <= flick.height + 1 || box.height >= packPicker.height * 0.7 })()")).toBool(),
          "the panel grows with what it holds");
    inWindow(window, QStringLiteral("packPicker.close()"));
    wait(openMs);
}

// The Send window names the project and leaves photos without boxes behind unless asked
void theSendWindowLeavesEmptyPhotos(QObject *window)
{
    inWindow(window, QStringLiteral(
        "uploadManager.editingPackId = \"project-\" + dataController.currentProject;"
        " uploadManager.destinationId = \"http\"; uploadManager.httpFileUrl = \"https://example.test/photo\";"
        " uploadManager.allowed = true"));
    inWindow(window, QStringLiteral("actionsMenu.activateEntry(\"send\")"));
    wait(openMs);
    check(inWindow(window, QStringLiteral(
              "actionsMenu.activeSendSheet.opened && actionsMenu.activeSendSheet.sendMode === \"newChangedBoxed\""
              " && !actionsMenu.activeSendSheet.includeUnboxed")).toBool(),
          "Send leaves photos without boxes out until asked");
    check(inWindow(window, QStringLiteral(
              "actionsMenu.activeSendSheet.inProject"
              " && actionsMenu.activeSendSheet.destinationName.length > 0"
              " && actionsMenu.activeSendSheet.checkedIds.length === actionsMenu.activeSendSheet.packRows.length")).toBool(),
          "inside a project Send names one destination and takes all its photos");
    check(!startsTranslated()
              || !inWindow(window, QStringLiteral("actionsMenu.activeSendSheet.destinationName")).toString()
                      .contains(QLatin1String("Own server")),
          "the destination is named in the chosen language");
    inWindow(window, QStringLiteral("actionsMenu.activeSendSheet.close()"));
    wait(openMs);
}

// The class sheet stands on the keyboard, not behind it
void theClassSheetStandsOnTheKeyboard(QObject *window)
{
    inWindow(window, QStringLiteral("dialog.open()"));
    check(waitFor(window, QStringLiteral("dialog.opened")), "the class sheet opens");
    inWindow(window, QStringLiteral(
        "dialog.keyboardArea = Qt.rect(0, dialog.parent.height * 0.6, dialog.width, dialog.parent.height * 0.4)"));
    check(inWindow(window, QStringLiteral(
              "dialog.visualRect().y + dialog.visualRect().height <= dialog.keyboardArea.y + 1"
              " && dialog.visualRect().y >= 0")).toBool(),
          "the class sheet stands on the keyboard");
    inWindow(window, QStringLiteral("dialog.close()"));
    check(waitFor(window, QStringLiteral("!dialog.visible")), "the class sheet is put away");
    inWindow(window, QStringLiteral("dialog.keyboardArea = Qt.rect(0, 0, 0, 0)"));
}

void editingAPhoto(QObject *window)
{
    QImage photo(640, 480, QImage::Format_RGB32);
    photo.fill(Qt::darkGreen);
    photo.save(QDir::current().filePath(QStringLiteral("photo.jpg")));
    const QString url = QUrl::fromLocalFile(QDir::current().filePath(QStringLiteral("photo.jpg"))).toString();

    check(inWindow(window, QStringLiteral("dataController.createProject(\"check\", \"bolt\\nnut\", \"\") > 0")).toBool(),
          "a project is created");
    inWindow(window, QStringLiteral(
        "cameraScreen.state = \"PhotoAnnotate\"; imageUrl = \"%1\"; qmlProcessFirstImage(\"%1\", false)").arg(url));
    const bool shown = waitFor(window, QStringLiteral(
        "mainImage.status === Image.Ready && scaledImageWidth > 0 && widthScaleFactor > 0"));
    check(shown, "a photo is shown");
    if (!shown)
        return;
    wait(thumbnailMs);
    // Several checks use the first model: without one they fail for no fault of the app
    check(inWindow(window, QStringLiteral("packManager.packs.length > 0")).toBool(),
          "the build carries a model, in brand/<brand>/packs");
    editedBoxIsSaved(window);
    theClassSheetStandsOnTheKeyboard(window);
    theScreensOfAPhoneArePages(window);
    boxesOfNoModelNameNoModel(window);
    theThreeDotsOpenOnePage(window);
    theBackKeyClosesEveryPanel(window);
    theBackKeyGoesOneStepInSettings(window);
    theBackKeyGoesOneStepFromATextField(window);
    theKeyboardCoversNoField(window);
    theSendIsSeen(qobject_cast<QQuickWindow *>(window));
    backFromTheLicencesReturnsToAbout(window);
    classesSayWhereTheyComeFrom(window);
    theTitlePanelShowsTheProject(window);
    theSendWindowLeavesEmptyPhotos(window);
    undoIsDroppedWithTheClasses(window);
    aProjectWithoutAModel(window, url);
    aModelsClassesComeAndGoWithIt(window);
    noAccountWithoutAServer(window);
    inWindow(window, QStringLiteral(
        "dataController.openProject(dataController.ownProjects().find(p => p.name === \"check\").projectId)"));
    check(waitFor(window, QStringLiteral("imageListView.model.count === 1")),
          "a project opened again shows its photos");
    inWindow(window, QStringLiteral(
        "dataController.insertOrUpdatePrediction(imageListView.model.get(0).originalImage,"
        " [{x: 100, y: 100, width: 60, height: 40, confidence: 1.0, class: \"0\"}]);"
        "copyPhotos(photoActionTargets(), dataController.ownProjects().find(p => p.name === \"bare\").projectId, \"bare\");"
        "dataController.openProject(dataController.ownProjects().find(p => p.name === \"bare\").projectId)"));
    check(waitFor(window, QStringLiteral("imageListView.model.count === 1"
                                         " && dataController.getImagesPredictionsByFileName("
                                         "imageListView.model.get(0).originalImage).length > 0")),
          "a copied photo is in the other project with its boxes");
    inWindow(window, QStringLiteral("removePhotoSheet.open()"));
    check(waitFor(window, QStringLiteral("removePhotoSheet.opened && removePhotoSheet.others === \"check\"")),
          "removing a photo names the other projects that use it");
    inWindow(window, QStringLiteral("removePhotoSheet.close()"));
    check(waitFor(window, QStringLiteral("!removePhotoSheet.visible")), "the removal sheet is put away");
    check(inWindow(window, QStringLiteral("removePhotoSheet.boxes === 2")).toBool(),
          "deleting a photo from the device counts its boxes in every project");
    inWindow(window, QStringLiteral("removeCurrentPhoto(false)"));
    check(waitFor(window, QStringLiteral(
              "imageListView.model.count === 0 && removedPhotos !== null"
              " && dataController.boxesInProject(removedPhotos.paths) === 0")),
          "a removed photo leaves the project with its boxes");
    inWindow(window, QStringLiteral("undoRemovePhotos()"));
    check(waitFor(window, QStringLiteral("imageListView.model.count === 1"
                                         " && dataController.getImagesPredictionsByFileName("
                                         "imageListView.model.get(0).originalImage).length > 0")),
          "Undo brings the photo back with its boxes");
    // All photos: the counts are those of the project's photos, and a tap opens one
    inWindow(window, QStringLiteral("showAllPhotos()"));
    check(waitFor(window, QStringLiteral("allPhotosPage.opened && allPhotosPage.counts[0] === 1"
                                         " && allPhotosPage.counts[2] === 1 && allPhotosPage.rows.length === 2")),
          "all photos lists the project's photo under its day");
    check(inWindow(window, QStringLiteral(
              "(function() { const chips = []; const walk = item => {"
              " if (item.objectName === \"allPhotosFilter\") chips.push(item);"
              " for (const child of item.children) walk(child) };"
              " walk(allPhotosPage.contentItem); allPhotosPage.filter = 1; allPhotosPage.filter = 0;"
              " return chips.map(chip => chip.selected).join() === \"true,false,false,false\" })()")).toBool(),
          "one filter of all photos is lit, the one chosen");
    inWindow(window, QStringLiteral("allPhotosPage.photoChosen(dataController.photosOfProject()[0], 0)"));
    check(waitFor(window, QStringLiteral("!allPhotosPage.visible && imageListView.currentIndex === 0"
                                         " && String(imageUrl) === dataController.photosOfProject()[0]")),
          "a photo chosen there opens");
    aStripReadsOnlyWhatIsShown(window);
    wait(thumbnailMs);
    aNameThatIsTakenIsNotDroppedSilently(window);
    aDeletedPhotoIsNotBroughtBackByItsBoxUnderEdit(window);
    deletingForGoodIsAskedWhenTheTrashRefuses(window);
}

// A photo of plain shapes, made here: no picture of anyone is ever on a screen of the pictures
QString madeUpPhoto(int number)
{
    QImage image(960, 1280, QImage::Format_RGB32);
    image.fill(QColor::fromHsv(number * 47 % 360, 70, 190));
    QPainter painter(&image);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(200, 60, 50));
    painter.drawEllipse(QRect(160, 300, 260, 260));
    painter.setBrush(QColor(50, 60, 170));
    painter.drawRect(QRect(540, 640, 240, 220));
    painter.end();
    const QString file = QDir::current().filePath(QStringLiteral("made-up-%1.jpg").arg(number));
    image.save(file);
    return QUrl::fromLocalFile(file).toString();
}

// Every text with a plural, as this start of the app shows it, with one and with two of the
// thing. The English file lists them all, which check-translations.py sees to
// Every enabled text of a sheet, page or dialog against what is really behind it. A disabled
// control is exempt, as the accessibility rules are.
constexpr auto unreadableTexts = R"JS(
(function (root) {
    const readable = 4.5
    function channel(v) { return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
    function lum(c) { return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b) }
    function blend(fg, bg, a) {
        return { r: fg.r * a + bg.r * (1 - a), g: fg.g * a + bg.g * (1 - a), b: fg.b * a + bg.b * (1 - a) }
    }
    function hex(c) {
        return "#" + [c.r, c.g, c.b].map(v => ("0" + Math.round(v * 255).toString(16)).slice(-2)).join("")
    }
    function behind(item) {
        const stack = []
        for (let it = item.parent; it; it = it.parent) {
            if (it.background && it.background.visible && it.background.color !== undefined
                    && it.background.color.a > 0)
                stack.push(it.background.color)
            if (it.text === undefined && it.color !== undefined && it.color.a > 0 && it.visible
                    && (it.radius !== undefined || it.border !== undefined))
                stack.push(it.color)
            if (stack.length && stack[stack.length - 1].a >= 0.99)
                break
        }
        let c = { r: Theme.background.r, g: Theme.background.g, b: Theme.background.b }
        for (let i = stack.length - 1; i >= 0; --i)
            c = blend(stack[i], c, stack[i].a)
        return c
    }
    const found = []
    let total = 0
    function walk(it) {
        if (!it.visible || !it.enabled)
            return
        if (typeof it.text === "string" && it.text !== "" && it.color !== undefined
                && it.contentWidth !== undefined && it.width > 0 && it.height > 0) {
            let opacity = 1
            for (let a = it; a; a = a.parent)
                opacity *= a.opacity === undefined ? 1 : a.opacity
            const bg = behind(it)
            const fg = blend(it.color, bg, it.color.a * opacity)
            const ratio = (Math.max(lum(fg), lum(bg)) + 0.05) / (Math.min(lum(fg), lum(bg)) + 0.05)
            ++total
            if (ratio < readable)
                found.push("\"" + it.text.substring(0, 30) + "\" " + hex(fg) + " on " + hex(bg) + " "
                           + ratio.toFixed(2))
        }
        for (let i = 0; i < it.children.length; ++i)
            walk(it.children[i])
    }
    walk(root)
    return JSON.stringify({ total: total, found: found })
})
)JS";

void everyTextCanBeRead(QObject *window)
{
    struct Scene {
        const char *name;
        const char *popup; // the Popup, or the Item, whose texts are read
        const char *open;
        const char *close;
    };
    const Scene scenes[] = {
        {"Projects", "projectsSheet", "projectsSheet.show()", "projectsSheet.close()"},
        {"new project", "projectsSheet", "projectsSheet.show(); projectsSheet.startNew()", "projectsSheet.close()"},
        {"classes", "projectClassesSheet", "projectClassesSheet.show(\"\")", "projectClassesSheet.close()"},
        {"copy to project", "copyPhotoSheet",
         "photoMenuSheet.paths = photoActionTargets(); copyPhotoSheet.show()", "copyPhotoSheet.close()"},
        {"title panel", "packPicker", "packPicker.open(); packPicker.projectsUnfolded = true", "packPicker.close()"},
        {"photo info", "photoInfoSheet",
         "photoInfoSheet.openFor(imageUrl, mainWindow.photoPack.name || packManager.activeId, 2, null)",
         "photoInfoSheet.close()"},
        {"photo menu", "photoMenuSheet", "photoMenuSheet.show(null, photoActionTargets())",
         "photoMenuSheet.close()"},
        // Their red warnings show only when other projects or boxes would be lost
        {"remove photo", "removePhotoSheet",
         "removePhotoSheet.open(); removePhotoSheet.others = \"Warehouse\"; removePhotoSheet.boxes = 2",
         "removePhotoSheet.close()"},
        {"remove photos", "removePhotosSheet",
         "removePhotosSheet.open(); removePhotosSheet.others = \"Warehouse\"; removePhotosSheet.boxes = 2",
         "removePhotosSheet.close()"},
        {"all photos", "allPhotosPage", "showAllPhotos()", "allPhotosPage.close()"},
        {"send", "actionsMenu.activeSendSheet", "actionsMenu.openSendSheet()",
         "actionsMenu.activeSendSheet.close()"},
        {"settings", "actionsMenu.settingsPage", "actionsMenu.openSettings(\"\")",
         "actionsMenu.settingsPage.close()"},
    };
    const char *sections[] = {"models", "look",  "camera",      "project", "send",
                              "photos",   "boxes", "diagnostics", "account"};
    int read = 0;
    QStringList unreadable;
    const auto readScene = [&](const QString &name, const QString &popup) {
        // The popup's own item holds its title and its buttons as well as its content
        const QString out = inWindow(window, QStringLiteral("(%1)(%2.contentItem ? %2.contentItem.parent : %2)")
                                                     .arg(QLatin1String(unreadableTexts), popup))
                                    .toString();
        const QJsonObject result = QJsonDocument::fromJson(out.toUtf8()).object();
        read += result.value(QLatin1String("total")).toInt();
        const QJsonArray rows = result.value(QLatin1String("found")).toArray();
        for (const QJsonValue &row : rows)
            unreadable.append(name + QLatin1String(": ") + row.toString());
    };
    for (const char *theme : {"Light", "Dark"}) {
        inWindow(window, QStringLiteral("Theme.colorScheme = \"%1\"").arg(QLatin1String(theme)));
        wait(openMs);
        const auto in = [theme](const char *scene) {
            return QLatin1String(theme) + QLatin1String(", ") + QLatin1String(scene);
        };
        for (const Scene &scene : scenes) {
            inWindow(window, QLatin1String(scene.open));
            wait(2 * openMs);
            readScene(in(scene.name), QLatin1String(scene.popup));
            inWindow(window, QLatin1String(scene.close));
            wait(openMs);
        }
        for (const char *section : sections) {
            inWindow(window, QStringLiteral("actionsMenu.openSettings(\"%1\", dataController.currentProject)")
                                     .arg(QLatin1String(section)));
            wait(2 * openMs);
            readScene(in(section), QStringLiteral("actionsMenu.settingsPage"));
            inWindow(window, QStringLiteral("actionsMenu.settingsPage.close()"));
            wait(openMs);
        }
    }
    inWindow(window, QStringLiteral("Theme.colorScheme = \"System\""));
    wait(openMs);
    check(read > 0, "the texts of the sheets and pages were read");
    for (const QString &row : std::as_const(unreadable))
        qCritical("  unreadable: %s", qPrintable(row));
    check(unreadable.isEmpty(), "every text can be read, in light and in dark");
}

void checkPlurals()
{
    QFile file(QStringLiteral(KLAMSY_APP_CHECK_PLURALS));
    check(file.open(QIODevice::ReadOnly), "the list of texts with plurals is read");
    QXmlStreamReader xml(&file);
    QByteArray context;
    int texts = 0;
    bool counted = false;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement)
            continue;
        if (xml.name() == QLatin1String("message")) {
            counted = xml.attributes().value(QLatin1String("numerus")) == QLatin1String("yes");
        } else if (xml.name() == QLatin1String("name")) {
            context = xml.readElementText().toUtf8();
        } else if (xml.name() == QLatin1String("source")) {
            const QByteArray source = xml.readElementText().toUtf8();
            ++texts;
            // A text without a number is asked for once, without one
            for (int count = counted ? 1 : -1; count <= (counted ? 2 : -1); ++count) {
                const QString shown = QCoreApplication::translate(context.constData(),
                                                                  source.constData(), nullptr, count);
                const bool said = !shown.contains(QLatin1String("(s)"))
                                  && !shown.contains(QLatin1String("(es)"));
                check(said, qPrintable(QStringLiteral("no \"(s)\" is shown: %1").arg(shown)));
            }
        }
    }
    check(texts > 0 && !xml.hasError(), "the list of texts with plurals holds texts");
}

// The screens of a phone, one picture each, from the app's own Main.qml
int takePictures(QQuickWindow *window, const QString &folder)
{
    constexpr QSize phone(390, 844);
    window->resize(phone);
    QDir().mkpath(folder);
    for (const char *sheet : {"projectsSheet", "projectClassesSheet", "projectModelSheet", "copyPhotoSheet",
                              "packPicker", "photoInfoSheet", "photoMenuSheet", "aboutSheet"})
        inWindow(window, QStringLiteral("%1.phoneLook = true").arg(QLatin1String(sheet)));

    QStringList photos;
    for (int i = 0; i < 4; ++i)
        photos << madeUpPhoto(i);
    inWindow(window, QStringLiteral("dataController.createProject(\"Garden\", \"leaf\\nstone\", \"\")"));
    inWindow(window, QStringLiteral("dataController.createProject(\"Warehouse\", \"helmet\\nvest\", \"\");"
                                    " dataController.setModelOfProject(dataController.currentProject,"
                                    " packManager.packs[0].id, true)"));
    for (const QString &photo : photos)
        inWindow(window, QStringLiteral("dataController.ensurePhotoOpened(\"%1\");"
                                        "dataController.insertOrUpdatePrediction(\"%1\", ["
                                        "{x: 160, y: 300, width: 260, height: 260, confidence: 1.0, class: \"0\"},"
                                        "{x: 540, y: 640, width: 240, height: 220, confidence: 1.0, class: \"1\"}])")
                             .arg(photo));
    // A project opened anew lists all its photos
    const auto open = QStringLiteral(
        "dataController.openProject(dataController.ownProjects().find(p => p.name === \"%1\").projectId)");
    inWindow(window, QStringLiteral("mascotTour.skip(); cameraScreen.state = \"PhotoAnnotate\""));
    inWindow(window, open.arg(QStringLiteral("Garden")));
    wait(openMs);
    inWindow(window, open.arg(QStringLiteral("Warehouse")));
    wait(thumbnailMs);
    inWindow(window, QStringLiteral("openListedPhoto(\"%1\")").arg(photos.first()));
    waitFor(window, QStringLiteral("mainImage.status === Image.Ready && scaledImageWidth > 0"));
    wait(thumbnailMs);
    inWindow(window, QStringLiteral("firstBoxesCelebration.dismissOnInteraction()"));

    // Two scenes that give one picture mean that something stayed open, or never opened
    QHash<QByteArray, QString> taken;
    const auto grab = [&](const char *name, const QString &open, const QString &close = QString()) {
        if (!open.isEmpty())
            inWindow(window, open);
        wait(2 * openMs);
        const QString file = folder + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png");
        const QImage picture = window->grabWindow();
        check(picture.save(file), name);
        const QByteArray pixels = QCryptographicHash::hash(
                QByteArrayView(picture.constBits(), picture.sizeInBytes()), QCryptographicHash::Sha256);
        check(!taken.contains(pixels),
              qPrintable(QLatin1String(name) + QStringLiteral(" differs from every earlier picture")));
        taken.insert(pixels, QLatin1String(name));
        if (!close.isEmpty()) {
            inWindow(window, close);
            wait(openMs);
        }
    };
    const auto settings = [&](const char *name, const char *section) {
        grab(name, QStringLiteral("actionsMenu.openSettings(\"%1\")").arg(QLatin1String(section)),
             QStringLiteral("actionsMenu.settingsPage.close()"));
    };
    grab("photo", QString());
    tap(window, QStringLiteral(
            "(function find(item) { if (item.objectName === \"photoMoreButton\" && item.visible) return item;"
            " for (const child of item.children) { const found = find(child); if (found) return found }"
            " return null })(contentItem)"));
    grab("settings-page", QString(), QStringLiteral("actionsMenu.settingsPage.close()"));
    grab("photo-menu", QStringLiteral("photoMenuSheet.show(null, photoActionTargets())"),
         QStringLiteral("photoMenuSheet.close()"));
    grab("copy-to-project", QStringLiteral("photoMenuSheet.paths = photoActionTargets(); copyPhotoSheet.show()"),
         QStringLiteral("copyPhotoSheet.close()"));
    grab("photo-info", QStringLiteral("photoInfoSheet.openFor(imageUrl, mainWindow.photoPack.name || packManager.activeId, 2, null)"),
         QStringLiteral("photoInfoSheet.close()"));
    grab("title-panel-projects", QStringLiteral("packPicker.open(); packPicker.projectsUnfolded = true"),
         QStringLiteral("packPicker.close()"));
    grab("title-panel-models", QStringLiteral("packPicker.open(); packPicker.modelsUnfolded = true"),
         QStringLiteral("packPicker.close()"));
    grab("projects", QStringLiteral("projectsSheet.show()"));
    grab("new-project", QStringLiteral("projectsSheet.startNew()"), QStringLiteral("projectsSheet.close()"));
    grab("all-photos", QStringLiteral("showAllPhotos()"), QStringLiteral("allPhotosPage.close()"));
    grab("classes", QStringLiteral("projectClassesSheet.show(\"\")"), QStringLiteral("projectClassesSheet.close()"));
    inWindow(window, QStringLiteral(
        "uploadManager.editingPackId = \"project-\" + dataController.currentProject;"
        " uploadManager.destinationId = \"http\"; uploadManager.httpFileUrl = \"https://example.test/photo\";"
        " uploadManager.allowed = true"));
    grab("send", QStringLiteral("actionsMenu.openSendSheet(); actionsMenu.activeSendSheet.phoneLook = true"),
         QStringLiteral("actionsMenu.activeSendSheet.close()"));
    settings("settings", "");
    settings("settings-models", "models");
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"models\");"
                                    " actionsMenu.settingsPage.openModel(packManager.activeId)"));
    grab("settings-model", QString(), QStringLiteral("actionsMenu.settingsPage.close()"));
    inWindow(window, QStringLiteral("actionsMenu.openSettings(\"models\");"
                                    " actionsMenu.settingsPage.openModel(packManager.activeId);"
                                    " actionsMenu.settingsPage.currentSection = \"modelClasses\""));
    grab("settings-model-classes", QString(), QStringLiteral("actionsMenu.settingsPage.close()"));
    settings("settings-camera", "camera");
    // These two are reached only from the project's page, and are the project's own
    const auto ofProject = [&](const char *name, const char *section) {
        grab(name,
             QStringLiteral("actionsMenu.openSettings(\"%1\", dataController.currentProject)")
                     .arg(QLatin1String(section)),
             QStringLiteral("actionsMenu.settingsPage.close()"));
    };
    ofProject("settings-project", "project");
    ofProject("settings-send", "send");
    ofProject("settings-photos", "photos");
    // The project's page asks before it takes a model out, and offers the ones to add
    const auto onModelsOfProject = [&](const char *name, const char *button, const char *close) {
        inWindow(window, QStringLiteral("actionsMenu.openSettings(\"project\", dataController.currentProject)"));
        wait(openMs);
        // Offscreen there is no graphics card: the shadow Material puts under a dialog would
        // take the dialog's own background with it
        inWindow(window, QStringLiteral(
            "(function flat(o) { for (let i = 0; i < o.data.length; ++i) { const d = o.data[i];"
            " if (d && String(d.objectName).indexOf(\"projectModel\") === 0 && d.background)"
            " d.background.layer.enabled = false;"
            " if (d && d.data) flat(d) } })(actionsMenu.settingsPage.contentItem)"));
        grab(name, shown(button) + QStringLiteral(".clicked()"));
        inWindow(window, shown(close) + QStringLiteral(".clicked(); actionsMenu.settingsPage.close()"));
        wait(openMs);
    };
    onModelsOfProject("project-add", "projectModelAdd", "projectModelAddCancel");
    onModelsOfProject("project-take-out", "projectModelRemove", "projectModelRemoveCancel");
    settings("settings-boxes", "boxes");
    settings("settings-diagnostics", "diagnostics");
    settings("settings-account", "account");
    grab("undo", QStringLiteral("removeCurrentPhoto(false)"));
    return failures ? 1 : 0;
}

} // namespace

void isolateStorage(const QString &organization, const QString &application)
{
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath());
    const QString language = qEnvironmentVariable("KLAMSY_APP_CHECK_LANGUAGE");
    if (!language.isEmpty())
        QSettings(QSettings::IniFormat, QSettings::UserScope, organization, application)
            .setValue(AppLanguage::settingsKey(), language);
}

void showMessages()
{
    qInstallMessageHandler(nullptr);
    defaultHandler = qInstallMessageHandler(keepQmlErrors);
}

int run(QObject *window)
{
    auto *quickWindow = qobject_cast<QQuickWindow *>(window);
    if (!quickWindow) {
        qCritical("FAIL: the root of Main.qml is not a window");
        return 1;
    }
    wait(splashMs);
    checkPlurals();

    const QString pictures = qEnvironmentVariable("KLAMSY_APP_CHECK_PICTURES");
    if (!pictures.isEmpty())
        return takePictures(quickWindow, pictures);

    const QString shot = qEnvironmentVariable("KLAMSY_APP_CHECK_SHOT");
    if (!shot.isEmpty() && !quickWindow->grabWindow().save(shot))
        qWarning("The window was not saved to %s", qPrintable(shot));

    const QString section = QCoreApplication::translate("SettingsPage", "Look and language");
    check((section != QLatin1String("Look and language")) == startsTranslated(),
          "the texts are in the chosen language");
    editingAPhoto(quickWindow);
    everyTextCanBeRead(quickWindow);
    openEveryPage(quickWindow); // last: what it opens stays open

    // Taking the app apart at exit is no part of the check
    qInstallMessageHandler(defaultHandler);
    if (!qmlErrors.isEmpty()) {
        ++failures;
        qCritical("FAIL: %d QML errors:\n%s", int(qmlErrors.size()),
                  qPrintable(qmlErrors.join(QLatin1Char('\n'))));
    }
    qInfo("%s: the app started and ran its checks", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}

} // namespace AppCheck
