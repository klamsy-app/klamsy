#include "systembarsinsets.h"

#include <QGuiApplication>
#include <QScreen>
#include <QtMath>

#if defined(Q_OS_ANDROID)
#include "javanativeutils.h"
#include <QJniEnvironment>
#include <QJniObject>
#endif

SystemBarsInsets::SystemBarsInsets(QObject *parent)
    : QObject(parent)
{
}

void SystemBarsInsets::refresh()
{
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

#if defined(Q_OS_ANDROID)
    QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    if (activity.isValid()) {
        if (!m_scrimsCleared) {
            QJniObject::callStaticMethod<void>(systemBarsClass, "clearBarScrims",
                                               "(Landroid/app/Activity;)V",
                                               activity.object<jobject>());
            m_scrimsCleared = true;
        }
        QJniObject array = QJniObject::callStaticObjectMethod(
            systemBarsClass,
            "systemBarInsetsPx",
            "(Landroid/app/Activity;)[I",
            activity.object<jobject>());
        if (array.isValid()) {
            QJniEnvironment env;
            jintArray jArray = array.object<jintArray>();
            const jsize count = env->GetArrayLength(jArray);
            if (count >= 4) {
                jint values[4] = {0, 0, 0, 0};
                env->GetIntArrayRegion(jArray, 0, 4, values);
                qreal dpr = 1.0;
                if (QScreen *screen = QGuiApplication::primaryScreen()) {
                    dpr = screen->devicePixelRatio();
                }
                if (dpr <= 0.0) {
                    dpr = 1.0;
                }
                left = qRound(static_cast<qreal>(values[0]) / dpr);
                top = qRound(static_cast<qreal>(values[1]) / dpr);
                right = qRound(static_cast<qreal>(values[2]) / dpr);
                bottom = qRound(static_cast<qreal>(values[3]) / dpr);
            }
        }
    }
#endif

    if (left == m_left && top == m_top && right == m_right && bottom == m_bottom) {
        return;
    }
    m_left = left;
    m_top = top;
    m_right = right;
    m_bottom = bottom;
    emit insetsChanged();
}
