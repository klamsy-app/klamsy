// Copyright (C) 2021 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR BSD-3-Clause

#include <QJsonDocument>
#include <QJsonArray>
#include <QDebug>
#include <algorithm>
#include <QThreadPool>
#include <QSettings>
#include <QPointer>
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>
#include <QUuid>

#include "dataobject.h"
#include "classname.h"
#include "detectionmerge.h"
#include "fileutils.h"
#include "javanativeutils.h"
#include "onnxdetector.h"
#include "cloudrecognizer.h"
#include "annotationexport.h"
#include "tightbox.h"
#include "uploaddestination.h"
#include "brand.h"

#include <QImageIOHandler>
#include <QImageReader>

namespace {

QSize vocImageSize(const QDomDocument &xmlDoc)
{
    const QDomElement sizeElem = xmlDoc.documentElement().firstChildElement(QStringLiteral("size"));
    if (sizeElem.isNull())
        return {};
    return QSize(sizeElem.firstChildElement(QStringLiteral("width")).text().toInt(),
                 sizeElem.firstChildElement(QStringLiteral("height")).text().toInt());
}

// Map prediction centers from stored (sideways) pixel coords to upright using the file's EXIF
// Orientation. Orientation=6 (Rotate90): stored W×H → upright H×W; (cx,cy,w,h) → (H-cy, cx, h, w).
void mapPredictionCentersStoredToUpright(QList<QVariantMap> *predictions, QSize storedSize,
                                         QImageIOHandler::Transformations transform)
{
    if (!predictions || !storedSize.isValid())
        return;
    const int storedW = storedSize.width();
    const int storedH = storedSize.height();
    for (QVariantMap &prediction : *predictions) {
        const double cx = prediction.value(QStringLiteral("x")).toDouble();
        const double cy = prediction.value(QStringLiteral("y")).toDouble();
        const double w = prediction.value(QStringLiteral("width")).toDouble();
        const double h = prediction.value(QStringLiteral("height")).toDouble();
        double nx = cx;
        double ny = cy;
        double nw = w;
        double nh = h;
        switch (transform) {
        case QImageIOHandler::TransformationRotate90:
            nx = storedH - cy;
            ny = cx;
            nw = h;
            nh = w;
            break;
        case QImageIOHandler::TransformationRotate270:
            nx = cy;
            ny = storedW - cx;
            nw = h;
            nh = w;
            break;
        case QImageIOHandler::TransformationRotate180:
            nx = storedW - cx;
            ny = storedH - cy;
            break;
        case QImageIOHandler::TransformationMirrorAndRotate90:
            nx = storedH - cy;
            ny = storedW - cx;
            nw = h;
            nh = w;
            break;
        case QImageIOHandler::TransformationFlipAndRotate90:
            nx = cy;
            ny = cx;
            nw = h;
            nh = w;
            break;
        case QImageIOHandler::TransformationMirror:
            nx = storedW - cx;
            break;
        case QImageIOHandler::TransformationFlip:
            ny = storedH - cy;
            break;
        case QImageIOHandler::TransformationNone:
        default:
            break;
        }
        prediction.insert(QStringLiteral("x"), nx);
        prediction.insert(QStringLiteral("y"), ny);
        prediction.insert(QStringLiteral("width"), nw);
        prediction.insert(QStringLiteral("height"), nh);
    }
}

// VOC <size> equal to the file's stored size and different from upright: boxes are in stored
// coords — map them to upright and return true so the caller can rewrite the annotation. VOC
// already upright, or matching neither size: leave boxes unchanged and return false.
bool reorientSidewaysAnnotationsIfNeeded(const QString &localPath, QSize vocSize,
                                         QList<QVariantMap> *predictions)
{
    if (!predictions || predictions->isEmpty() || !vocSize.isValid() || vocSize.isEmpty())
        return false;
    const QSize stored = UploadDestination::imageSizeStored(localPath);
    const QSize upright = UploadDestination::imageSizeUpright(localPath);
    if (!stored.isValid() || !upright.isValid() || stored == upright)
        return false;
    if (vocSize == upright || vocSize != stored)
        return false;
    QImageReader reader(localPath);
    reader.setAutoTransform(true);
    const auto transform = reader.transformation();
    if (transform == QImageIOHandler::TransformationNone)
        return false;
    mapPredictionCentersStoredToUpright(predictions, stored, transform);
    return true;
}

} // namespace

static QList<QVariantMap> transformPredictionsToResizedSize(const QList<QVariantMap> &originalPredictions, int originalWidth, int originalHeight, int resizedWidth, int resizedHeight) {
    QList<QVariantMap> resizedPredictions;

    // Calculate the scale factors for width and height
    double scaleX = static_cast<double>(resizedWidth) / originalWidth;
    double scaleY = static_cast<double>(resizedHeight) / originalHeight;
    qDebug() << "resizedWidth | resizedHeight" << resizedWidth<< "|" << resizedHeight;
    qDebug() << "originalWidth | originalHeight" << originalWidth<< "|" << originalHeight;
    qDebug() << "scalex | scaley" << scaleX<< "|" << scaleY;
    for (const QVariantMap &prediction : originalPredictions) {
        QVariantMap resizedPrediction;

        qDebug() << "prediction before resizing: " << prediction["x"].toDouble() << "x" <<  prediction["y"].toDouble() << "|" << prediction["width"].toDouble() <<  "x" << prediction["height"].toDouble();

        // Scale the coordinates and dimensions
        double x = prediction["x"].toDouble() * scaleX;
        double y = prediction["y"].toDouble() * scaleY;
        double width = prediction["width"].toDouble() * scaleX;
        double height = prediction["height"].toDouble() * scaleY;

        // Update the prediction with scaled values
        resizedPrediction["x"] = x;
        resizedPrediction["y"] = y;
        resizedPrediction["width"] = width;
        resizedPrediction["height"] = height;

        // Copy other values as they are (like class, confidence, etc.)
        foreach (const QString &key, prediction.keys()) {
            if (key != "x" && key != "y" && key != "width" && key != "height") {
                resizedPrediction[key] = prediction[key];
            }
        }
        qDebug() << "prediction after resizing: " << resizedPrediction["x"].toDouble() << "x" <<  resizedPrediction["y"].toDouble() << "|" << resizedPrediction["width"].toDouble() <<  "x" << resizedPrediction["height"].toDouble();

        resizedPredictions.append(resizedPrediction);
    }

    return resizedPredictions;
}

static QString generateHash(const QString& input)
{
    QByteArray data = input.toUtf8();
    return generateHash(data);
}

static QString generateHash(QByteArray& data) {
    // Log the first and last bytes of the data
    constexpr int loggedBytes = 10;
    QString dataStart = QString::fromUtf8(data.left(loggedBytes).toHex());
    QString dataEnd = QString::fromUtf8(data.right(loggedBytes).toHex());
    qDebug() << "Data start (first" << loggedBytes << "bytes):" << dataStart;
    qDebug() << "Data end (last" << loggedBytes << "bytes):" << dataEnd;

    // Generate MD5 hash
    QByteArray hash = QCryptographicHash::hash(data, QCryptographicHash::Md5);
    QString hashString = QString(hash.toHex());

    // Log the generated hash
    qDebug() << "Generated MD5 hash:" << hashString;

    return hashString;
}

// Usage example
// QList<QVariantMap> originalPredictions = ...; // Get this from your data source
// int originalWidth = ...; // Original image width
// int originalHeight = ...; // Original image height
// int resizedWidth = ...; // Resized image width (from settings)
// int resizedHeight = ...; // Resized image height (from settings)

// QList<QVariantMap> resizedPredictions = transformPredictionsToResizedSize(originalPredictions, originalWidth, originalHeight, resizedWidth, resizedHeight);

DataController::DataController(QPointer<SqlDataManager> sqlManager_, QObject *parent)
    : sqlManager(sqlManager_), cloudApi(std::make_unique<GoogleCloud>()), QObject{parent}  // Initialized SqlDataManager
{
}

void DataController::setUploadEncodingForHash(const QString &hash, const PhotoUploadEncoding &encoding)
{
    if (hash.isEmpty())
        return;
    m_uploadEncodingByHash.insert(hash, encoding);
}

void DataController::clearAllUploadEncodings()
{
    m_uploadEncodingByHash.clear();
}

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

void DataController::updateSettings(const Settings &updatedSettings)
{
    qDebug() << "updateSettings in DataController " << updatedSettings.imageHeight;
    settings = updatedSettings;
}

void DataController::populateXmlDocOLD(QDomDocument &xmlDoc, const QString &hash, const QString &fileName) // TODO remove
{
    QDomElement root = xmlDoc.createElement("annotation");
    xmlDoc.appendChild(root);

    // Create the folder element and append it to the root
    QDomElement folder = xmlDoc.createElement("folder");
    folder.appendChild(xmlDoc.createTextNode(""));
    root.appendChild(folder);

    // Create the filename element and append it to the root
    QDomElement filename = xmlDoc.createElement("filename");
    qDebug()<< "fileName = " << fileName;
    filename.appendChild(xmlDoc.createTextNode(fileName));
    root.appendChild(filename);


    QString filePath = getImagePathHash(hash);
    QDomElement path = xmlDoc.createElement("path");
    path.appendChild(xmlDoc.createTextNode(filePath));
    root.appendChild(path);

    // Create the source element and append it to the root
    QDomElement source = xmlDoc.createElement("source");
    QDomElement database = xmlDoc.createElement("database");
    database.appendChild(xmlDoc.createTextNode("roboflow.ai"));
    source.appendChild(database);
    root.appendChild(source);

    // Get the width and height values from the image object
    ImageData imageData = getOpenedImageData(hash);
    int imageWidth = imageData.getWidth();
    int imageHeight = imageData.getHeight();

    {
        const QSize scaled = UploadDestination::annotationSizeAfterResize(
            QSize(imageWidth, imageHeight), QSize(settings.imageWidth, settings.imageHeight));
        imageWidth = scaled.width();
        imageHeight = scaled.height();
    }

    imageData.setFullSize(imageWidth,imageHeight);
    qDebug() << "iimageWidth= " << imageWidth;
    qDebug() << "imageHeight= " << imageHeight;

    // !This should not be reached normally, because width/height should be set in DataController::addOpenedImage
    // The image has not been clicked and in QML side it was not assigned to mainImage variable
    // in this case the setOpenedImagesProperties method has not been called
    if (imageWidth == 0 || imageHeight == 0) {
        // The image has not been clicked, so its dimensions are not set.
        // Load the image from the file path to get its dimensions.
        qDebug() << "Faulty logic: should not be reached[imageWidth == 0 || imageHeight == 0]";
        qDebug() << "iimageWidth == 0 or imageHeight == 0";
        const QImage image = UploadDestination::readImageUpright(FileUtils::localPathOf(filePath));
        if (!image.isNull()) {
            imageWidth = image.width();
            imageHeight = image.height();

            // Update the ImageData with the obtained width and height.
            ImageData imgData = getOpenedImageData(hash);
            imgData.setFullSize(imageWidth, imageHeight);
            setOpenedImagesProperties(filePath, imageWidth, imageHeight);
        } else {
            qDebug() << "Failed to load image for dimensions: " << filePath;
            // Handle the error appropriately - perhaps set a default size or skip further processing.
        }

        qDebug() << "new iimageWidth= " << imageWidth;
        qDebug() << "new imageHeight= " << imageHeight;
    }

    // Create the size element and append it to the root
    QDomElement size = xmlDoc.createElement("size");

    QDomElement width = xmlDoc.createElement("width");
    width.appendChild(xmlDoc.createTextNode(QString::number(imageWidth)));
    size.appendChild(width);

    QDomElement height = xmlDoc.createElement("height");
    height.appendChild(xmlDoc.createTextNode(QString::number(imageHeight)));
    size.appendChild(height);

    QDomElement depth = xmlDoc.createElement("depth");
    //depth.appendChild(xmlDoc.createTextNode(QString::number(image.depth())));
    depth.appendChild(xmlDoc.createTextNode("3"));
    size.appendChild(depth);

    root.appendChild(size);

    // Create the segmented element and append it to the root
    QDomElement segmented = xmlDoc.createElement("segmented");
    segmented.appendChild(xmlDoc.createTextNode("0"));
    root.appendChild(segmented);

    QList<QVariantMap> predictionsByHash = getImagesPredictionsByFileNameHash(hash);
    // childs for predictions
    foreach (QVariantMap prediction, predictionsByHash) {
        // Create an object element and append it to the root
        QDomElement object = xmlDoc.createElement("object");
        root.appendChild(object);

        // Create the name element and append it to the object
        QDomElement name = xmlDoc.createElement("name");
        name.appendChild(xmlDoc.createTextNode(prediction["class"].toString()));
        object.appendChild(name);

        // Create the pose element and append it to the object
        QDomElement pose = xmlDoc.createElement("pose");
        pose.appendChild(xmlDoc.createTextNode("Unspecified"));
        object.appendChild(pose);

        // Create the truncated element and append it to the object
        QDomElement truncated = xmlDoc.createElement("truncated");
        truncated.appendChild(xmlDoc.createTextNode("0"));
        object.appendChild(truncated);

        // Create the difficult element and append it to the object
        QDomElement difficult = xmlDoc.createElement("difficult");
        difficult.appendChild(xmlDoc.createTextNode("0"));
        object.appendChild(difficult);

        // Create the occluded element and append it to the object
        QDomElement occluded = xmlDoc.createElement("occluded");
        occluded.appendChild(xmlDoc.createTextNode("0"));
        object.appendChild(occluded);

        // Create the bndbox element and append it to the object
        QDomElement bndbox = xmlDoc.createElement("bndbox");
        object.appendChild(bndbox);


        // Create the xmin element and append it to the bndbox
        QDomElement xmin = xmlDoc.createElement("xmin");
        double xminNum = prediction["x"].toDouble() - prediction["width"].toDouble() / 2;
        if (xminNum < 1.0) xminNum = 1.0; // Annotations in 0 position trancated because of border, so give 1 picsel to the small value < 1
        xmin.appendChild(xmlDoc.createTextNode(QString::number(xminNum)));
        bndbox.appendChild(xmin);

        // Create the xmax element and append it to the bndbox
        QDomElement xmax = xmlDoc.createElement("xmax");
        double xmaxNum = prediction["x"].toDouble() + prediction["width"].toDouble() / 2;
        if (xmaxNum < 1.0) xmaxNum = 1.0;
        xmax.appendChild(xmlDoc.createTextNode(QString::number(xmaxNum)));
        bndbox.appendChild(xmax);

        // Create the ymin element and append it to the bndbox
        QDomElement ymin = xmlDoc.createElement("ymin");
        double yminNum = prediction["y"].toDouble() - prediction["height"].toDouble() / 2;
        if (yminNum < 1.0) yminNum = 1.0;
        ymin.appendChild(xmlDoc.createTextNode(QString::number(yminNum)));
        bndbox.appendChild(ymin);

        // Create the ymax element and append it to the bndbox
        QDomElement ymax = xmlDoc.createElement("ymax");
        double ymaxNum = prediction["y"].toDouble() + prediction["height"].toDouble() / 2;
        if (ymaxNum < 1.0) ymaxNum = 1.0;
        ymax.appendChild(xmlDoc.createTextNode(QString::number(ymaxNum)));
        bndbox.appendChild(ymax);
    }
}

void DataController::keepBoxIds(const QString &hash)
{
    const QList<QVariantMap> stored = convertXmlToPredictions(getXmlDocByHash(hash));
    const auto sameBox = [](const QVariantMap &one, const QVariantMap &other) {
        // Stored places are whole text, so compared to the part of a pixel the text keeps
        constexpr double closeEnough = 1.0;
        for (const char *side : {"x", "y", "width", "height"}) {
            if (std::abs(one.value(QLatin1String(side)).toDouble() - other.value(QLatin1String(side)).toDouble())
                > closeEnough)
                return false;
        }
        return one.value(QStringLiteral("class")).toString() == other.value(QStringLiteral("class")).toString();
    };
    QList<QVariantMap> boxes = getImagesPredictionsByFileNameHash(hash);
    QSet<QString> taken;
    for (const QVariantMap &box : std::as_const(boxes))
        taken.insert(box.value(QStringLiteral("boxId")).toString());
    for (QVariantMap &box : boxes) {
        if (!box.value(QStringLiteral("boxId")).toString().isEmpty())
            continue;
        QString id;
        // A box handed back without its id, unchanged, keeps the one it was stored with
        for (const QVariantMap &old : stored) {
            const QString oldId = old.value(QStringLiteral("boxId")).toString();
            if (!oldId.isEmpty() && !taken.contains(oldId) && sameBox(old, box)) {
                id = oldId;
                break;
            }
        }
        if (id.isEmpty())
            id = QUuid::createUuid().toString(QUuid::Id128);
        taken.insert(id);
        box.insert(QStringLiteral("boxId"), id);
    }
    setImagesPredictionsByFileNameHash(hash, boxes);
}

void DataController::populateXmlDoc(QDomDocument &xmlDoc, const QString &hash, const QString &fileName, const bool resized,
                                    const bool withBoxIds)
{
    QDomElement root = xmlDoc.createElement("annotation");
    xmlDoc.appendChild(root);

    // Create the folder element and append it to the root
    QDomElement folder = xmlDoc.createElement("folder");
    folder.appendChild(xmlDoc.createTextNode(""));
    root.appendChild(folder);

    // Create the filename element and append it to the root
    QDomElement filename = xmlDoc.createElement("filename");
    qDebug()<< "DataController::populateXmlDoc fileName = " << fileName;
    filename.appendChild(xmlDoc.createTextNode(fileName));
    root.appendChild(filename);


    QString originalFilePath = getImagePathHash(hash);
    QDomElement path = xmlDoc.createElement("path");
    path.appendChild(xmlDoc.createTextNode(originalFilePath));
    root.appendChild(path);

    // Create the source element and append it to the root
    QDomElement source = xmlDoc.createElement("source");
    QDomElement database = xmlDoc.createElement("database");
    database.appendChild(xmlDoc.createTextNode(QString::fromUtf8(Brand::databaseTag())));
    source.appendChild(database);
    root.appendChild(source);

    // Get the width and height values from the image object
    ImageData imageData = getOpenedImageData(hash);
    const int originalWidth = imageData.getWidth();
    int imageWidth = originalWidth;
    const int originalHeight = imageData.getHeight();
    int imageHeight = originalHeight;

    if (resized) {
        const PhotoUploadEncoding enc = uploadEncodingForHash(hash);
        const QSize scaled = UploadDestination::annotationSizeAfterResize(
            QSize(imageWidth, imageHeight), QSize(enc.imageWidth, enc.imageHeight));
        imageWidth = scaled.width();
        imageHeight = scaled.height();
    }

    imageData.setFullSize(imageWidth,imageHeight);
    qDebug() << "iimageWidth= " << imageWidth;
    qDebug() << "imageHeight= " << imageHeight;

    // !This should not be reached normally, because width/height should be set in DataController::addOpenedImage
    // The image has not been clicked and in QML side it was not assigned to mainImage variable
    // in this case the setOpenedImagesProperties method has not been called
    if (imageWidth == 0 || imageHeight == 0) {
        // The image has not been clicked, so its dimensions are not set.
        // Load the image from the file path to get its dimensions.
        qDebug() << "Faulty logic: should not be reached[imageWidth == 0 || imageHeight == 0]";
        qDebug() << "iimageWidth == 0 or imageHeight == 0";
        const QImage image = UploadDestination::readImageUpright(FileUtils::localPathOf(originalFilePath));
        if (!image.isNull()) {
            imageWidth = image.width();
            imageHeight = image.height();

            // Update the ImageData with the obtained width and height.
            ImageData imgData = getOpenedImageData(hash);
            imgData.setFullSize(imageWidth, imageHeight);
            setOpenedImagesProperties(originalFilePath, imageWidth, imageHeight);
        } else {
            qDebug() << "Failed to load image for dimensions: " << originalFilePath;
            // Handle the error appropriately - perhaps set a default size or skip further processing.
        }

        qDebug() << "new iimageWidth= " << imageWidth;
        qDebug() << "new imageHeight= " << imageHeight;
    }

    // Create the size element and append it to the root
    QDomElement size = xmlDoc.createElement("size");

    QDomElement width = xmlDoc.createElement("width");
    width.appendChild(xmlDoc.createTextNode(QString::number(imageWidth)));
    size.appendChild(width);

    QDomElement height = xmlDoc.createElement("height");
    height.appendChild(xmlDoc.createTextNode(QString::number(imageHeight)));
    size.appendChild(height);

    QDomElement depth = xmlDoc.createElement("depth");
    //depth.appendChild(xmlDoc.createTextNode(QString::number(image.depth())));
    depth.appendChild(xmlDoc.createTextNode("3"));
    size.appendChild(depth);

    root.appendChild(size);

    // Create the segmented element and append it to the root
    QDomElement segmented = xmlDoc.createElement("segmented");
    segmented.appendChild(xmlDoc.createTextNode("0"));
    root.appendChild(segmented);

    QList<QVariantMap> predictionsByHash = getImagesPredictionsByFileNameHash(hash);
    if (resized) {
        predictionsByHash = transformPredictionsToResizedSize(predictionsByHash, originalWidth, originalHeight, imageWidth, imageHeight);
    }

    // childs for predictions
    foreach (QVariantMap prediction, predictionsByHash) {
       // Create an object element and append it to the root
        QDomElement object = xmlDoc.createElement("object");
        root.appendChild(object);

        // Create the name element and append it to the object
        QDomElement name = xmlDoc.createElement("name");
        name.appendChild(xmlDoc.createTextNode(prediction["class"].toString()));
        object.appendChild(name);

        // Create the pose element and append it to the object
        QDomElement pose = xmlDoc.createElement("pose");
        pose.appendChild(xmlDoc.createTextNode("Unspecified"));
        object.appendChild(pose);

        // Create the truncated element and append it to the object
        QDomElement truncated = xmlDoc.createElement("truncated");
        truncated.appendChild(xmlDoc.createTextNode("0"));
        object.appendChild(truncated);

        // Create the difficult element and append it to the object
        QDomElement difficult = xmlDoc.createElement("difficult");
        difficult.appendChild(xmlDoc.createTextNode("0"));
        object.appendChild(difficult);

        // Create the occluded element and append it to the object
        QDomElement occluded = xmlDoc.createElement("occluded");
        occluded.appendChild(xmlDoc.createTextNode("0"));
        object.appendChild(occluded);

        // The model's confidence, so a reopened photo shows what the model said (1 for boxes drawn
        // by the user). Not part of Pascal VOC; VOC readers skip unknown elements.
        constexpr int confidenceDecimals = 4;
        QDomElement confidence = xmlDoc.createElement("confidence");
        confidence.appendChild(xmlDoc.createTextNode(QString::number(prediction["confidence"].toDouble(), 'f', confidenceDecimals)));
        object.appendChild(confidence);

        // The model that found the box; a box a person drew or changed has none
        const QString source = prediction.value(DetectionMerge::sourceKey).toString();
        if (!source.isEmpty()) {
            QDomElement found = xmlDoc.createElement(DetectionMerge::sourceKey);
            found.appendChild(xmlDoc.createTextNode(source));
            object.appendChild(found);
        }

        const QString boxId = prediction.value(QStringLiteral("boxId")).toString();
        if (withBoxIds && !boxId.isEmpty()) {
            QDomElement id = xmlDoc.createElement("id");
            id.appendChild(xmlDoc.createTextNode(boxId));
            object.appendChild(id);
        }

        // Create the bndbox element and append it to the object
        QDomElement bndbox = xmlDoc.createElement("bndbox");
        object.appendChild(bndbox);


        // Create the xmin element and append it to the bndbox
        QDomElement xmin = xmlDoc.createElement("xmin");
        double xminNum = prediction["x"].toDouble() - prediction["width"].toDouble() / 2;
        if (xminNum < 1.0) xminNum = 1.0; // Annotations in 0 position trancated because of border, so give 1 picsel to the small value < 1
        xmin.appendChild(xmlDoc.createTextNode(QString::number(xminNum)));
        bndbox.appendChild(xmin);

        // Create the xmax element and append it to the bndbox
        QDomElement xmax = xmlDoc.createElement("xmax");
        double xmaxNum = prediction["x"].toDouble() + prediction["width"].toDouble() / 2;
        if (xmaxNum < 1.0) xmaxNum = 1.0;
        xmax.appendChild(xmlDoc.createTextNode(QString::number(xmaxNum)));
        bndbox.appendChild(xmax);

        // Create the ymin element and append it to the bndbox
        QDomElement ymin = xmlDoc.createElement("ymin");
        double yminNum = prediction["y"].toDouble() - prediction["height"].toDouble() / 2;
        if (yminNum < 1.0) yminNum = 1.0;
        ymin.appendChild(xmlDoc.createTextNode(QString::number(yminNum)));
        bndbox.appendChild(ymin);

        // Create the ymax element and append it to the bndbox
        QDomElement ymax = xmlDoc.createElement("ymax");
        double ymaxNum = prediction["y"].toDouble() + prediction["height"].toDouble() / 2;
        if (ymaxNum < 1.0) ymaxNum = 1.0;
        ymax.appendChild(xmlDoc.createTextNode(QString::number(ymaxNum)));
        bndbox.appendChild(ymax);
    }
}

void DataController::importXmlAnnotations(const QString& annotationsPath) {
    // Logic to import XML annotations
    qDebug() << "Importing XML annotations...";
    // Add your implementation here
}

void DataController::serviceRewriteHashes(const QString &imagePath, const QString newName)
{
    // There is an issue - previously files have been saved with 640x640 extention.
    // When another settings have been set, e.g. 1280x1280 - those files have not been
    // treated as already annotated rather then new ones.
    // This method:
    // Opens the original file, calculates its hash, if it is NOT in the database,
    // gets 640x640 version of this file, that is supposed to be in the database
    // gets its predictions, transforms them to original file size and saves a new set of
    // records for original file. 640x640 versions will still be present in the database, but
    // it is not crusial now. Later I will change process of processing to resolution agnostic - only original file's
    // hash will be unique Id of the file. Old records will be dropped from DB later.
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    const QImage image = UploadDestination::readImageUpright(localPath);
    if (image.isNull()) {
        qDebug() << "Failed to load image:" << imagePath;
        return;
    }

    // Save the image to a buffer
    QByteArray byteArray;
    QBuffer buffer(&byteArray);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "JPG", -1)) {
        qDebug() << "Failed to save image to buffer";
        return;
    }

    // Generate hash for filename
    QString fileHash = generateHash(byteArray);

    auto result = sqlManager->isFilesContainsFile(fileHash);
    bool exists = result.first;
    if (exists) {
        qDebug() << "SERVICE !!!!!!!!!!!! addOpenedImage: file in the database, file hash (key):" << fileHash;
    } else {

        auto newFileHash = getImageHashByPath(newName);

        qDebug() << "newFileHash = " << newFileHash;

        auto result = sqlManager->isFilesContainsFile(newFileHash);
        bool exists = result.first;
        int newFileId = result.second; // -1 if not exists
        if (!exists) {
            qDebug() << "SERVICE !!!!!!!!!!!! newFileHash - there is no file " << newFileHash;
        } else {
            QByteArray dbPredictions = sqlManager->getPredictionsByFileId(newFileId);

            // Update the imagesPredictions map if predictions are found in the database
            if (!dbPredictions.isEmpty()) {
                QDomDocument xmlDoc;
                if(!xmlDoc.setContent(dbPredictions)) {
                    qDebug() << "Failed to parse the XML document.";
                    //return; // or handle the error appropriately
                }

                QList<QVariantMap> predictions = convertXmlToPredictions(xmlDoc);

                // trnsfpor, predictions

                setImagesPredictionsByFileNameHash(fileHash, predictions);

                QSharedPointer<ImageData> imageData = QSharedPointer<ImageData>::create();
                imageData->setPath(imagePath);
                imageData->setOriginalName(imagePath);
                imageData->setFullSize(image.width(), image.height());
                qDebug() << "2 = " << imageData->getHeight();
                sqlAddImage(fileHash, imageData);
                openedImages.insert(fileHash, imageData);

                qDebug() << "Adding file name to openedImagesProperties:" << imagePath;
                qDebug() << "hash:" << fileHash;

                QVariantList predictionList;
                for (const QVariantMap &prediction : predictions) {
                    predictionList.append(QVariant(prediction));
                }

                insertOrUpdatePrediction(imagePath, predictionList);
            }
        }
    }
}

QString DataController::cachedHashForLocalPath(const QString &localPath) const
{
    if (localPath.isEmpty())
        return QString();
    const QFileInfo info(localPath);
    if (!info.exists())
        return QString();
    const qint64 mtimeMs = info.lastModified().toMSecsSinceEpoch();
    const qint64 size = info.size();
    const auto it = m_hashByPathIdentity.constFind(localPath);
    if (it != m_hashByPathIdentity.cend() && it->mtimeMs == mtimeMs && it->size == size)
        return it->hash;
    if (!sqlManager)
        return QString();
    return sqlManager->cachedFileHashForPath(localPath, size, mtimeMs);
}

void DataController::rememberHashForLocalPath(const QString &localPath, const QString &hash) const
{
    if (localPath.isEmpty() || hash.isEmpty())
        return;
    const QFileInfo info(localPath);
    if (!info.exists())
        return;
    FileIdentityCacheEntry entry;
    entry.mtimeMs = info.lastModified().toMSecsSinceEpoch();
    entry.size = info.size();
    entry.hash = hash;
    m_hashByPathIdentity.insert(localPath, entry);
    if (sqlManager)
        sqlManager->storeFileHashForPath(localPath, entry.size, entry.mtimeMs, hash);
}

void DataController::rememberPathHash(const QString &path, const QString &hash) const
{
    if (path.isEmpty() || hash.isEmpty())
        return;
    m_pathToHash.insert(path, hash);
}

void DataController::ensurePhotoOpened(const QString &imagePath)
{
    const QString hash = getImageHashByPath(imagePath);
    if (hash.isEmpty() || !openedImages.contains(hash))
        processImageByPath(imagePath, false);
}

QString DataController::thumbnailIfMade(const QString &imagePath) const
{
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    const QFileInfo photo(localPath.isEmpty() ? imagePath : localPath);
    const QString path = getResizedImagesDirectory(true /*isForThumbnails*/) + QLatin1Char('/') + photo.baseName()
                         + QStringLiteral("_thumbnail.jpg");
    const QFileInfo thumbnail(path);
    return thumbnail.exists() && thumbnail.lastModified() >= photo.lastModified()
               ? QUrl::fromLocalFile(path).toString()
               : QString();
}

QString DataController::createThumbnail(const QString &originalFilePath) {
    // Load the original image upright (EXIF Orientation applied)
    auto path = QQmlFile::urlToLocalFileOrQrc(originalFilePath);
    QString thumbnailDirectory = getResizedImagesDirectory(true /*isForThumbnail*/);
    QDir().mkpath(thumbnailDirectory); // Creates the directory if it does not exist

    QFileInfo fileInfo(path.isEmpty() ? originalFilePath : path);
    QString thumbnailPath = thumbnailDirectory + "/" + fileInfo.baseName() + "_thumbnail.jpg";
    QFileInfo thumbInfo(thumbnailPath);
    // Reuse a thumb that is at least as new as the source so session restore fills the strip fast.
    if (thumbInfo.exists() && fileInfo.exists()
            && thumbInfo.lastModified() >= fileInfo.lastModified()) {
        return QUrl::fromLocalFile(thumbnailPath).toString();
    }

    const QImage originalImage = UploadDestination::readImageUpright(path);
    if (originalImage.isNull()) {
        qDebug() << "Failed to load original image for thumbnail creation:" << path;
        return QString();
    }

    constexpr int thumbnailSide = 100;
    const QSize thumbnailSize(thumbnailSide, thumbnailSide);

    // Create the thumbnail
    QImage thumbnail = originalImage.scaled(thumbnailSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    // Save the thumbnail image
    if (!thumbnail.save(thumbnailPath)) {
        qDebug() << "Failed to save thumbnail:" << thumbnailPath;
        return QString();
    }
    qDebug() << "!!!! thumbnail:" << thumbnailPath;
    QString fileUrl = QUrl::fromLocalFile(thumbnailPath).toString();
    qDebug() << "!!!! fileUrl:" << fileUrl;
    return fileUrl;
}


void DataController::processFirstImage(const QString &firstOpenedFile, bool recognizeIfMissing) {
    qDebug() << "processFirstImage = " << firstOpenedFile
             << "recognizeIfMissing =" << recognizeIfMissing;

    QElapsedTimer timer;
    timer.start(); // Start the timer

    // Use QtConcurrent::run to create the thumbnail in a separate thread
    QFutureWatcher<QString>* watcher = new QFutureWatcher<QString>(this);
    QFuture<QString> future = QtConcurrent::run([this, firstOpenedFile]() {
        return this->createThumbnail(firstOpenedFile);
    });
    // Connect the watcher's finished signal to handle the completion of the thumbnail creation
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, firstOpenedFile]() {
        // Get the result of the thumbnail creation
        QString thumbnailPath = watcher->result();

        // Emit the signal with the appropriate parameters based on the success of the operations
        emit theFirstFileSaved(firstOpenedFile, thumbnailPath);

        qDebug() << "Thumbnail creation completed for " << firstOpenedFile << " with path " << thumbnailPath;
        watcher->deleteLater(); // Clean up the watcher
    });

    // Set the future for the watcher to monitor
    watcher->setFuture(future);

    if (settings.serviceMode) {
        // Additional logic for service mode, if needed
    }

    qDebug() << "createThumbnail took" << timer.elapsed() << "milliseconds";

    timer.restart(); // Restart the timer for the next operation

    // Start processing the image by path synchronously (for now)
    if (!processImageByPath(firstOpenedFile, recognizeIfMissing)) {
        emit theFirstFileSaved(QString(), QString());
    }

    qDebug() << "processImageByPath took" << timer.elapsed() << "milliseconds";
}
/*
void DataController::processFirstImage(const QString &firstOpenedFile) {
    qDebug() << "processFirstImage = " << firstOpenedFile;

    QElapsedTimer timer;
    timer.start(); // Start the timer

    bool ok = processImageByPath(firstOpenedFile);
    qDebug() << "processImageByPath took" << timer.elapsed() << "milliseconds";

    timer.restart(); // Restart the timer for the next operation

    const QString thumbnailPath = createThumbnail(firstOpenedFile);
    qDebug() << "createThumbnail took" << timer.elapsed() << "milliseconds";

    if (!ok) {
        emit theFirstFileSaved(QString(), QString());
    } else {
        emit theFirstFileSaved(firstOpenedFile, thumbnailPath);
    }

    qDebug() << "processFirstImage ok = " << ok;

    if (settings.serviceMode) {
        //serviceRewriteHashes(firstOpenedFile, newName.value());
    }
}*/


static std::optional<QString> getFileHash(const QImage& image)
{
    // Save the image to a buffer
    QByteArray byteArray;
    QBuffer buffer(&byteArray);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "JPG", -1/*imageQuality*/)) {
        qDebug() << "Failed to save image to buffer";
        return std::nullopt;
    }

    // Generate hash for filename
    return generateHash(byteArray);
}

// FileHash stays tied to the untransformed decode so existing DB hashes still match.
// Decodes, re-encodes as JPEG and hashes; call it on a worker.
static std::atomic_int photoFilesHashed = 0;

int DataController::photoFilesReadForHash()
{
    return photoFilesHashed;
}

static QString hashOfLocalFile(const QString &localPath)
{
    ++photoFilesHashed;
    const QImage hashImage(localPath);
    if (hashImage.isNull())
        return QString();
    const auto optHash = getFileHash(hashImage);
    return optHash ? optHash.value() : QString();
}

std::optional<QList<QVariantMap>> DataController::getPredictions(int fileId, QSize *vocSize)
{
    QByteArray dbPredictions = sqlManager->getPredictionsByFileId(fileId);

    // Update the imagesPredictions map if predictions are found in the database
    if (!dbPredictions.isEmpty()) {
        QDomDocument xmlDoc;
        if(!xmlDoc.setContent(dbPredictions)) {
            qDebug() << "Failed to parse the XML document.";
            //return; // or handle the error appropriately
        }

        if (vocSize)
            *vocSize = vocImageSize(xmlDoc);
        QList<QVariantMap> predictions = convertXmlToPredictions(xmlDoc);
        return predictions;
    }
    return std::nullopt;
}

void DataController::ensurePredictionsLoaded(const QString &hash)
{
    if (!getImagesPredictionsByFileNameHash(hash).isEmpty())
        return;
    if (!sqlManager)
        return;
    const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
    if (!exists)
        return;
    QSize vocSize;
    const auto fromDb = getPredictions(fileId, &vocSize);
    if (!fromDb)
        return;
    QList<QVariantMap> predictions = *fromDb;
    const QString imagePath = getImagePathHash(hash);
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    if (!localPath.isEmpty()
        && reorientSidewaysAnnotationsIfNeeded(localPath, vocSize, &predictions)) {
        QVariantList predictionList;
        for (const QVariantMap &prediction : predictions)
            predictionList.append(prediction);
        insertOrUpdatePrediction(imagePath, predictionList);
    } else {
        setImagesPredictionsByFileNameHash(hash, predictions);
    }
}

bool DataController::processImageByPath(const QString& imagePath, bool recognizeIfMissing)
{
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    qDebug() << "DataController::processImage: " << imagePath
             << "recognizeIfMissing =" << recognizeIfMissing;

    QElapsedTimer hashTimer;
    hashTimer.start();
    QString fileHash = cachedHashForLocalPath(localPath);
    if (fileHash.isEmpty()) {
        QFuture<QString> hashFuture = QtConcurrent::run(hashOfLocalFile, localPath);
        fileHash = hashFuture.result();
        if (fileHash.isEmpty()) {
            qDebug() << "cannot process an image: " << imagePath;
            return false;
        }
        rememberHashForLocalPath(localPath, fileHash);
        qDebug() << "Capture: hash compute +" << hashTimer.elapsed() << "ms for" << localPath;
    } else {
        qDebug() << "Capture: hash cache hit +" << hashTimer.elapsed() << "ms for" << localPath;
    }

    // Upright size from the file header only; pixels are decoded on a worker when detection runs.
    const QSize uprightSize = UploadDestination::imageSizeUpright(localPath);
    return openHashedImage(imagePath, localPath, fileHash, uprightSize, recognizeIfMissing,
                           false /*queueRecognition*/);
}

bool DataController::openHashedImage(const QString &imagePath, const QString &localPath,
                                     const QString &fileHash, const QSize &uprightSize,
                                     bool recognizeIfMissing, bool queueRecognition)
{
    rememberPathHash(imagePath, fileHash);

    if (!uprightSize.isValid()) {
        qDebug() << "getFileHash: Failed to read upright image size:" << imagePath;
        return false;
    }

    auto optFileId = addOpenedImage(imagePath, uprightSize.width(), uprightSize.height(), fileHash);
    if (!optFileId) {
        return false;
    }

    QSize vocSize;
    auto optPredictions = getPredictions(optFileId.value(), &vocSize);
    if (optPredictions) {
        QList<QVariantMap> predictions = optPredictions.value();
        // Session restore must not rewrite Annotations just to reorient; keep the DB row as-is
        // unless this open is allowed to detect (new photo / explicit detect).
        if (recognizeIfMissing
            && reorientSidewaysAnnotationsIfNeeded(localPath, vocSize, &predictions)) {
            QVariantList predictionList;
            for (const QVariantMap &prediction : predictions)
                predictionList.append(prediction);
            insertOrUpdatePrediction(imagePath, predictionList);
        } else {
            setImagesPredictionsByFileNameHash(fileHash, predictions);
        }
    } else if (recognizeIfMissing) {
        if (queueRecognition) {
            recognizeQueue.enqueue({imagePath, fileHash});
            recognizeNextQueued();
        } else {
            recognizeInBackground(imagePath, fileHash, QImage());
        }
    } else {
        // Restore with no Annotations row: show zero boxes; do not create a row or run detect.
        setImagesPredictionsByFileNameHash(fileHash, {});
    }

    return true;
}

void DataController::finishRecognition(const QString &imagePath)
{
    lastRecognizedPath = imagePath;
    emit predictionsComputed();
    if (!queuedRecognitionPath.isEmpty() && imagePath == queuedRecognitionPath) {
        queuedRecognitionPath.clear();
        QTimer::singleShot(0, this, &DataController::recognizeNextQueued);
    }
}

void DataController::failRecognition(const QString &imagePath, const QString &message)
{
    lastRecognizedPath = imagePath;
    emit recognitionUnavailable(message);
    if (!queuedRecognitionPath.isEmpty() && imagePath == queuedRecognitionPath) {
        queuedRecognitionPath.clear();
        QTimer::singleShot(0, this, &DataController::recognizeNextQueued);
    }
}

void DataController::recognizeNextQueued()
{
    while (queuedRecognitionPath.isEmpty() && !recognizeQueue.isEmpty()) {
        const QueuedRecognition next = recognizeQueue.dequeue();
        // Removed from the strip, already has boxes, or is being recognised: nothing to do
        if (!openedImages.contains(next.fileHash) || imagesPredictions.contains(next.fileHash)
            || recognitionsInFlight.contains(next.fileHash))
            continue;
        queuedRecognitionPath = next.imagePath;
        recognizeInBackground(next.imagePath, next.fileHash, QImage());
    }
}

bool DataController::lastRecognitionWasFor(const QString &imagePath) const
{
    if (lastRecognizedPath.isEmpty() || imagePath.isEmpty())
        return false;
    return FileUtils::localPathOf(lastRecognizedPath) == FileUtils::localPathOf(imagePath);
}

void DataController::recognizeInBackground(const QString &imagePath, const QString &fileHash, const QImage &image)
{
    // Recognise on a worker thread so the photo is shown at once; the boxes are drawn when
    // predictionsComputed() arrives. The active pack decides where: on the device, or for a
    // cloud pack on its server.
    // One run per photo: a second request while it runs would only repeat the same boxes
    if (recognitionsInFlight.contains(fileHash)) {
        qDebug() << "Capture: infer already running for" << imagePath;
        return;
    }
    qDebug() << "Capture: infer start for" << imagePath;
    const QString packId = activePackId();
    const std::optional<int> project = sqlManager->project();
    // Only the models a project has ticked label its photos, whichever pack is in use; a project
    // without any is labelled by hand
    const QStringList ticked = recognisingModels();
    if (ticked.isEmpty()) {
        finishRecognition(imagePath);
        return;
    }
    const bool runActive = ticked.contains(packId);
    const std::optional<ModelPack> pack = packManager ? packManager->pack(packId) : std::nullopt;
    const bool cloud = runActive && pack && pack->cloud;
    const QString activeName = pack && !pack->name.isEmpty() ? pack->name : packId;
    if (cloud && !packManager->cloudAllowed(packId)) {
        failRecognition(imagePath, tr("\"%1\" recognises on %2. Allow sending photos there in Settings → Models and classes.")
                                       .arg(pack->name.isEmpty() ? packId : pack->name, pack->cloud->host()));
        return;
    }
    const QString apiKey = cloud ? packManager->apiKey(packId) : QString();
    // A photo the server already found nothing on is not sent again this session, unless the pack
    // (generation) or the key changed since
    const quint64 generation = OnnxDetector::packGeneration();
    const QString cloudKey = fileHash + QLatin1Char('|') + packId + QLatin1Char('|') + QString::number(generation)
                             + QLatin1Char('|') + QString::number(qHash(apiKey));
    if (cloud && cloudFoundNothing.contains(cloudKey)) {
        finishRecognition(imagePath);
        return;
    }
    qDebug() << (cloud ? "recognising on" : "trying local inference...") << (cloud ? pack->cloud->host() : QString());

    struct Result {
        QList<QVariantMap> predictions;
        OnnxDetector::RunInfo info;
        QHash<int, QString> classNames; // cloud packs: names the server gave
        bool dropped = false;           // cloud packs: withdrawn before it was sent
        QList<std::pair<QString, QList<QVariantMap>>> others {}; // pack id and boxes of the other models
        QStringList failed {};          // why other models did not run
        QStringList failedModels {};    // and which
    };
    // A photo given without pixels is decoded upright on the worker, so the screen never waits
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    auto uprightImage = [image, localPath]() {
        return image.isNull() ? UploadDestination::readImageUpright(localPath) : image;
    };
    const QString unreadable = tr("Could not read this photo");
    recognitionsInFlight.insert(fileHash);
    auto *watcher = new QFutureWatcher<Result>(this);
    connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, imagePath, fileHash, image, packId, project, cloud, cloudKey, activeName]() {
        watcher->deleteLater();
        recognitionsInFlight.remove(fileHash);
        const Result result = watcher->result();
        // Found for the project that was open then
        if (project != sqlManager->project()) {
            finishRecognition(imagePath);
            return;
        }
        // The result is saved as the active pack's, so it must come from that pack's model, not
        // from one that was switched away from or replaced while it ran
        if (result.info.generation != OnnxDetector::packGeneration()) {
            qDebug() << "Inference used a model pack that has been switched since, running it again:" << imagePath;
            if (openedImages.contains(fileHash))
                recognizeInBackground(imagePath, fileHash, image);
            else
                finishRecognition(imagePath);
            return;
        }
        if (result.dropped) { // withdrawn before it was sent
            finishRecognition(imagePath);
            return;
        }
        if (packManager && !result.classNames.isEmpty())
            packManager->rememberClassNames(packId, result.classNames);
        QList<QVariantMap> predictions = inProjectClasses(packId, packId, result.predictions);
        for (const auto &[otherId, boxes] : result.others)
            predictions += inProjectClasses(packId, otherId, boxes);
        // Boxes drawn while the models ran stay
        const QList<QVariantMap> drawn = personsBoxes(fileHash);
        if (!result.others.isEmpty() || !drawn.isEmpty())
            predictions = DetectionMerge::merged(predictions + drawn);
        const bool othersFound = std::any_of(result.others.cbegin(), result.others.cend(),
                                             [](const auto &other) { return !other.second.isEmpty(); });
        // With nothing to keep, the failure is the usual error of the photo
        const bool allFailed = !result.info.error.isEmpty() && !othersFound;
        if (!result.failed.isEmpty())
            qWarning() << "Models that did not run:" << result.failed;
        if (!allFailed) {
            for (const QString &model : result.failedModels)
                reportModelFailed(model);
        }
        if (result.predictions.empty()) {
            if (cloud && result.info.error.isEmpty())
                cloudFoundNothing.insert(cloudKey);
            qDebug() << "Inference didn't return any result" << result.info.error;
            // The boxes of the other models stay when the one in use fails
            if (!result.info.error.isEmpty() && othersFound) {
                qWarning() << "Model did not run:" << activeName << result.info.error;
                reportModelFailed(activeName);
            } else if (!result.info.error.isEmpty()) {
                // No Annotations row on a failed run, so the next open of this photo detects again.
                setImagesPredictionsByFileNameHash(fileHash, drawn);
                failRecognition(imagePath, result.info.error);
                finishRecognition(imagePath);
                return;
            }
        } else {
            qDebug() << result.predictions;
        }
        // Always write the Annotations row (including empty), even if the user left the photo
        // or switched away before boxes appeared — capture → detect must persist.
        setImagesPredictionsByFileNameHash(fileHash, predictions);
        QVariantList predictionList;
        for (const QVariantMap &prediction : predictions)
            predictionList.append(QVariant(prediction));
        insertOrUpdatePrediction(imagePath, predictionList);
        qDebug() << "Capture: infer done"
                 << (predictions.isEmpty() ? "(none)" : "")
                 << "for" << imagePath
                 << (openedImages.contains(fileHash) ? "" : "(photo no longer open)");
        finishRecognition(imagePath);
    });
    if (cloud) {
        // A pool of its own, one thread: requests wait for each other there, not in the shared
        // pool that thumbnails, export and the local detector use
        static QThreadPool cloudPool;
        cloudPool.setMaxThreadCount(1);
        cloudPool.setExpiryTimeout(-1); // keeps the thread, and so its connection to the server
        // Right before sending: still this pack (generation) and still allowed
        const QString consentKey = packManager->cloudConsentKey(packId);
        std::shared_ptr<std::atomic_bool> &ticked = m_cloudWanted[{project.value_or(0), packId}];
        if (!ticked)
            ticked = std::make_shared<std::atomic_bool>(true);
        auto stillWanted = [generation, consentKey, ticked = ticked]() {
            return ticked->load() && OnnxDetector::packGeneration() == generation
                   && QSettings().value(consentKey, false).toBool();
        };
        watcher->setFuture(QtConcurrent::run(&cloudPool, [uprightImage, unreadable, pack = *pack, apiKey, generation, stillWanted]() {
            const QImage photo = uprightImage();
            if (photo.isNull())
                return Result{{}, OnnxDetector::RunInfo{generation, unreadable}, {}};
            const CloudRecognizer::Result answer = CloudRecognizer::recognize(photo, pack, apiKey, stillWanted);
            Result result{answer.predictions, OnnxDetector::RunInfo{generation, answer.error}, answer.classNames};
            result.dropped = answer.dropped;
            return result;
        }));
    } else {
        // The other models of the project: {pack id, folder, name}. A cloud pack is left out, as
        // a photo goes only to the server of the pack in use
        QList<std::array<QString, 3>> others;
        const QStringList ids = ProjectStore::extraModelsOfPack(sqlManager->database(), packId, sqlManager->project());
        for (const QString &id : ids) {
            const std::optional<ModelPack> other = packManager ? packManager->pack(id) : std::nullopt;
            if (other && !other->cloud)
                others.append({id, other->dir, other->name.isEmpty() ? id : other->name});
        }
        watcher->setFuture(QtConcurrent::run([uprightImage, unreadable, generation, others, runActive]() {
            QStringList otherDirs;
            for (const auto &other : others)
                otherDirs.append(other[1]);
            OnnxDetector::keepOnly(otherDirs); // frees the models switched off since the last run
            Result result;
            const QImage photo = uprightImage();
            if (photo.isNull()) {
                result.info = OnnxDetector::RunInfo{generation, unreadable};
                return result;
            }
            if (runActive)
                result.predictions = OnnxDetector::recognizeImage(photo, &result.info);
            else
                result.info.generation = generation;
            for (const auto &[id, dir, name] : others) {
                QString error;
                const QList<QVariantMap> boxes = OnnxDetector::recognizeWith(dir, photo, &error);
                if (error.isEmpty())
                    result.others.append({id, boxes});
                else {
                    result.failed.append(QStringLiteral("%1: %2").arg(name, error));
                    result.failedModels.append(name);
                }
            }
            // Nothing ran at all: the photo is to be recognised again, not saved as empty
            if (!runActive && result.others.isEmpty())
                result.info.error = result.failed.join(QLatin1Char('\n'));
            return result;
        }));
    }
}

bool DataController::processImageByPathHash(const QString& imagePath, const QString& hash)
{
    if (Q_UNLIKELY(imagePath.isEmpty() || hash.isEmpty())) {
        qDebug() << "cannot process an image: " << imagePath << "|" << hash;
        return false;
    }

    // TODO get rid of this, save image width/height to database and retrieve it here so no need to open a file here
    const QImage image = UploadDestination::readImageUpright(QQmlFile::urlToLocalFileOrQrc(imagePath));
    if (Q_UNLIKELY(image.isNull())) {
        qDebug() << "getFileHash: Failed to load image:" << imagePath;
        return false;
    }

    auto opt = addOpenedImage(imagePath, image.width(), image.height(), hash);

    return opt.has_value();
}

std::optional<QString> DataController::getFileForSend(const QString &hash)
{
    if (!sendingResizedFiles.contains(hash)) {
        return std::nullopt;
    }
    return sendingResizedFiles.value(hash);
}

QString DataController::saveCopyOfImageFromQml(const QString &imagePath) {
    auto opt = saveCopyOfImage(imagePath, false/*resized*/, getImageHashByPath(imagePath));
    return opt ? FileUtils::ensureFileUrl(opt.value()) : QString();
}

std::optional<QString> DataController::saveCopyOfImage(const QString& imagePath, const bool resized,
                                                      const QString &fileHash) {
    qDebug() << "DataController::saveCopyOfImage imagePath:" << imagePath;
#if defined(Q_OS_ANDROID)
    // A full-size copy goes to the gallery as the file's own bytes; decode only to resize.
    const bool needsDecode = resized;
#else
    const bool needsDecode = true;
#endif
    QImage image;
    if (needsDecode) {
        image = UploadDestination::readImageUpright(QQmlFile::urlToLocalFileOrQrc(imagePath));
        if (image.isNull()) {
            qDebug() << "Failed to load image:" << imagePath;
            return std::nullopt;
        }

        const PhotoUploadEncoding enc = uploadEncodingForHash(
            !fileHash.isEmpty() ? fileHash : getImageHashByPath(imagePath));
        // Apply resizing if necessary
        if (resized && (image.width() != enc.imageWidth || image.height() != enc.imageHeight)) {
            qDebug() << "Resizing image to:" << enc.imageWidth << "x" << enc.imageHeight;
            image = resizeImage(image, enc.imageWidth, enc.imageHeight);
        }
    }

    const QString hashForName = !fileHash.isEmpty() ? fileHash : getImageHashByPath(imagePath);
    const PhotoUploadEncoding enc = uploadEncodingForHash(hashForName);
    const QString newFileName = imageCopyFileName(hashForName, QDateTime::currentDateTime());

    qDebug() << "DataController::saveCopyOfImage newFileName:" << newFileName;
#if defined(Q_OS_ANDROID)
    // Android specific code
    QString title = newFileName;
    QString standardPicturesPath = getPublicPicturesPath();
    QString newFilePath = "file://" + standardPicturesPath + QLatin1Char('/')
        + QString::fromUtf8(Brand::galleryFolder()) + QLatin1Char('/')
        + (resized ? QString("%1x%2/").arg(enc.imageWidth).arg(enc.imageHeight) : QString())
        + title;

    QFileInfo newFileInfo(QQmlFile::urlToLocalFileOrQrc(newFilePath));
    QFileInfo originalFileInfo(QQmlFile::urlToLocalFileOrQrc(imagePath));

    // Check if the original and new file are in the same directory
    // To prevent creation in the same directory - not acually needed since we are not saving in the same dir, so can be deleted
    // There can be issues with resized pictures that arte in the subdir - in this case we will be createing a lot of copies in that subdir
    // but we are using scheduleDeletion for all resized files.
    if (originalFileInfo.absolutePath() == newFileInfo.absolutePath()) {
        qDebug() << "Original and new file are in the same directory, skipping save:" << newFilePath;
        return imagePath; // Return the original path if no new copy is saved
    }

    // Check if the file already exists
    QFile file(QQmlFile::urlToLocalFileOrQrc(newFilePath));
    if (!file.exists()) {
        std::optional<QString> uriOpt;
        if (needsDecode) {
            // Same pinned quality as the desktop save path for resized upload copies.
            const int jpegQuality = resized
                ? std::clamp(int(enc.imageQuality), PhotoDefaults::minJpegQuality,
                             PhotoDefaults::maxJpegQuality)
                : PhotoDefaults::maxJpegQuality;
            uriOpt = saveImageToGalleryNative(image, title, resized, enc.imageWidth, enc.imageHeight,
                                              jpegQuality);
        } else {
            QFile original(QQmlFile::urlToLocalFileOrQrc(imagePath));
            if (!original.open(QIODevice::ReadOnly)) {
                qDebug() << "Failed to read image:" << imagePath << original.errorString();
                return std::nullopt;
            }
            uriOpt = saveImageToGalleryByteArray(original.readAll(), title, resized, enc.imageWidth,
                                                enc.imageHeight);
        }
        if (!uriOpt) {
            qDebug() << "Failed to save image to gallery:" << title;
            return std::nullopt;
        }
        qDebug() << "Image saved to gallery with URI:" << uriOpt.value();
    } else {
        qDebug() << "File already exists, skipping save:" << newFilePath;
    }
#else
    // Desktop: upload resize uses the photo's pinned encoding box via getResizedImagesDirectory.
    const QString resizedImagesDir =
        resized ? getResizedImagesDirectory(false, QSize(enc.imageWidth, enc.imageHeight))
                : getResizedImagesDirectory();
    QString newFilePath = QDir(resizedImagesDir).filePath(newFileName);

    QFileInfo originalFileInfo(QQmlFile::urlToLocalFileOrQrc(imagePath));
    QFileInfo newFileInfo(newFilePath);

    // Check if the original and new file are in the same directory
    if (originalFileInfo.absolutePath() == newFileInfo.absolutePath() && originalFileInfo.fileName() != newFileInfo.fileName()) {
        qDebug() << "Original and new file are in the same directory, skipping save:" << newFilePath;
        return imagePath; // Return the original path if no new copy is saved
    }

    if (!QFile::exists(newFilePath)) {
        QFile file(newFilePath);
        // Gallery copies always use max JPEG quality; upload encoding uses the photo's pinned
        // destination quality when resized.
        const int jpegQuality = resized
            ? std::clamp(int(enc.imageQuality), PhotoDefaults::minJpegQuality,
                         PhotoDefaults::maxJpegQuality)
            : PhotoDefaults::maxJpegQuality;
        if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "JPG", jpegQuality)) {
            qDebug() << "Failed to save image:" << newFilePath;
            return std::nullopt;
        }
    } else {
        qDebug() << "File already exists, skipping save:" << newFilePath;
    }
#endif

    // Save the original and new image paths to the database
    sqlManager->saveImagePathsToDatabase(imagePath, newFilePath);

    return newFilePath;
}


#include <QElapsedTimer>
#include <QSqlQuery>
#include <QSqlError>

#include <atomic>
#include <cmath>



void DataController::processAndSaveImages(const QVariant& imagesVariant, bool recognizeIfMissing) {
    const QStringList imagesList = imagesVariant.toStringList();
    if (imagesList.isEmpty())
        return;
    // processFirstImage already opened the first one
    for (const QString &imagePath : imagesList) {
        if (imagePath != imagesList.first())
            openQueue.enqueue({imagePath, recognizeIfMissing});
    }
    openNextQueued();
}

void DataController::openNextQueued()
{
    if (openPrepRunning || openQueue.isEmpty())
        return;
    const OpenQueueItem item = openQueue.dequeue();
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(item.imagePath);
    const QString cachedHash = cachedHashForLocalPath(localPath);
    const quint64 batch = openBatch;

    struct Prepared {
        QString thumbnailPath;
        QString fileHash;
        QSize uprightSize;
    };
    openPrepRunning = true;
    auto *watcher = new QFutureWatcher<Prepared>(this);
    connect(watcher, &QFutureWatcher<Prepared>::finished, this,
            [this, watcher, item, localPath, cachedHash, batch]() {
        watcher->deleteLater();
        openPrepRunning = false;
        // Next photo after this one is in, without waiting inside this handler
        QTimer::singleShot(0, this, &DataController::openNextQueued);
        if (batch != openBatch)
            return; // the session was cleared while this photo was read
        const Prepared prepared = watcher->result();
        // A photo of the project is in the strip, whether or not it has been read yet
        const bool alreadyOpen =
            !prepared.fileHash.isEmpty()
            && (openedImages.contains(prepared.fileHash)
                || (item.recognizeIfMissing && sqlManager->projectHasPhoto(prepared.fileHash)));
        if (alreadyOpen && item.recognizeIfMissing) {
            // Opened again from the picker: it is in the strip already, so it is not added
            // or recognised a second time
            qDebug() << "Open: skip already-open" << item.imagePath;
            return;
        }
        emit newImageFileSaved(item.imagePath, prepared.thumbnailPath);
        if (alreadyOpen)
            return;
        if (prepared.fileHash.isEmpty()) {
            qDebug() << "cannot process an image: " << item.imagePath;
            return;
        }
        if (cachedHash.isEmpty())
            rememberHashForLocalPath(localPath, prepared.fileHash);
        if (!openHashedImage(item.imagePath, localPath, prepared.fileHash, prepared.uprightSize,
                             item.recognizeIfMissing, true /*queueRecognition*/))
            qDebug() << "DataController::openNextQueued: image has not been saved" << item.imagePath;
    });
    watcher->setFuture(QtConcurrent::run([this, imagePath = item.imagePath, localPath, cachedHash]() {
        Prepared prepared;
        prepared.thumbnailPath = createThumbnail(imagePath);
        prepared.fileHash = cachedHash.isEmpty() ? hashOfLocalFile(localPath) : cachedHash;
        prepared.uprightSize = UploadDestination::imageSizeUpright(localPath);
        return prepared;
    }));
}


QImage DataController::resizeImage(const QImage& originalImage, int width, int height) {
    return originalImage.scaled(width, height, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

// Process thumbnails can be probably not needed here, but they are resized images, so let it be, can be refactored
QString DataController::getResizedImagesDirectory(bool isForThumbnails, QSize size) const
{
    const QString picturesDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString galleryRoot =
        picturesDir + QLatin1Char('/') + QString::fromUtf8(Brand::galleryFolder());
    QString resizedImagesDir;
    if (isForThumbnails) {
        resizedImagesDir = galleryRoot + QStringLiteral("/thumbnails");
    } else {
        const int width = size.isEmpty() ? settings.imageWidth : size.width();
        const int height = size.isEmpty() ? settings.imageHeight : size.height();
        resizedImagesDir =
            galleryRoot + QLatin1Char('/') + QStringLiteral("%1x%2").arg(width).arg(height);
    }

    QDir dir;
    if (!dir.exists(resizedImagesDir))
        dir.mkpath(resizedImagesDir);

    qDebug() << "!dir.exists(resizedImagesDir)" << dir.exists(resizedImagesDir);
    return resizedImagesDir;
}

/*
QByteArray getImageByFilePath(const QString& imagePath, QSharedPointer<ImageData> imageData)
{
    qDebug() << "getImageByFilePath in : " << imagePath;
    QString img_path2 = QUrl(imagePath).toLocalFile();
    QString img_path = QQmlFile::urlToLocalFileOrQrc(imagePath);
    qDebug() << "img_path in : " << img_path;
    QImage image(img_path);
    if (image.isNull()) {
        qDebug() << "There is no image anymore";
        return QByteArray();
    }

    QByteArray byteArray;
    QBuffer buffer(&byteArray);
    buffer.open(QIODevice::WriteOnly);
    bool ok = image.save(&buffer, "JPG", settings.imageQuality ); // choose the format (e.g., "PNG", "JPG") depending on your need

    if (!ok) {
        qDebug() << "getImageByFilePath: Image not saved to the buffer";
        return QByteArray();
    }

    return byteArray;
}
*/
QByteArray DataController::getImageBase64Encoding(const QImage& image, const QString &format, int quality) {
    // Convert QImage to QByteArray in the specified format
    QByteArray byteArray;
    QBuffer buffer(&byteArray);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, format.toUtf8().constData(), quality); // Save the image into the buffer as PNG/JPG

    // Convert QByteArray to Base64
    return byteArray.toBase64();
}

QString DataController::getImageHash(const QImage& image) {
    QByteArray imageBase64Data = getImageBase64Encoding(image);

    return generateHash(imageBase64Data);

}

QString DataController::getFolderAndFileName(const QString& fullPath) const {
    // Decode the URL-encoded string
    QString decodedPath = QUrl::fromPercentEncoding(fullPath.toUtf8());

    // Find the last two '/' characters to get the immediate folder and file name
    int lastSlashIndex = decodedPath.lastIndexOf('/');
    int secondLastSlashIndex = decodedPath.lastIndexOf('/', lastSlashIndex - 1);

    if (lastSlashIndex == -1 || secondLastSlashIndex == -1) {
        // Return an empty string if slashes are not found
        return QString{};
    }

    // Extract and return the folder and file name
    return decodedPath.mid(secondLastSlashIndex + 1);
}

void DataController::batchInsertOrUpdateObjects(const QList<ObjectInfo>& objectsInfo) {
    for (const ObjectInfo& info : objectsInfo) {
        // Attempt to fetch an existing object by its class
        ObjectInfo existingInfo = sqlManager->selectObject(info.objectClass);

        // If the object does not exist, insert it
        if (existingInfo.objectClass == -1) {
            bool insertResult = sqlManager->addObject(info);
            if (insertResult) {
                qDebug() << "Inserted new object:" << info.objectClass << info.name;
            } else {
                qDebug() << "Failed to insert object:" << info.objectClass << info.name;
            }
        } else {
            // Object exists, determine if any field has changed
            if (existingInfo.name != info.name || existingInfo.description != info.description) {
                bool updateResult = sqlManager->updateObject(info.objectClass, info.name, info.description);
                if (updateResult) {
                    qDebug() << "Updated existing object:" << info.objectClass << info.name;
                } else {
                    qDebug() << "Failed to update object:" << info.objectClass << info.name;
                }
            } else {
                // If no fields have changed, log that the record is skipped
                qDebug() << "Skipped object (no changes):" << info.objectClass << info.name;
            }
        }
    }
}

// If originalFilePath is empty, we take it from openedImages, this param is used when we just insert into opened images, therefore we cannote retrieve the data from it
QString DataController::generateFileNameWithAnnotations(const QString& originalFileNameHash, const QList<int>& objectClasses, const QString originalFilePath,
                                                          const QString &account) {
    qDebug() << "generateFileNameWithAnnotations originalFilePath = " << originalFilePath;
    qDebug() << "generateFileNameWithAnnotations originalFileNameHash = " << originalFileNameHash;
    qDebug() << "generateFileNameWithAnnotations objectClasses = " << objectClasses;
    if (objectClasses.size() > 0)
    {
        qDebug() << "classes are:";
        for (int objectClass : objectClasses) {qDebug() << objectClass;}
    }

    QString fileName;
    QString dimensionString;

    if (originalFilePath.isEmpty()) {
        fileName = getImagePathHash(originalFileNameHash); // getImagePathHash gets data from openedImages, so call this only after populating openedImages

        const ImageData imageData = getOpenedImageData(originalFileNameHash);
        const int dimension = qMin(imageData.getWidth(), imageData.getHeight());
        dimensionString = QString::number(dimension);
    } else {
        const QString urlToLocalFile = QQmlFile::urlToLocalFileOrQrc(originalFilePath);
        qDebug() << "urlToLocalFile = " << urlToLocalFile;
        // Extract the file name from the full file path
        QFileInfo fileInfo(urlToLocalFile);
        fileName = fileInfo.fileName(); // This gets the file name with extension
        qDebug() << "extracted fileName = "  << fileName;

        // Upright display dimensions from the file header (no pixel decode)
        const QSize uprightSize = UploadDestination::imageSizeUpright(urlToLocalFile);
        if (uprightSize.isValid()) {
            int width = uprightSize.width();
            int height = uprightSize.height();
            int dimension = qMin(width, height);
            dimensionString = QString::number(dimension);
            qDebug() << "Extracted image dimensions: width =" << width << ", height =" << height << ", smallest dimension =" << dimension;
        } else {
            qWarning() << "Failed to load the image from path:" << originalFilePath << ". Cannot extract dimensions.";
        }
    }

    qDebug() << "generateFileNameWithAnnotations fileName = " << fileName;

    QSet<QString> uniqueClassNames;
    for (int objectClass : objectClasses) {
        ObjectInfo objectInfo = sqlManager->selectObject(objectClass);
        const QString safe = UploadDestination::sanitizeClassNameForFile(objectInfo.name);
        if (!safe.isEmpty())
            uniqueClassNames.insert(safe);
    }

    QString fileBaseName = QFileInfo(QQmlFile::urlToLocalFileOrQrc(fileName)).baseName();
    QString extension = QFileInfo(QQmlFile::urlToLocalFileOrQrc(fileName)).suffix();
    // content:// and some gallery paths have no suffix; keep a real image extension for upload
    if (extension.isEmpty())
        extension = QStringLiteral("jpg");

    QString classesString = uniqueClassNames.values().join("_");
    if (!classesString.isEmpty()) {
        classesString = "_" + classesString + "_";
    }

    QString hashPrefix = originalFileNameHash.left(fileNameHashChars);

    qDebug() << "fileBaseName:" << fileBaseName;
    qDebug() << "classesString:" << classesString;
    qDebug() << "dimensionString (or empty if none):" << (dimensionString.isEmpty() ? "Empty" : dimensionString);
    qDebug() << "hashPrefix:" << hashPrefix;
    qDebug() << "extension:" << extension;

    QString accountString;
    if (!account.isEmpty())
        accountString = QLatin1Char('_') + account;
    else if (dimensionString.isEmpty() && classesString.isEmpty())
        accountString = QStringLiteral("_"); // keeps the hash apart from the name
    QString newFileName = QString("%1%2%3%4%5.%6")
                              .arg(fileBaseName, accountString)
                              .arg(dimensionString.isEmpty() ? "" : "_" + dimensionString + (classesString.isEmpty() ? "_" : ""))
                              .arg(classesString)
                              .arg(hashPrefix)
                              .arg(extension);

    newFileName = UploadDestination::sanitizeUploadFileName(newFileName, extension);
    qDebug() << "generateFileNameWithAnnotations newFileName(normalized) = " << newFileName;

    return newFileName;
}

QList<int> DataController::getObjectClassesFromPredictions(const QString& fileHash) {
    QList<int> objectClasses;
    QList<QVariantMap> predictions = getImagesPredictionsByFileNameHash(fileHash);

    qDebug() << "[getObjectClassesFromPredictions] Processing predictions for fileHash:" << fileHash;

    QSet<int> uniqueClasses;
    for (const QVariantMap& prediction : predictions) {
        int objectClass = prediction["class"].toInt();
        if (!uniqueClasses.contains(objectClass)) {
            uniqueClasses.insert(objectClass);
            objectClasses.append(objectClass);
            qDebug() << "[getObjectClassesFromPredictions] Added unique class:" << objectClass;
        }
    }

    qDebug() << "[getObjectClassesFromPredictions] Final list of unique object classes:" << objectClasses;
    return objectClasses;
}

QVariantMap DataController::classNamesOfPack(const QString &packId) const
{
    QMap<int, QString> packNames;
    const QVariantMap byId = packClassNames(packId);
    for (auto it = byId.cbegin(); it != byId.cend(); ++it)
        packNames.insert(it.key().toInt(), it.value().toString());

    // What a person did to the classes of the pack's project
    const auto db = sqlManager->database();
    const std::optional<int> chosen = sqlManager->project();
    // A project made from another pack, or from none, numbers its classes its own way
    if (chosen && !isProjectOfPack(*chosen, packId))
        packNames.clear();
    const QMap<int, QString> shown = ProjectStore::shownNames(
        packNames, ProjectStore::classesOfPack(db, packId, chosen),
        ProjectStore::numbersOnlyOfModel(db, packId, chosen));
    QVariantMap names;
    for (auto it = shown.cbegin(); it != shown.cend(); ++it)
        names.insert(QString::number(it.key()), it.value());
    return names;
}

void DataController::ensureProjectOfPack(const QString &packId)
{
    QString error;
    if (!ProjectStore::openProjectOfPack(sqlManager->database(), projectPacks(), packId, &error))
        qWarning() << "No project for the pack" << packId << ":" << error;
}

ProjectStore::Packs DataController::projectPacks() const
{
    ProjectStore::Packs packs{bundledPackId(),
            QString::fromUtf8(Brand::appName()),
            [this](const QString &id) {
                return packManager ? packManager->packInfo(id).value(QStringLiteral("name")).toString()
                                   : QString();
            },
            [this](const QString &id) {
                QMap<int, QString> names;
                const QVariantMap byId = packClassNames(id);
                for (auto it = byId.cbegin(); it != byId.cend(); ++it)
                    names.insert(it.key().toInt(), it.value().toString());
                return names;
            },
            [this](const QString &id) {
                QMap<int, QString> names;
                const QVariantMap byId = packManager ? packManager->labelNames(id) : QVariantMap();
                for (auto it = byId.cbegin(); it != byId.cend(); ++it)
                    names.insert(it.key().toInt(), it.value().toString());
                return names;
            }};
    packs.chosen = sqlManager->project();
    packs.firstProjectName = tr("My project");
    return packs;
}

void DataController::findTightBox(const QString &imagePath, qreal x, qreal y, qreal width, qreal height,
                                  int request)
{
    // A cloud model would get the photo again: only a model on the device looks
    // Nor does one the open project has switched off: the one in use if it recognises, else
    // the first that does
    const QStringList recognising = recognisingModels();
    const QString active = activePackId();
    const QString modelId = recognising.contains(active) ? active : recognising.value(0);
    const std::optional<ModelPack> pack = packManager && !modelId.isEmpty() ? packManager->pack(modelId)
                                                                            : std::nullopt;
    if (!pack || pack->cloud || width <= 0 || height <= 0)
        return;
    const QString beside = modelId == active ? QString() : pack->dir; // empty: the one in use
    const QRectF drawn(x - width / 2, y - height / 2, width, height);
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    struct Seen {
        std::optional<QRectF> tight;
        int classId = -1;
        double confidence = 0;
    };
    auto *watcher = new QFutureWatcher<Seen>(this);
    QElapsedTimer started;
    started.start();
    connect(watcher, &QFutureWatcher<Seen>::finished, this,
            [this, watcher, request, started, modelId]() {
        watcher->deleteLater();
        qInfo() << "Tight box:" << (watcher->result().tight ? "found" : "kept as drawn") << "after"
                << started.elapsed() << "ms";
        const Seen seen = watcher->result();
        if (seen.classId >= 0) {
            // The model's number, which the project may know under another
            const auto classId = ProjectStore::projectClassOfModel(sqlManager->database(), modelId,
                                                                   seen.classId, sqlManager->project());
            if (classId)
                emit boxClassSeen(request, *classId, seen.confidence);
        }
        if (const auto tight = seen.tight) {
            emit tightBoxFound(request, tight->center().x(), tight->center().y(), tight->width(),
                               tight->height());
        }
    });
    const float sure = pack->detector.postprocess.confidence;
    watcher->setFuture(QtConcurrent::run([localPath, drawn, sure, beside]() -> Seen {
        const QImage photo = UploadDestination::readImageUpright(localPath);
        const double dx = drawn.width() * TightBox::cropMargin;
        const double dy = drawn.height() * TightBox::cropMargin;
        const QRect crop = drawn.adjusted(-dx, -dy, dx, dy).toAlignedRect().intersected(photo.rect());
        if (crop.isEmpty())
            return {};
        QList<QRectF> found;
        QList<QRectF> unsure;
        QList<int> classes;        // of found, in its order
        QList<double> confidences; // the same
        const QList<QVariantMap> objects =
            beside.isEmpty() ? OnnxDetector::recognizeDownTo(photo.copy(crop), TightBox::unsureConfidence)
                             : OnnxDetector::recognizeWith(beside, photo.copy(crop), nullptr,
                                                           TightBox::unsureConfidence);
        for (const QVariantMap &object : objects) {
            const double w = object.value(QStringLiteral("width")).toDouble();
            const double h = object.value(QStringLiteral("height")).toDouble();
            const QRectF box(crop.x() + object.value(QStringLiteral("x")).toDouble() - w / 2,
                             crop.y() + object.value(QStringLiteral("y")).toDouble() - h / 2, w, h);
            unsure.append(box);
            if (object.value(QStringLiteral("confidence")).toFloat() >= sure)
            {
                found.append(box);
                classes.append(object.value(QStringLiteral("class")).toInt());
                confidences.append(object.value(QStringLiteral("confidence")).toDouble());
            }
        }
        const auto tight = TightBox::choose(drawn, found, unsure);
        if (!tight) {
            const char *why = unsure.isEmpty()                          ? "nothing seen"
                              : TightBox::alreadyTight(drawn, unsure) ? "already tight"
                                                                      : "seen but dropped by the rules";
            qInfo() << "Tight box kept as drawn:" << why << "," << unsure.size() << "objects seen";
        }
        Seen seen{tight};
        const QRectF around = tight.value_or(drawn);
        double nearest = TightBox::sameOverlap;
        for (qsizetype i = 0; i < found.size(); ++i) {
            const double overlap = TightBox::overlapOf(around, found.at(i));
            if (overlap >= nearest) {
                nearest = overlap;
                seen.classId = classes.at(i);
                seen.confidence = confidences.at(i);
            }
        }
        return seen;
    }));
}

int DataController::addClass(const QString &imagePath, const QString &name)
{
    const QString packId = photoPackId(imagePath);
    return addClassToPack(packId.isEmpty() ? filingModelId() : packId, name);
}

int DataController::addClassToPack(const QString &packId, const QString &name)
{
    // The class numbers of a cloud model belong to its server, and so does the list of its own
    // project; any other project has a list of its own
    const std::optional<int> project = sqlManager->project();
    const bool serverList = packManager && packManager->packInfo(packId).contains(QStringLiteral("cloud"))
                            && (!project || isProjectOfPack(*project, packId));
    if (serverList)
        return -1;
    const QVariantMap names = classNamesOfPack(packId);
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        if (ClassName::same(it.value().toString(), name)) {
            // A class a person asked for by name stays when the unused model classes go
            ProjectStore::classNamedForPack(sqlManager->database(), projectPacks(), packId, name, nullptr);
            return it.key().toInt();
        }
    }
    QString error;
    const auto classId = ProjectStore::classNamedForPack(sqlManager->database(), projectPacks(), packId,
                                                         name, &error);
    if (!classId) {
        qWarning() << "Class not created:" << error;
        return -1;
    }
    return *classId;
}

QVariantList DataController::projectClasses(const QString &packId)
{
    QString error;
    const auto projectId = ProjectStore::openProjectOfPack(sqlManager->database(), projectPacks(),
                                                           packId, &error);
    if (!projectId)
        qWarning() << "No project for the pack:" << error;
    const auto counts = projectId ? ProjectStore::boxCounts(sqlManager->database(), *projectId)
                                  : QHash<int, ProjectStore::BoxCount>();
    const ProjectStore::Packs packs = projectPacks();
    const QVariantMap names = classNamesOfPack(packId);
    // What no model brought and no model has a class for, a person added
    QSet<int> ofAPerson;
    QHash<int, QString> fromModel;
    if (projectId) {
        for (const ProjectStore::Class &known : ProjectStore::classes(sqlManager->database(), *projectId)) {
            if (!known.verified && !ProjectStore::isNumberOnly(known))
                ofAPerson.insert(known.id);
            if (known.verified && !known.addedByPack.isEmpty()) {
                const QString title = packs.title(known.addedByPack);
                fromModel.insert(known.id, title.isEmpty() ? known.addedByPack : title);
            }
        }
    }
    QVariantList out;
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        const ProjectStore::BoxCount count = counts.value(it.key().toInt());
        out.append(QVariantMap{{"classId", it.key().toInt()},
                               {"name", it.value().toString()},
                               {"own", ofAPerson.contains(it.key().toInt())},
                               {"fromModel", fromModel.value(it.key().toInt())},
                               {"boxes", count.boxes},
                               {"photos", count.photos}});
    }
    // The classes in use come first: a model brings many that have no box yet
    std::sort(out.begin(), out.end(), [](const QVariant &first, const QVariant &second) {
        const QVariantMap a = first.toMap();
        const QVariantMap b = second.toMap();
        const bool aInUse = a.value("own").toBool() || a.value("boxes").toInt() > 0;
        const bool bInUse = b.value("own").toBool() || b.value("boxes").toInt() > 0;
        if (aInUse != bInUse)
            return aInUse;
        return QString::localeAwareCompare(a.value("name").toString(), b.value("name").toString()) < 0;
    });
    return out;
}

QVariantMap DataController::unusedModelClasses(const QString &packId)
{
    QString error;
    const auto db = sqlManager->database();
    const auto projectId = ProjectStore::openProjectOfPack(db, projectPacks(), packId, &error);
    const auto unused = projectId ? ProjectStore::unusedModelClasses(db, *projectId)
                                  : ProjectStore::UnusedClasses();
    return {{"classes", int(unused.ids.size())}, {"boxes", unused.boxes}};
}

bool DataController::deleteUnusedModelClasses(const QString &packId)
{
    QString error;
    const auto db = sqlManager->database();
    const auto projectId = ProjectStore::openProjectOfPack(db, projectPacks(), packId, &error);
    if (!projectId || !ProjectStore::deleteUnusedModelClasses(db, *projectId, &error)) {
        qWarning() << "Classes not deleted:" << error;
        return false;
    }
    reloadPredictions();
    return true;
}

QVariantMap DataController::projectLabels(const QString &packId, const QVariantMap &labels) const
{
    QVariantMap out = labels;
    const auto models = ProjectStore::modelClassesOfPack(sqlManager->database(), packId, sqlManager->project());
    for (auto it = models.cbegin(); it != models.cend(); ++it) {
        const QString classId = QString::number(it.key());
        const QString modelClass = QString::number(it.value());
        if (labels.contains(modelClass))
            out.insert(classId, labels.value(modelClass));
        else
            out.remove(classId);
    }
    return out;
}

QString DataController::renameProjectClass(const QString &packId, int classId, const QString &name)
{
    if (ClassName::tidied(name).isEmpty())
        return tr("Type a name");
    const QVariantMap names = classNamesOfPack(packId);
    for (auto it = names.cbegin(); it != names.cend(); ++it) {
        if (it.key().toInt() != classId && ClassName::same(it.value().toString(), name))
            return tr("Another class has this name");
    }
    QString error;
    const auto db = sqlManager->database();
    const auto projectId = ProjectStore::openProjectOfPack(db, projectPacks(), packId, &error);
    if (projectId && ProjectStore::renameClass(db, *projectId, classId, name, &error))
        return QString();
    qWarning() << "Class not renamed:" << error;
    return tr("The class was not renamed");
}

bool DataController::deleteProjectClass(const QString &packId, int classId, int moveTo)
{
    QString error;
    const auto db = sqlManager->database();
    const auto projectId = ProjectStore::openProjectOfPack(db, projectPacks(), packId, &error);
    const std::optional<int> target = moveTo >= 0 ? std::optional<int>(moveTo) : std::nullopt;
    if (!projectId || !ProjectStore::deleteClass(db, *projectId, classId, target, &error)) {
        qWarning() << "Class not deleted:" << error;
        return false;
    }
    reloadPredictions();
    return true;
}

bool DataController::isProjectOfPack(int projectId, const QString &packId) const
{
    const auto known = ProjectStore::projects(sqlManager->database());
    return std::any_of(known.cbegin(), known.cend(), [&](const ProjectStore::Project &project) {
        return project.id == projectId && project.originPackId == packId;
    });
}

int DataController::currentProject() const
{
    return sqlManager->project().value_or(0);
}

QString DataController::currentProjectName() const
{
    const int current = currentProject();
    const auto known = ProjectStore::projects(sqlManager->database());
    for (const ProjectStore::Project &project : known) {
        if (project.id == current)
            return project.name;
    }
    return QString();
}

QVariantList DataController::ownProjects() const
{
    QVariantList out;
    const auto db = sqlManager->database();
    const auto known = ProjectStore::projects(db);
    QHash<int, int> photosIn;
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("SELECT ProjectID, COUNT(*) FROM ProjectPhotos GROUP BY ProjectID")))
        qWarning() << "Photos of the projects not counted:" << query.lastError().text();
    while (query.next())
        photosIn.insert(query.value(0).toInt(), query.value(1).toInt());
    // Counted in the stored XML: reading every photo's boxes would take long with many photos
    QHash<int, int> boxesIn;
    if (!query.exec(QStringLiteral("SELECT ProjectID, SUM((LENGTH(AnnotationXML) - LENGTH("
                                   "REPLACE(AnnotationXML, '<object>', ''))) / LENGTH('<object>')) "
                                   "FROM Annotations GROUP BY ProjectID")))
        qWarning() << "Boxes of the projects not counted:" << query.lastError().text();
    while (query.next())
        boxesIn.insert(query.value(0).toInt(), query.value(1).toInt());
    for (const ProjectStore::Project &project : known) {
        // A person's class that a model joined stays theirs
        int yours = 0;
        int fromModels = 0;
        const auto classes = ProjectStore::classes(db, project.id);
        const QStringList models = ProjectStore::modelsOfProject(db, project.id);
        int kept = 0; // of a model that was taken out, because boxes use them
        for (const ProjectStore::Class &item : classes) {
            if (item.deleted)
                continue;
            const bool gone = models.isEmpty()
                              || (!item.addedByPack.isEmpty() && !models.contains(item.addedByPack));
            ++(!item.verified ? yours : gone ? kept : fromModels);
        }
        const QString modelName = models.size() == 1 && packManager
                ? packManager->packInfo(models.first()).value(QStringLiteral("name")).toString()
                : QString();
        QStringList recognising;
        for (const QString &id : recognisingModelsOf(project.id)) {
            const QString name = packManager ? packManager->packInfo(id).value(QStringLiteral("name")).toString()
                                             : QString();
            recognising.append(name.isEmpty() ? id : name);
        }
        out.append(QVariantMap{{"models", recognising},
                               {"projectId", project.id},
                               {"name", project.name},
                               {"description", project.description},
                               {"classes", yours + fromModels + kept},
                               {"yours", yours},
                               {"fromModels", fromModels},
                               {"kept", kept},
                               {"photos", photosIn.value(project.id)},
                               {"boxes", boxesIn.value(project.id)},
                               {"modelName", modelName}});
    }
    return out;
}

int DataController::createProject(const QString &name, const QString &classLines, const QString &modelPackId)
{
    QString error;
    const auto db = sqlManager->database();
    if (m_projectLocked)
        return 0;
    const auto projectId = ProjectStore::createProject(db, name, std::nullopt, &error,
                                                       classLines.split(QLatin1Char('\n')));
    if (!projectId) {
        qWarning() << "Project not created:" << error;
        return 0;
    }
    // The project stands without its model; one can be added to it later
    const bool modelFailed = !modelPackId.isEmpty() && !useModel(*projectId, modelPackId, true);
    openProject(*projectId);
    if (modelFailed)
        emit projectMadeWithoutModel();
    return *projectId;
}

bool DataController::projectHasModel() const
{
    return !sqlManager->project() || !recognisingModels().isEmpty();
}

bool DataController::isCloudModel(const QString &packId) const
{
    const std::optional<ModelPack> pack = packManager ? packManager->pack(packId) : std::nullopt;
    return pack && pack->cloud;
}

QStringList DataController::recognisingModels() const
{
    const std::optional<int> project = sqlManager->project();
    const QString active = activePackId();
    if (!project)
        return {active};
    QStringList ticked = ProjectStore::tickedModelsOfProject(sqlManager->database(), *project);
    if (ticked.contains(active) && isCloudModel(active))
        return {active};
    // A deleted model recognises nothing, though the project still has its row
    ticked.removeIf([this](const QString &id) {
        return isCloudModel(id) || (packManager && !packManager->pack(id));
    });
    return ticked;
}

// What a tick stands for in every place that shows one: the model recognises photos of the project
QStringList DataController::recognisingModelsOf(int projectId) const
{
    if (sqlManager->project() && projectId == currentProject())
        return recognisingModels();
    QStringList ticked = ProjectStore::tickedModelsOfProject(sqlManager->database(), projectId);
    ticked.removeIf([this](const QString &id) { return packManager && !packManager->pack(id); });
    // Opening the project takes its ticked cloud model into use, and that one recognises alone
    const auto cloud = std::find_if(ticked.cbegin(), ticked.cend(),
                                    [this](const QString &id) { return isCloudModel(id); });
    return cloud != ticked.cend() ? QStringList{*cloud} : ticked;
}

void DataController::reportModelFailed(const QString &model)
{
    if (m_reportedFailedModels.contains(model))
        return;
    m_reportedFailedModels.insert(model);
    emit otherModelFailed(model);
}

bool DataController::setModelTicked(int projectId, const QString &packId, bool ticked)
{
    const auto db = sqlManager->database();
    const QStringList models = ProjectStore::modelsOfProject(db, projectId);
    if (m_projectLocked || !models.contains(packId))
        return false;
    m_reportedFailedModels.clear();
    QString error;
    // What a person says about a local model wins over what a cloud model switched off
    bool done = isCloudModel(packId) || ProjectStore::settleSwitchedOff(db, projectId, false, &error);
    done = done && ProjectStore::setModelTicked(db, projectId, packId, ticked, &error);
    // A cloud model recognises alone
    for (const QString &other : models) {
        if (!done || !ticked || other == packId)
            continue;
        if (isCloudModel(other))
            done = ProjectStore::setModelTicked(db, projectId, other, false, &error);
        else if (isCloudModel(packId))
            done = ProjectStore::switchOffByCloud(db, projectId, other, &error);
    }
    if (done)
        giveBackTicks(projectId);
    if (!done)
        qWarning() << "Model not ticked:" << error;
    if (done && projectId == currentProject())
        settleModel(projectId);
    else
        withdrawUntickedCloudRequests();
    emit projectModelChanged();
    return done;
}

// The model in use follows the ticks: the ticked cloud model, which works only while in use, else
// a ticked model, and with nothing ticked one of the project's own
void DataController::settleModel(int projectId)
{
    withdrawUntickedCloudRequests();
    if (!packManager)
        return;
    const auto db = sqlManager->database();
    const QStringList ticked = ProjectStore::tickedModelsOfProject(db, projectId);
    const auto use = [this](const QString &id) { return packManager->activate(id); };
    const auto cloud = std::find_if(ticked.cbegin(), ticked.cend(),
                                    [this](const QString &id) { return isCloudModel(id); });
    if (cloud != ticked.cend() && use(*cloud))
        return;
    if (ticked.contains(activePackId()) || std::any_of(ticked.cbegin(), ticked.cend(), use))
        return;
    const QStringList models = ProjectStore::modelsOfProject(db, projectId);
    if (!models.contains(activePackId()))
        std::any_of(models.cbegin(), models.cend(), use);
}

void DataController::withdrawUntickedCloudRequests()
{
    for (auto it = m_cloudWanted.begin(); it != m_cloudWanted.end();) {
        const auto &[projectId, packId] = it->first;
        // Without a project there are no ticks to ask
        if (projectId == 0
            || ProjectStore::tickedModelsOfProject(sqlManager->database(), projectId).contains(packId)) {
            ++it;
            continue;
        }
        it->second->store(false);
        it = m_cloudWanted.erase(it);
    }
}

// A model that recognises the project's photos, the one in use if it does; with none, a name of
// the project's own, so that a box is never put down to a model that did not see it
QString DataController::filingModelId() const
{
    const std::optional<int> project = sqlManager->project();
    if (!project)
        return activePackId();
    const QStringList recognising = recognisingModels();
    return recognising.contains(activePackId())
                   ? activePackId()
                   : recognising.value(0, QStringLiteral("project-%1").arg(*project));
}

bool DataController::setAllModelsTicked(int projectId, bool ticked)
{
    const auto db = sqlManager->database();
    const QStringList models = ProjectStore::modelsOfProject(db, projectId);
    if (m_projectLocked || models.isEmpty())
        return false;
    m_reportedFailedModels.clear();
    // All that can work together: the local ones, or else one cloud model
    const bool anyLocal = std::any_of(models.cbegin(), models.cend(),
                                      [this](const QString &id) { return !isCloudModel(id); });
    bool done = true;
    for (const QString &id : models) {
        const bool on = ticked && (anyLocal ? !isCloudModel(id) : id == models.first());
        done = done && ProjectStore::setModelTicked(db, projectId, id, on, nullptr);
    }
    if (projectId == currentProject())
        settleModel(projectId);
    else
        withdrawUntickedCloudRequests();
    emit projectModelChanged();
    return done;
}

bool DataController::isModelOfProject(const QString &packId) const
{
    const std::optional<int> project = sqlManager->project();
    return project && ProjectStore::modelsOfProject(sqlManager->database(), *project).contains(packId);
}

bool DataController::addModelToProject(const QString &packId)
{
    const std::optional<int> project = sqlManager->project();
    if (m_projectLocked || !project || !packManager || !useModel(*project, packId, true))
        return false;
    const bool used = activePackId() == packId || packManager->activate(packId);
    settleModel(*project);
    emit projectModelChanged();
    return used;
}

// Once no cloud model is ticked, the models one switched off are ticked again
void DataController::giveBackTicks(int projectId)
{
    const auto db = sqlManager->database();
    const QStringList ticked = ProjectStore::tickedModelsOfProject(db, projectId);
    if (std::any_of(ticked.cbegin(), ticked.cend(), [this](const QString &id) { return isCloudModel(id); }))
        return;
    QString error;
    if (!ProjectStore::settleSwitchedOff(db, projectId, true, &error))
        qWarning() << "Models not ticked again:" << error;
}

void DataController::useProjectModel()
{
    settleModel(currentProject());
}

QString DataController::firstModelOfProject(int projectId) const
{
    return ProjectStore::modelsOfProject(sqlManager->database(), projectId).value(0);
}

QVariantMap DataController::projectDetails(int projectId) const
{
    const auto db = sqlManager->database();
    const auto known = ProjectStore::projects(db);
    for (const ProjectStore::Project &project : known) {
        if (project.id != projectId)
            continue;
        const QStringList own = ProjectStore::modelsOfProject(db, projectId);
        const QStringList used = recognisingModelsOf(projectId);
        QVariantList models;
        const QVariantList installed = packManager ? packManager->packs() : QVariantList();
        for (const QVariant &entry : installed) {
            const QString id = entry.toMap().value(QStringLiteral("id")).toString();
            const std::optional<ModelPack> pack = packManager->pack(id);
            // A cloud model recognises on its server alone, so it does not join others
            if (!pack || (pack->cloud && !own.contains(id)))
                continue;
            models.append(QVariantMap{{"packId", id}, {"name", pack->name.isEmpty() ? id : pack->name},
                                      {"used", used.contains(id)}, {"inProject", own.contains(id)}});
        }
        return {{"projectId", project.id}, {"name", project.name}, {"description", project.description},
                {"models", models}};
    }
    return {};
}

QString DataController::saveProject(int projectId, const QString &name, const QString &description)
{
    const auto db = sqlManager->database();
    const auto known = ProjectStore::projects(db);
    for (const ProjectStore::Project &project : known) {
        if (project.id != projectId && ProjectStore::sameName(project.name, name))
            return tr("Another project has this name");
    }
    QString error;
    if (!ProjectStore::updateProject(db, projectId, name, description, &error)) {
        qWarning() << "Project not saved:" << error;
        return tr("The project was not saved");
    }
    emit currentProjectChanged();
    return QString();
}

// Ticking brings the model into the project if it is not there; unticking only stops it, so its
// classes and boxes stay
bool DataController::setModelOfProject(int projectId, const QString &packId, bool used)
{
    if (m_projectLocked)
        return false;
    const bool own = ProjectStore::modelsOfProject(sqlManager->database(), projectId).contains(packId);
    if (used && !own && !useModel(projectId, packId, true))
        return false;
    if ((used || own) && !setModelTicked(projectId, packId, used))
        return false;
    emit projectModelChanged();
    emit objectsMapReady(classNamesOfPack(activePackId()));
    return true;
}

int DataController::classesLeavingWithModel(int projectId, const QString &packId) const
{
    return int(ProjectStore::classesLeavingWithModel(sqlManager->database(), projectId, packId, nullptr)
                   .value_or(QList<int>())
                   .size());
}

bool DataController::removeModelFromProject(int projectId, const QString &packId)
{
    if (m_projectLocked || !ProjectStore::modelsOfProject(sqlManager->database(), projectId).contains(packId)
        || !useModel(projectId, packId, false))
        return false;
    // The open project goes on with one of the models it has left
    if (projectId == currentProject())
        settleModel(projectId);
    else
        withdrawUntickedCloudRequests();
    emit projectModelChanged();
    emit objectsMapReady(classNamesOfPack(activePackId()));
    return true;
}

QVariantList DataController::projectsToKeepBoxes(int projectId) const
{
    QVariantList out;
    const auto known = ProjectStore::projects(sqlManager->database());
    for (const ProjectStore::Project &project : known) {
        if (project.id != projectId)
            out.append(QVariantMap{{"projectId", project.id}, {"name", project.name}});
    }
    return out;
}

bool DataController::deleteProject(int projectId, int moveTo)
{
    if (m_projectLocked)
        return false;
    const auto db = sqlManager->database();
    // A person is always in a project, so the last one stays
    if (ProjectStore::projects(db).size() < 2)
        return false;
    const bool wasOpen = projectId == currentProject();
    QString error;
    int joined = 0;
    if (!ProjectStore::deleteProject(db, projectId, moveTo > 0 ? std::optional<int>(moveTo) : std::nullopt, &error,
                                     nullptr, &joined)) {
        qWarning() << "Project not deleted:" << error;
        return false;
    }
    withdrawUntickedCloudRequests(); // photos of the project that wait for a cloud model stay here
    emit projectDeleted(projectId);
    if (joined > 0)
        emit boxesJoined(joined);
    // Go where the boxes went. Otherwise they may have moved into the project now shown
    if (wasOpen) {
        const QList<ProjectStore::Project> left = ProjectStore::projects(db);
        openProject(moveTo > 0 ? moveTo : left.first().id);
    } else {
        readOpenedPredictions();
        emit currentProjectChanged();
    }
    return true;
}

QString DataController::copyPhotoToProject(const QString &imagePath, int projectId)
{
    const auto [exists, fileId] = sqlManager->isFilesContainsFile(hashOfPhoto(imagePath));
    QString error;
    int joined = 0;
    if (!exists || !ProjectStore::copyPhoto(sqlManager->database(), fileId, currentProject(), projectId, &error,
                                            &joined)) {
        qWarning() << "Photo not copied:" << error;
        return tr("The photo was not copied.");
    }
    if (joined > 0)
        emit boxesJoined(joined);
    return QString();
}

QString DataController::hashOfPhoto(const QString &imagePath)
{
    // Never reads the file: hundreds of photos are asked about at once
    QString hash = getImageHashByPath(imagePath);
    if (!hash.isEmpty())
        return hash;
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    hash = cachedHashForLocalPath(localPath.isEmpty() ? imagePath : localPath);
    return hash.isEmpty() ? sqlManager->hashOfPhotoFile(imagePath) : hash;
}

bool DataController::fileStillHasHash(const QString &imagePath, const QString &hash)
{
    const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
    const QString path = localPath.isEmpty() ? imagePath : localPath;
    // A file of the same size and date is taken to be the same
    QString now = cachedHashForLocalPath(path);
    if (now.isEmpty()) {
        now = QtConcurrent::run(hashOfLocalFile, path).result();
        rememberHashForLocalPath(path, now);
    }
    // One that cannot be read is reported by what reads it next
    return now.isEmpty() || now == hash;
}

void DataController::readHashesInBackground(const QStringList &imagePaths)
{
    QStringList unread;
    for (const QString &imagePath : imagePaths) {
        const QString localPath = QQmlFile::urlToLocalFileOrQrc(imagePath);
        const QString path = localPath.isEmpty() ? imagePath : localPath;
        if (cachedHashForLocalPath(path).isEmpty())
            unread.append(path);
    }
    if (unread.isEmpty())
        return;
    QEventLoop loop;
    QFutureWatcher<QString> watcher;
    QObject::connect(&watcher, &QFutureWatcher<QString>::finished, &loop, &QEventLoop::quit);
    watcher.setFuture(QtConcurrent::mapped(unread, hashOfLocalFile));
    loop.exec();
    for (int i = 0; i < unread.size(); ++i)
        rememberHashForLocalPath(unread.at(i), watcher.future().resultAt(i));
}

int DataController::boxesInProject(const QStringList &imagePaths)
{
    int boxes = 0;
    QStringList counted;
    for (const QString &imagePath : imagePaths) {
        const QString hash = hashOfPhoto(imagePath);
        const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
        if (!exists || counted.contains(hash))
            continue;
        counted.append(hash);
        QDomDocument document;
        if (document.setContent(sqlManager->getPredictionsByFileId(fileId)))
            boxes += document.elementsByTagName(QStringLiteral("object")).count();
    }
    return boxes;
}

int DataController::boxesInAllProjects(const QStringList &imagePaths)
{
    int boxes = 0;
    QStringList counted;
    for (const QString &imagePath : imagePaths) {
        const QString hash = hashOfPhoto(imagePath);
        const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
        if (!exists || counted.contains(hash))
            continue;
        counted.append(hash);
        for (const QByteArray &annotation : sqlManager->annotationsInAllProjects(fileId)) {
            QDomDocument document;
            if (document.setContent(annotation))
                boxes += document.elementsByTagName(QStringLiteral("object")).count();
        }
    }
    return boxes;
}

bool DataController::removeFromProject(const QStringList &imagePaths, const QStringList &staying)
{
    QStringList kept;
    for (const QString &imagePath : staying)
        kept.append(hashOfPhoto(imagePath));

    m_removed.clear();
    bool done = true;
    for (const QString &imagePath : imagePaths) {
        const QString hash = hashOfPhoto(imagePath);
        const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
        if (exists && !kept.contains(hash)) {
            if (const auto removed = sqlManager->takePhotoFromProject(fileId))
                m_removed.append(*removed);
            else
                done = false;
        }
        removeOpenedFileName(imagePath);
    }
    return done;
}

int DataController::boxesOfProject(int projectId) const
{
    int boxes = 0;
    const auto counts = ProjectStore::boxCounts(sqlManager->database(), projectId);
    for (const ProjectStore::BoxCount &count : counts)
        boxes += count.boxes;
    return boxes;
}

QStringList DataController::photosOfProject() const
{
    return sqlManager->photosOfProject();
}

QVariantList DataController::photoFilterCounts() const
{
    QVariantList counts;
    for (int filter = SqlDataManager::AllPhotos; filter <= SqlDataManager::PhotosNotSent; ++filter)
        counts.append(sqlManager->countPhotos(static_cast<SqlDataManager::PhotoFilter>(filter)));
    return counts;
}

QStringList DataController::photosOfFilter(int filter) const
{
    return sqlManager->photoPaths(static_cast<SqlDataManager::PhotoFilter>(filter));
}

QVariantList DataController::photoDays(int filter) const
{
    QVariantList days;
    const auto listed = sqlManager->photoDays(static_cast<SqlDataManager::PhotoFilter>(filter));
    for (const auto &[day, count] : listed)
        days.append(QVariantMap{{QStringLiteral("day"), day}, {QStringLiteral("count"), count}});
    return days;
}

QVariantList DataController::photosOfDay(int filter, const QString &day, int offset, int limit) const
{
    QVariantList photos;
    const auto listed = sqlManager->photosOfDay(static_cast<SqlDataManager::PhotoFilter>(filter), day, offset, limit);
    for (const auto &[path, boxes] : listed)
        photos.append(QVariantMap{{QStringLiteral("path"), path}, {QStringLiteral("boxes"), boxes}});
    return photos;
}

void DataController::adoptSavedStrips()
{
    const int open = currentProject();
    if (open <= 0)
        return;
    const QString stripPrefix = QStringLiteral("openedImages");
    QSettings settings;
    settings.beginGroup(QStringLiteral("Session"));
    const QStringList keys = settings.childKeys();
    for (const QString &key : keys) {
        if (!key.startsWith(stripPrefix))
            continue;
        const int project = key.mid(stripPrefix.size() + 1).toInt();
        const QJsonArray paths = QJsonDocument::fromJson(settings.value(key).toString().toUtf8()).array();
        for (const QJsonValue &path : paths)
            sqlManager->adoptPhoto(path.toString(), project > 0 ? project : open);
        settings.remove(key);
    }
}

void DataController::forgetPhotos(const QStringList &imagePaths, const QStringList &staying)
{
    QStringList kept;
    for (const QString &imagePath : staying)
        kept.append(hashOfPhoto(imagePath));
    for (const QString &imagePath : imagePaths) {
        // By what was remembered of the file: it can no longer be read
        const QString hash = hashOfPhoto(imagePath);
        const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
        if (!exists || kept.contains(hash))
            continue;
        if (!sqlManager->forgetPhoto(fileId)) {
            qWarning() << "Photo not forgotten:" << imagePath;
            continue;
        }
        imagesPredictions.remove(hash);
        editPackOfPhoto.remove(hash);
    }
    // Nothing of an earlier removal can be given to a file that is gone
    m_removed.clear();
    m_cleared.clear();
    emit imagesPredictionsChanged();
}

bool DataController::clearAnnotations(const QStringList &imagePaths)
{
    m_cleared.clear();
    m_clearedPaths.clear();
    m_notCleared = 0;
    bool done = true;
    for (const QString &imagePath : imagePaths) {
        const QString hash = hashOfPhoto(imagePath);
        const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
        if (!exists)
            continue;
        const auto taken = sqlManager->takeBoxesOfPhoto(fileId);
        if (!taken) {
            done = false;
            ++m_notCleared;
            continue;
        }
        m_cleared.append(*taken);
        if (!taken->annotations.isEmpty())
            m_clearedPaths.append(imagePath);
        imagesPredictions.remove(hash);
        editPackOfPhoto.remove(hash);
        emit photoPackChanged(imagePath);
    }
    emit imagesPredictionsChanged();
    return done;
}

bool DataController::undoClearAnnotations()
{
    bool done = !m_cleared.isEmpty();
    int restored = 0;
    for (const RemovedPhoto &cleared : std::as_const(m_cleared)) {
        if (cleared.annotations.isEmpty())
            continue;
        // A box drawn since ends the offer for that photo: its old boxes are not put beside it
        if (sqlManager->hasAnnotation(cleared.annotations.first().value(QStringLiteral("FileID")).toInt()))
            continue;
        if (sqlManager->putPhotoBack(cleared))
            ++restored;
        else
            done = false;
    }
    done = done && restored > 0;
    m_cleared.clear();
    readOpenedPredictions();
    return done;
}

bool DataController::undoRemoveFromProject()
{
    bool done = !m_removed.isEmpty();
    for (const RemovedPhoto &removed : std::as_const(m_removed)) {
        // The photo was added again and boxed since: it is here already, and its old boxes are not
        // put beside the new ones
        if (!removed.annotations.isEmpty()
            && sqlManager->hasBoxes(removed.annotations.first().value(QStringLiteral("FileID")).toInt())) {
            continue;
        }
        if (!sqlManager->putPhotoBack(removed))
            done = false;
    }
    m_removed.clear();
    return done;
}

QStringList DataController::otherProjectsUsing(const QString &imagePath)
{
    const QString hash = hashOfPhoto(imagePath);
    const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
    return exists ? ProjectStore::otherProjectsOfPhoto(sqlManager->database(), fileId, currentProject())
                  : QStringList();
}

bool DataController::openProject(int projectId)
{
    if (m_projectLocked)
        return false;
    const auto db = sqlManager->database();
    const auto known = ProjectStore::projects(db);
    if (std::none_of(known.cbegin(), known.cend(),
                     [projectId](const ProjectStore::Project &project) { return project.id == projectId; }))
        return false;
    settleModel(projectId);
    setCurrentProject(projectId);
    return true;
}

void DataController::restoreProject()
{
    const int saved = QSettings().value(currentProjectKey).toInt();
    if (saved > 0 && openProject(saved))
        return;
    // The project of the model in use, else the first one
    const auto known = ProjectStore::projects(sqlManager->database());
    for (const ProjectStore::Project &project : known) {
        if (project.originPackId == activePackId() && openProject(project.id))
            return;
    }
    if (!known.isEmpty())
        openProject(known.first().id);
}

void DataController::setProjectLocked(bool locked)
{
    if (m_projectLocked == locked)
        return;
    m_projectLocked = locked;
    emit projectLockedChanged();
}

void DataController::setCurrentProject(int projectId)
{
    QSettings().setValue(currentProjectKey, projectId);
    if (sqlManager->project() == projectId)
        return;
    sqlManager->setProject(projectId);
    editPackOfPhoto.clear();
    // What was removed from the project left cannot be brought back from here
    m_removed.clear();
    // Each project has its own boxes of the open photos
    readOpenedPredictions();
    emit objectsMapReady(classNamesOfPack(activePackId()));
    emit currentProjectChanged();
    emit projectModelChanged();
}

void DataController::readOpenedPredictions()
{
    const QStringList hashes = openedImages.keys();
    for (const QString &hash : hashes) {
        imagesPredictions.remove(hash);
        const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
        if (!exists)
            continue;
        if (const auto stored = getPredictions(fileId))
            setImagesPredictionsByFileNameHash(hash, *stored);
    }
    emit imagesPredictionsChanged();
}

void DataController::reloadPredictions()
{
    const QStringList hashes = imagesPredictions.keys();
    for (const QString &hash : hashes) {
        const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
        if (!exists)
            continue;
        if (const auto stored = getPredictions(fileId))
            setImagesPredictionsByFileNameHash(hash, *stored);
    }
    emit imagesPredictionsChanged();
}

QList<QVariantMap> DataController::inProjectClasses(const QString &packId, const QString &modelPackId,
                                                    const QList<QVariantMap> &predictions)
{
    if (predictions.isEmpty())
        return predictions;
    const auto db = sqlManager->database();
    const ProjectStore::Packs packs = projectPacks();
    QString error;
    // Without a project the model's numbers are the only ones there are
    const auto projectId = ProjectStore::openProjectOfPack(db, packs, packId, &error);
    if (!projectId) {
        qWarning() << "No project for the pack:" << error;
        return predictions;
    }
    const QMap<int, QString> names = packs.classNames(modelPackId);
    const QMap<int, QString> modelNames = packs.modelNames(modelPackId);
    QList<QVariantMap> out;
    for (QVariantMap prediction : predictions) {
        bool ok = false;
        const QVariant reported = prediction.value(QStringLiteral("class"));
        const int modelClass = reported.toString().toInt(&ok);
        const auto classId = ok ? ProjectStore::classOfModel(db, *projectId, modelPackId, modelClass,
                                                             modelNames, names, &error)
                                : std::nullopt;
        if (classId && *classId != modelClass) {
            QVariant number(*classId);
            number.convert(reported.metaType());
            prediction.insert(QStringLiteral("class"), number);
        }
        prediction.insert(DetectionMerge::sourceKey, modelPackId);
        out.append(prediction);
    }
    // Boxes of classes deleted in the project are not wanted
    QSet<int> deleted;
    const auto classes = ProjectStore::classesOfPack(db, packId, sqlManager->project());
    for (const ProjectStore::Class &projectClass : classes) {
        if (projectClass.deleted)
            deleted.insert(projectClass.id);
    }
    out.removeIf([&deleted](const QVariantMap &prediction) {
        return deleted.contains(prediction.value(QStringLiteral("class")).toInt());
    });
    // The project may have just gained a class: the boxes about to be drawn need its name
    if (packId == activePackId())
        emit objectsMapReady(classNamesOfPack(packId));
    return out;
}

QList<QVariantMap> DataController::personsBoxes(const QString &fileHash) const
{
    // A box a person drew is certain and names no model, so it wins over what a model finds
    QList<QVariantMap> boxes = getImagesPredictionsByFileNameHash(fileHash);
    boxes.removeIf([](const QVariantMap &box) {
        return box.contains(DetectionMerge::sourceKey)
               || box.value(QStringLiteral("confidence")).toDouble() < DetectionMerge::personConfidence;
    });
    return boxes;
}

QVariantList DataController::projectModels(const QString &packId)
{
    QVariantList out;
    // A cloud pack recognises on its server alone
    const std::optional<ModelPack> own = packManager ? packManager->pack(packId) : std::nullopt;
    if (!own || own->cloud)
        return out;
    const QStringList used = ProjectStore::extraModelsOfPack(sqlManager->database(), packId, sqlManager->project());
    const QVariantList installed = packManager->packs();
    for (const QVariant &entry : installed) {
        const QString id = entry.toMap().value(QStringLiteral("id")).toString();
        const std::optional<ModelPack> pack = packManager->pack(id);
        if (id == packId || !pack || pack->cloud)
            continue;
        out.append(QVariantMap{{"packId", id}, {"name", pack->name.isEmpty() ? id : pack->name},
                               {"used", used.contains(id)}});
    }
    return out;
}

bool DataController::setProjectModel(const QString &packId, const QString &modelPackId, bool used)
{
    QString error;
    const auto db = sqlManager->database();
    const auto projectId = ProjectStore::openProjectOfPack(db, projectPacks(), packId, &error);
    if (projectId)
        return setModelOfProject(*projectId, modelPackId, used);
    qWarning() << "Models of the project not changed:" << error;
    return false;
}

bool DataController::useModel(int projectId, const QString &packId, bool used)
{
    QString error;
    QStringList joined;
    if (!ProjectStore::useModel(sqlManager->database(), projectPacks(), projectId, packId, used, &joined, &error)) {
        qWarning() << "Models of the project not changed:" << error;
        return false;
    }
    if (!joined.isEmpty())
        emit modelJoinedClasses(joined);
    if (!used)
        giveBackTicks(projectId);
    // A model that comes in ticked is under the rule a tick is: a cloud model recognises alone
    if (used && ProjectStore::tickedModelsOfProject(sqlManager->database(), projectId).contains(packId))
        setModelTicked(projectId, packId, true);
    emit projectModelChanged();
    return true;
}

QVariantMap DataController::packClassNames(const QString &packId) const
{
    QVariantMap names = packManager ? packManager->labelNames(packId) : QVariantMap();
    if (packId == bundledPackId())
        names.insert(sqlManager->fetchAllObjects());
    return names;
}

QMap<int, QString> DataController::cloudClasses() const
{
    // The server knows the classes of the built-in pack, those it has synced included
    QMap<int, QString> serverClasses;
    const QVariantMap names = packClassNames(bundledPackId());
    for (auto it = names.cbegin(); it != names.cend(); ++it)
        serverClasses.insert(it.key().toInt(), it.value().toString());
    return serverClasses;
}

QHash<int, int> DataController::cloudNumbersOf(const QList<int> &classes,
                                               const QList<ProjectStore::Class> &projectClasses) const
{
    return ProjectStore::serverNumbers(
        classes, cloudClasses(), projectClasses,
        ProjectStore::modelClassesOfPack(sqlManager->database(), bundledPackId(), sqlManager->project()));
}

QList<int> DataController::boxClassesOf(const QString &hash)
{
    ensurePredictionsLoaded(hash);
    QList<int> boxClasses;
    const QList<QVariantMap> predictions = getImagesPredictionsByFileNameHash(hash);
    for (const QVariantMap &prediction : predictions) {
        bool ok = false;
        const int number = prediction.value(QStringLiteral("class")).toString().toInt(&ok);
        boxClasses.append(ok ? number : -1);
    }
    return boxClasses;
}

QList<ProjectStore::Class> DataController::classesForCloud(const QString &hash)
{
    const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
    return ProjectStore::classesOfPhoto(sqlManager->database(), exists ? fileId : -1, photoPackIdByHash(hash),
                                        sqlManager->project());
}

QHash<int, int> DataController::cloudClassNumbers(const QString &hash)
{
    const QList<int> boxClasses = boxClassesOf(hash);
    return cloudNumbersOf(boxClasses, classesForCloud(hash));
}

QStringList DataController::classesUnknownToServer(const QString &hash)
{
    const QList<int> boxClasses = boxClassesOf(hash);
    const QList<ProjectStore::Class> projectClasses = classesForCloud(hash);
    const QHash<int, int> numbers = cloudNumbersOf(boxClasses, projectClasses);

    QStringList unknown;
    for (const int number : boxClasses) {
        if (numbers.contains(number))
            continue;
        QString name = QStringLiteral("#%1").arg(number);
        for (const ProjectStore::Class &projectClass : projectClasses) {
            if (projectClass.id == number)
                name = projectClass.name;
        }
        if (!unknown.contains(name))
            unknown.append(name);
    }
    return unknown;
}

QString DataController::photoPackId(const QString &imagePath) const
{
    return photoPackIdByHash(getImageHashByPath(imagePath));
}

QString DataController::photoPackIdByHash(const QString &hash) const
{
    if (hash.isEmpty())
        return QString();
    const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
    const auto packId = exists ? sqlManager->annotationPackId(fileId, bundledPackId()) : std::nullopt;
    // While an edit has deleted the annotation, the photo still belongs to the pack it had
    return packId ? *packId : editPackOfPhoto.value(hash);
}

QVariantMap DataController::classNamesForPhoto(const QString &imagePath, const QString &packId) const
{
    QVariantMap names = classNamesOfPack(packId);
    const QString hash = getImageHashByPath(imagePath);
    const auto [exists, fileId] = sqlManager->isFilesContainsFile(hash);
    if (hash.isEmpty() || !exists)
        return names;
    QDomDocument xmlDoc;
    if (!xmlDoc.setContent(sqlManager->getPredictionsByFileId(fileId)))
        return names;
    for (const QVariantMap &prediction : convertXmlToPredictions(xmlDoc)) {
        const QString id = prediction.value(QStringLiteral("class")).toString();
        if (!names.contains(id))
            names.insert(id, QStringLiteral("#") + id);
    }
    return names;
}

QMap<int, QString> DataController::exportNames(const QString &packId) const
{
    QMap<int, QString> names;
    const QVariantMap shown = classNamesOfPack(packId);
    for (auto it = shown.cbegin(); it != shown.cend(); ++it)
        names.insert(it.key().toInt(), it.value().toString());
    const QList<ProjectStore::Class> known =
        ProjectStore::classesOfPack(sqlManager->database(), packId, sqlManager->project());
    for (const ProjectStore::Class &projectClass : known) {
        if (!projectClass.deleted || ProjectStore::isNumberOnly(projectClass))
            continue;
        // A class renamed to the name since has it now: two numbers of one name confuse a training
        const bool taken = std::any_of(known.cbegin(), known.cend(), [&](const ProjectStore::Class &other) {
            return !other.deleted && ProjectStore::sameName(other.name, projectClass.name);
        });
        if (taken)
            names.remove(projectClass.id);
        else
            names.insert(projectClass.id, projectClass.name);
    }
    return names;
}

void DataController::exportAnnotations(const QString &destinationUrl)
{
    // The database is read here, on its own thread; the photos are read and zipped on a worker.
    // Only the photos annotated with the active pack: class ids of other packs mean other things
    const QString packId = activePackId();
    int otherPacks = 0;
    const QList<QByteArray> annotations = sqlManager->fetchAnnotationXmlOfPack(packId, bundledPackId(), &otherPacks);
    const QMap<int, QString> classNames = exportNames(packId);

    const QUrl url(destinationUrl);
    const QString destination = url.isLocalFile() ? url.toLocalFile() : destinationUrl;
    const QString zipPath = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                            + QStringLiteral("/annotations-export.zip");
    QDir().mkpath(QFileInfo(zipPath).absolutePath());

    auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this);
    connect(watcher, &QFutureWatcher<QPair<bool, QString>>::finished, this, [this, watcher]() {
        watcher->deleteLater();
        const auto [success, message] = watcher->result();
        emit annotationsExportFinished(success, message);
    });
    watcher->setFuture(QtConcurrent::run([annotations, classNames, zipPath, destination, otherPacks]() -> QPair<bool, QString> {
        const AnnotationExport::Result result = AnnotationExport::writeZip(zipPath, annotations, classNames);
        qDebug() << "exportAnnotations:" << result.images << "photos," << result.boxes << "boxes, skipped:" << result.skipped;
        if (!result.error.isEmpty())
            return {false, result.error};

        // Copied by hand: QFile::copy cannot write to a content:// URI.
        constexpr qint64 copyChunkBytes = qint64(1) << 20;
        QFile zip(zipPath);
        QFile target(destination);
        bool copied = zip.open(QIODevice::ReadOnly) && target.open(QIODevice::WriteOnly | QIODevice::Truncate);
        while (copied && !zip.atEnd()) {
            const QByteArray chunk = zip.read(copyChunkBytes);
            copied = !chunk.isEmpty() && target.write(chunk) == chunk.size();
        }
        const QString targetError = target.errorString();
        zip.close();
        target.close();
        QFile::remove(zipPath);
        if (!copied)
            return {false, QCoreApplication::translate("DataController", "Cannot write the export: %1").arg(targetError)};

        QString message = QCoreApplication::translate("DataController", "Exported %1 photos with %2 boxes")
                              .arg(result.images).arg(result.boxes);
        if (!result.skipped.isEmpty())
            message += QCoreApplication::translate("DataController", "; %1 skipped").arg(result.skipped.size());
        if (otherPacks > 0)
            message += QCoreApplication::translate("DataController", "; %1 photos annotated with other packs are not included")
                           .arg(otherPacks);
        return {true, message};
    }));
}
