#ifndef JAVANATIVEUTILS_H
#define JAVANATIVEUTILS_H

#pragma once

//#define Q_OS_ANDROID

#if defined(Q_OS_ANDROID)
#include <QJniObject>
#include <QJniEnvironment>
#endif
#include <QByteArray>
#include <QBuffer>
#include <QString>
#include <QDebug>
#include <QQmlFile>
#include <QImage>

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

#include <QString>

#include "brand.h"

#if defined(Q_OS_ANDROID)
// JNI class paths from BRAND_JAVA_PACKAGE_PATH (brand.h); must match android/src and the APK.
inline constexpr char fileUtilsClass[] = BRAND_JAVA_PACKAGE_PATH "/FileUtils";
inline constexpr char fileUtilsUriConverterClass[] = BRAND_JAVA_PACKAGE_PATH "/FileUtils$UriConverter";
inline constexpr char imageSaverClass[] = BRAND_JAVA_PACKAGE_PATH "/ImageSaver";
inline constexpr char cameraHelperClass[] = BRAND_JAVA_PACKAGE_PATH "/CameraHelper";
inline constexpr char internetConnectionCheckerClass[] =
    BRAND_JAVA_PACKAGE_PATH "/InternetConnectionChecker";
inline constexpr char systemBarsClass[] = BRAND_JAVA_PACKAGE_PATH "/SystemBars";
inline constexpr char deviceOrientationClass[] = BRAND_JAVA_PACKAGE_PATH "/DeviceOrientation";
inline constexpr char splashHoldClass[] = BRAND_JAVA_PACKAGE_PATH "/SplashHold";
inline constexpr char mediaDeleteClass[] = BRAND_JAVA_PACKAGE_PATH "/MediaDelete";
#endif

// Is not used for now.
// Something wrong with paths, each time the new file is inserted to MediaStre which is not correct - there is shouldn ot be any insertion
static QString getUriForFile(const QString &filePath) {
#if defined(Q_OS_ANDROID)
    // Get the Activity object as a context
    QJniObject activity = QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    QJniObject context = activity.callObjectMethod("getApplicationContext", "()Landroid/content/Context;");

    // Convert the filePath to a Java string using QJniObject
    QJniObject jFilePath = QJniObject::fromString(filePath);

    // Call the Java method and retrieve the content URI as a string
    QJniObject javaReturnString = QJniObject::callStaticMethod<jstring>(
        fileUtilsUriConverterClass,
        "getUriForFile",
        "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",
        context.object<jobject>(),
        jFilePath.object<jstring>()
        );

    // Convert and return the result as a QString
    return javaReturnString.toString();
#endif
    return "";
}

static std::optional<QString> saveImageToGalleryByteArray(QByteArray imageData, const QString &title, bool resized = false, int imageWidth = 0, int imageHeight = 0) {

    #if defined(Q_OS_ANDROID)
    QJniObject jTitle = QJniObject::fromString(title);
    QJniObject jGalleryFolder = QJniObject::fromString(QString::fromUtf8(Brand::galleryFolder()));
    // Convert the resized flag to a JNI boolean
    jboolean jResized = static_cast<jboolean>(resized);

    // Convert imageWidth and imageHeight to JNI integers
    jint jImageWidth = static_cast<jint>(imageWidth);
    jint jImageHeight = static_cast<jint>(imageHeight);

    QJniObject activity = QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    QJniObject context = activity.callObjectMethod("getApplicationContext", "()Landroid/content/Context;");

    QJniEnvironment env;
    jbyteArray byteArray = env->NewByteArray(imageData.size());
    env->SetByteArrayRegion(byteArray, 0, imageData.size(), reinterpret_cast<const jbyte *>(imageData.constData()));

    QJniObject javaReturnString = QJniObject::callStaticMethod<jstring>(
        imageSaverClass,
        "saveImageToGallery",
        "(Landroid/content/Context;[BLjava/lang/String;ZIILjava/lang/String;)Ljava/lang/String;",
        context.object<jobject>(),
        byteArray,
        jTitle.object<jstring>(),
        jResized,
        jImageWidth,
        jImageHeight,
        jGalleryFolder.object<jstring>()
        );

    env->DeleteLocalRef(byteArray);

    QString newFilePath = javaReturnString.toString();

    if (newFilePath.isEmpty() || newFilePath.startsWith("Error")) {
        qDebug() << "Failed to save image to gallery:" << title;
        return std::nullopt;
    }

    return newFilePath;
#endif
    return "";
}

// jpegQuality is the photo's pinned upload quality (1–100). Used for resized copies; gallery
// full-size copies typically pass 100.
static std::optional<QString> saveImageToGalleryNative(const QImage &image, const QString &title,
                                                       bool resized = false, int imageWidth = 0,
                                                       int imageHeight = 0, int jpegQuality = 100)
{
    QByteArray imageData;
    QBuffer buffer(&imageData);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "JPEG", jpegQuality);

    return saveImageToGalleryByteArray(imageData, title, resized, imageWidth, imageHeight);
}

static QString getFileUtilsPicturesPath() {
#if defined(Q_OS_ANDROID)
    QJniObject activity = QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    QJniObject context = activity.callObjectMethod("getApplicationContext", "()Landroid/content/Context;");

    QJniObject javaReturnString = QJniObject::callStaticMethod<jstring>(
        fileUtilsClass,
        "getPicturesDirectoryPath",
        "(Landroid/content/Context;)Ljava/lang/String;",
        context.object<jobject>()
        );

    return javaReturnString.toString();
#endif
    return "";
}

// TODO move these methods to Java related separate clsss
static QString getPublicPicturesPath() {
#if defined(Q_OS_ANDROID)
    QJniObject javaReturnString = QJniObject::callStaticMethod<jstring>(
        fileUtilsClass,
        "getPublicPicturesDirectoryPath",
        "()Ljava/lang/String;"
        );

    return javaReturnString.toString();
#endif
    return "";
}


static Q_INVOKABLE QString getCameraResolutionsAndTypesNative() {
    #if defined(Q_OS_ANDROID)
    QJniObject activity = QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");

    if (!activity.isValid()) {
        qDebug() << "Failed to retrieve Activity";
        return QString();
    }

    QJniObject context = activity.callObjectMethod("getApplicationContext",
                                                   "()Landroid/content/Context;");
    if (!context.isValid()) {
        qDebug() << "Failed to retrieve Context";
        return QString();
    }

    QJniObject resultString = QJniObject::callStaticObjectMethod(cameraHelperClass,
                                                                 "getCameraResolutionsAndTypes",
                                                                 "(Landroid/content/Context;)Ljava/lang/String;",
                                                                 context.object());
    QString resolutionsJson = resultString.toString();
    if (resultString.isValid()) {
        qDebug() << "Supported resolutions JSON: " << resolutionsJson;
    } else {
        qDebug() << "Error fetching camera resolutions.";
    }
    return resolutionsJson;
    #endif
    return QString();
}

static Q_INVOKABLE int checkInternetConnectionNative() {
#if defined(Q_OS_ANDROID)
    QJniObject activity = QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");

    if (!activity.isValid()) {
        qDebug() << "Failed to retrieve Activity";
        return -1; // Error code for failed retrieval of Activity
    }

    QJniObject context = activity.callObjectMethod("getApplicationContext", "()Landroid/content/Context;");
    if (!context.isValid()) {
        qDebug() << "Failed to retrieve Context";
        return -1; // Error code for failed retrieval of Context
    }

    //QJniObject result = QJniObject::callStaticObjectMethod(internetConnectionCheckerClass,
    //                                                       "checkConnection",
    //                                                       "(Landroid/content/Context;)I",
    //                                                       context.object());

    jint result = QJniObject::callStaticMethod<jint>(
        internetConnectionCheckerClass, // Java class name
        "checkConnection",                       // Method name
        "(Landroid/content/Context;)I",          // Method signature
        context.object<jobject>()                // Passing context as jobject
        );

    // No need to check if result is valid since jint is a primitive type, not an object
    qDebug() << "Connection type: " << result;
    return static_cast<int>(result);
#endif
    return 0;
}


//#endif // Q_OS_ANDROID
#endif // JAVANATIVEUTILS_H
