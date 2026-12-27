// Minimal DataController / PackManager / ImageData stubs so aimodelcontroller.cpp can link in tests.
#include "cloudapi.h"
#include "dataobject.h"
#include "imagedata.h"
#include "packmanager.h"
#include "projectstore.h"
#include "brand.h"
#include "sharedstructs.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QImage>
#include <QJsonObject>
#include <QQmlFile>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

namespace {

class StubCloudApi final : public CloudApi
{
public:
    bool uploadBackup(const QString &, const QString &) override { return false; }
    void createUser(const QString &, const QString &, const QString &,
                    std::function<void(bool, QString, QString)> callback) override
    {
        callback(false, QStringLiteral("stub createUser"), QString());
    }
    void sendPin(const QString &, std::function<void(bool, QString, QString)> callback) override
    {
        callback(false, QStringLiteral("stub sendPin"), QString());
    }
    void fetchObjectsInfo(std::function<void(bool, QString, QList<ObjectInfo>)> callback) override
    {
        callback(false, QStringLiteral("stub fetchObjectsInfo"), {});
    }
    void fetchUserSettings(const QString &,
                           std::function<void(bool, const QString &, const QJsonObject &)> callback) override
    {
        callback(false, QStringLiteral("stub fetchUserSettings"), {});
    }
    void uploadLog(const QString &, const QString &,
                   std::function<void(bool, const QString &)> callback) override
    {
        callback(false, QStringLiteral("stub uploadLog"));
    }
};

} // namespace

DataController::DataController(QPointer<SqlDataManager> sqlManager_, QObject *parent)
    : sqlManager(sqlManager_), cloudApi(std::make_unique<StubCloudApi>()), QObject{parent}
{
}

void DataController::ensurePredictionsLoaded(const QString &) {}
bool DataController::processImageByPathHash(const QString &imagePath, const QString &hash)
{
    if (imagePath.isEmpty() || hash.isEmpty())
        return false;
    // Mirror production: batch send loads the photo into openedImages.
    return addOpenedImage(imagePath, 100, 100, hash).has_value();
}
std::optional<QString> DataController::getFileForSend(const QString &hash)
{
    if (!sendingResizedFiles.contains(hash))
        return std::nullopt;
    return sendingResizedFiles.value(hash);
}

std::optional<QString> DataController::saveCopyOfImage(const QString &imagePath, const bool,
                                                      const QString &)
{
    // Test hooks: paths that name a deliberate failure, or a photo already in the resized
    // folder (returned as its own path, like the real same-directory case). Otherwise a real
    // copy next to the photo, as the real function writes a new file.
    if (imagePath.contains(QStringLiteral("fail-copy")))
        return std::nullopt;
    if (imagePath.contains(QStringLiteral("in-resized-folder")))
        return imagePath;
    const QUrl url(imagePath);
    const QString local = url.isLocalFile() ? url.toLocalFile() : imagePath;
    const QString copy = local + QStringLiteral(".copy.jpg");
    QFile::remove(copy);
    if (!QFile::copy(local, copy))
        return std::nullopt;
    return url.isLocalFile() ? QUrl::fromLocalFile(copy).toString() : copy;
}

void DataController::keepBoxIds(const QString &)
{
}

void DataController::populateXmlDoc(QDomDocument &xmlDoc, const QString &hash, const QString &,
                                    const bool, const bool)
{
    // Hash names that ask for invalid VOC (Roboflow YOLO conversion failure path).
    if (hash.contains(QStringLiteral("badyolo")))
        return;
    xmlDoc.setContent(QByteArrayLiteral(
        "<?xml version=\"1.0\"?><annotation>"
        "<size><width>100</width><height>100</height></size>"
        "<object><name>1</name><bndbox>"
        "<xmin>10</xmin><ymin>10</ymin><xmax>50</xmax><ymax>50</ymax>"
        "</bndbox></object></annotation>"));
}
QString DataController::generateFileNameWithAnnotations(const QString &originalFileNameHash,
                                                        const QList<int> &, const QString,
                                                        const QString &)
{
    return originalFileNameHash;
}
QList<int> DataController::getObjectClassesFromPredictions(const QString &) { return {}; }
QVariantMap DataController::classNamesOfPack(const QString &) const { return {}; }
int DataController::classesLeavingWithModel(int, const QString &) const { return 0; }
bool DataController::removeModelFromProject(int, const QString &) { return false; }
void DataController::giveBackTicks(int) {}
void DataController::settleModel(int) {}
QString DataController::filingModelId() const { return activePackId(); }
QStringList DataController::classesUnknownToServer(const QString &hash)
{
    return hash.contains(QStringLiteral("ownclass")) ? QStringList{QStringLiteral("палета")} : QStringList{};
}
QHash<int, int> DataController::cloudClassNumbers(const QString &) { return {}; }
int DataController::boxesInProject(const QStringList &) { return 0; }
int DataController::boxesInAllProjects(const QStringList &) { return 0; }
bool DataController::removeFromProject(const QStringList &, const QStringList &) { return true; }
bool DataController::undoRemoveFromProject() { return false; }
// A class deleted on the device: the shown names no longer have it, an export still does
QMap<int, QString> DataController::exportNames(const QString &) const
{
    return {{1, QStringLiteral("kept-name")}};
}
int DataController::boxesOfProject(int) const { return 0; }
QStringList DataController::photosOfProject() const { return {}; }
void DataController::adoptSavedStrips() {}
bool DataController::clearAnnotations(const QStringList &) { return false; }
bool DataController::undoClearAnnotations() { return false; }
void DataController::forgetPhotos(const QStringList &, const QStringList &) {}
void DataController::ensureProjectOfPack(const QString &packId)
{
    ProjectStore::Packs packs;
    packs.title = [](const QString &id) { return id; };
    packs.classNames = [](const QString &) { return QMap<int, QString>(); };
    QString error;
    if (!ProjectStore::openProjectOfPack(sqlManager->database(), packs, packId, &error))
        qWarning() << error;
}
void DataController::findTightBox(const QString &, qreal, qreal, qreal, qreal, int) {}
QVariantMap DataController::unusedModelClasses(const QString &) { return {}; }
bool DataController::deleteUnusedModelClasses(const QString &) { return false; }
QVariantMap DataController::projectLabels(const QString &, const QVariantMap &labels) const { return labels; }
QVariantList DataController::projectModels(const QString &) { return {}; }
bool DataController::setProjectModel(const QString &, const QString &, bool) { return false; }
int DataController::addClass(const QString &, const QString &) { return -1; }
int DataController::addClassToPack(const QString &, const QString &) { return -1; }
QVariantList DataController::projectClasses(const QString &) { return {}; }
QString DataController::renameProjectClass(const QString &, int, const QString &) { return {}; }
bool DataController::deleteProjectClass(const QString &, int, int) { return false; }
QString DataController::photoPackIdByHash(const QString &hash) const
{
    // The photo with a class of a person is one of the built-in pack, not of another
    if (hash.contains(QStringLiteral("ownclass")))
        return QString();
    if (hash.contains(QStringLiteral("other")))
        return QStringLiteral("other-pack");
    return QStringLiteral("test-pack");
}
void DataController::setUploadEncodingForHash(const QString &hash, const PhotoUploadEncoding &encoding)
{
    if (!hash.isEmpty())
        m_uploadEncodingByHash.insert(hash, encoding);
}
void DataController::clearAllUploadEncodings() { m_uploadEncodingByHash.clear(); }
DataController::PhotoUploadEncoding DataController::uploadEncodingForHash(const QString &hash) const
{
    const auto it = m_uploadEncodingByHash.constFind(hash);
    if (it != m_uploadEncodingByHash.cend())
        return it.value();
    PhotoUploadEncoding enc;
    enc.imageWidth = settings.imageWidth;
    enc.imageHeight = settings.imageHeight;
    enc.imageQuality = settings.imageQuality;
    return enc;
}
void DataController::updateSettings(const Settings &s) { settings = s; }
void DataController::exportAnnotations(const QString &) {}

namespace {
int g_recognizeInBackgroundCalls = 0;
QString g_pendingRecognizePath;
QString g_pendingRecognizeHash;
}

int stubRecognizeInBackgroundCalls()
{
    return g_recognizeInBackgroundCalls;
}

void stubResetRecognizeInBackgroundCalls()
{
    g_recognizeInBackgroundCalls = 0;
    g_pendingRecognizePath.clear();
    g_pendingRecognizeHash.clear();
}

void DataController::rememberPathHash(const QString &path, const QString &hash) const
{
    if (path.isEmpty() || hash.isEmpty())
        return;
    m_pathToHash.insert(path, hash);
}

void DataController::recognizeInBackground(const QString &imagePath, const QString &fileHash,
                                           const QImage &)
{
    ++g_recognizeInBackgroundCalls;
    g_pendingRecognizePath = imagePath;
    g_pendingRecognizeHash = fileHash;
    rememberPathHash(imagePath, fileHash);
}

void DataController::finishRecognition(const QString &imagePath)
{
    lastRecognizedPath = imagePath;
    emit predictionsComputed();
}

void DataController::failRecognition(const QString &imagePath, const QString &message)
{
    lastRecognizedPath = imagePath;
    emit recognitionUnavailable(message);
}

bool DataController::lastRecognitionWasFor(const QString &imagePath) const
{
    return !lastRecognizedPath.isEmpty() && lastRecognizedPath == imagePath;
}

// Completes a pending recognizeInBackground the same way production does: always write the
// Annotations row (including empty), even when the photo is no longer in openedImages.
bool stubFinishPendingRecognition(DataController &data, const QList<QVariantMap> &predictions)
{
    if (g_pendingRecognizePath.isEmpty() || g_pendingRecognizeHash.isEmpty())
        return false;
    const QString path = g_pendingRecognizePath;
    const QString hash = g_pendingRecognizeHash;
    g_pendingRecognizePath.clear();
    g_pendingRecognizeHash.clear();
    data.setImagesPredictionsByFileNameHash(hash, predictions);
    QVariantList list;
    for (const QVariantMap &prediction : predictions)
        list.append(prediction);
    data.insertOrUpdatePrediction(path, list);
    return true;
}

std::optional<QList<QVariantMap>> DataController::getPredictions(int fileId, QSize *vocSize)
{
    if (!sqlManager)
        return std::nullopt;
    const QByteArray dbPredictions = sqlManager->getPredictionsByFileId(fileId);
    if (dbPredictions.isEmpty())
        return std::nullopt;
    QDomDocument xmlDoc;
    if (!xmlDoc.setContent(dbPredictions))
        return QList<QVariantMap>{};
    if (vocSize) {
        const QDomElement sizeEl = xmlDoc.documentElement().firstChildElement(QStringLiteral("size"));
        *vocSize = QSize(sizeEl.firstChildElement(QStringLiteral("width")).text().toInt(),
                         sizeEl.firstChildElement(QStringLiteral("height")).text().toInt());
    }
    QList<QVariantMap> predictions;
    QDomNodeList objects = xmlDoc.elementsByTagName(QStringLiteral("object"));
    for (int i = 0; i < objects.size(); ++i) {
        const QDomElement obj = objects.at(i).toElement();
        const QDomElement box = obj.firstChildElement(QStringLiteral("bndbox"));
        QVariantMap p;
        p.insert(QStringLiteral("class"), obj.firstChildElement(QStringLiteral("name")).text().toInt());
        p.insert(QStringLiteral("xmin"), box.firstChildElement(QStringLiteral("xmin")).text().toInt());
        p.insert(QStringLiteral("ymin"), box.firstChildElement(QStringLiteral("ymin")).text().toInt());
        p.insert(QStringLiteral("xmax"), box.firstChildElement(QStringLiteral("xmax")).text().toInt());
        p.insert(QStringLiteral("ymax"), box.firstChildElement(QStringLiteral("ymax")).text().toInt());
        predictions.append(p);
    }
    return predictions;
}

bool DataController::processImageByPath(const QString &imagePath, bool recognizeIfMissing)
{
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    const QImage hashImage(localPath);
    if (hashImage.isNull())
        return false;
    // Deterministic hash from path so tests do not depend on pixel codecs.
    const QString fileHash = QString::fromUtf8(
        QCryptographicHash::hash(localPath.toUtf8(), QCryptographicHash::Sha1).toHex());
    const QImage image = hashImage;
    auto optFileId = addOpenedImage(imagePath, image.width(), image.height(), fileHash);
    if (!optFileId)
        return false;
    QSize vocSize;
    auto optPredictions = getPredictions(optFileId.value(), &vocSize);
    if (optPredictions) {
        setImagesPredictionsByFileNameHash(fileHash, optPredictions.value());
    } else if (recognizeIfMissing) {
        recognizeInBackground(imagePath, fileHash, image);
    } else {
        setImagesPredictionsByFileNameHash(fileHash, {});
    }
    return true;
}

QString DataController::photoPackId(const QString &) const { return {}; }
QVariantMap DataController::classNamesForPhoto(const QString &, const QString &) const { return {}; }
void DataController::processFirstImage(const QString &, bool) {}
void DataController::importXmlAnnotations(const QString &) {}
void DataController::processAndSaveImages(const QVariant &, bool) {}
void DataController::serviceRewriteHashes(const QString &, const QString) {}
QString DataController::saveCopyOfImageFromQml(const QString &path) { return path; }
void DataController::batchInsertOrUpdateObjects(const QList<ObjectInfo> &) {}
QString DataController::getFolderAndFileName(const QString &fullPath) const { return fullPath; }
QString DataController::getResizedImagesDirectory(bool, QSize) const { return {}; }

QVariantMap PackManager::packInfo(const QString &id) const
{
    return QVariantMap{{QStringLiteral("id"), id}, {QStringLiteral("name"), id}};
}

QStringList PackManager::packIds() const
{
    return {};
}

void ImageData::setOriginalName(const QString &) {}

bool DataController::projectHasModel() const
{
    return true;
}

QStringList DataController::recognisingModels() const
{
    return {};
}

bool DataController::isCloudModel(const QString &) const
{
    return false;
}

bool DataController::setModelTicked(int, const QString &, bool)
{
    return false;
}

bool DataController::setAllModelsTicked(int, bool)
{
    return false;
}

void DataController::ensurePhotoOpened(const QString &)
{
}

QString DataController::thumbnailIfMade(const QString &) const
{
    return {};
}

QSet<QString> changedFilesForTest;
bool DataController::fileStillHasHash(const QString &, const QString &hash)
{
    return !changedFilesForTest.contains(hash);
}

void DataController::readHashesInBackground(const QStringList &)
{
}

QString DataController::hashOfPhoto(const QString &imagePath)
{
    return getImageHashByPath(imagePath);
}

QVariantList DataController::photoFilterCounts() const
{
    return {};
}

QStringList DataController::photosOfFilter(int) const
{
    return {};
}

QVariantList DataController::photoDays(int) const
{
    return {};
}

QVariantList DataController::photosOfDay(int, const QString &, int, int) const
{
    return {};
}

bool DataController::isModelOfProject(const QString &) const
{
    return false;
}

QString DataController::copyPhotoToProject(const QString &, int)
{
    return {};
}

QStringList DataController::otherProjectsUsing(const QString &)
{
    return {};
}

void DataController::useProjectModel() {}

bool DataController::isProjectOfPack(int, const QString &) const
{
    return false;
}

bool DataController::addModelToProject(const QString &)
{
    return false;
}

QVariantMap DataController::projectDetails(int) const
{
    return {};
}

QString DataController::saveProject(int, const QString &, const QString &)
{
    return {};
}

bool DataController::setModelOfProject(int, const QString &, bool)
{
    return false;
}

QVariantList DataController::projectsToKeepBoxes(int) const
{
    return {};
}

bool DataController::deleteProject(int, int)
{
    return false;
}

bool DataController::openProject(int)
{
    return false;
}


int DataController::currentProject() const
{
    return 0;
}

QString DataController::currentProjectName() const
{
    return {};
}

QVariantList DataController::ownProjects() const
{
    return {};
}

int DataController::createProject(const QString &, const QString &, const QString &)
{
    return 0;
}
