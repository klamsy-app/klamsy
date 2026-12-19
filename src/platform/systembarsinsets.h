#ifndef SYSTEMBARSINSETS_H
#define SYSTEMBARSINSETS_H

#include <QObject>

// Device-independent system-bar / cutout margins for QML layout. On Android these
// come from WindowInsets; elsewhere they stay zero.
class SystemBarsInsets : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int left READ left NOTIFY insetsChanged)
    Q_PROPERTY(int top READ top NOTIFY insetsChanged)
    Q_PROPERTY(int right READ right NOTIFY insetsChanged)
    Q_PROPERTY(int bottom READ bottom NOTIFY insetsChanged)

public:
    explicit SystemBarsInsets(QObject *parent = nullptr);

    int left() const { return m_left; }
    int top() const { return m_top; }
    int right() const { return m_right; }
    int bottom() const { return m_bottom; }

    Q_INVOKABLE void refresh();

signals:
    void insetsChanged();

private:
    int m_left = 0;
    int m_top = 0;
    int m_right = 0;
    int m_bottom = 0;
    bool m_scrimsCleared = false;
};

#endif // SYSTEMBARSINSETS_H
