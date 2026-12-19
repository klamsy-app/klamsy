#ifndef APPFEATURES_H
#define APPFEATURES_H

#include <QObject>
#include <QString>

// Feature flags for the resolved brand profile. QML binds these and never compares
// profile name strings. cloudSync is true only when the profile allows sync and a
// cloud config is bundled.
class AppFeatures : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool packEditing READ packEditing CONSTANT)
    Q_PROPERTY(bool packAdding READ packAdding CONSTANT)
    Q_PROPERTY(bool serviceMenu READ serviceMenu CONSTANT)
    Q_PROPERTY(bool logging READ logging CONSTANT)
    Q_PROPERTY(bool localExport READ localExport CONSTANT)
    Q_PROPERTY(bool cloudSync READ cloudSync CONSTANT)

public:
    struct Features {
        bool packEditing = false;
        bool packAdding = false;
        bool serviceMenu = false;
        bool logging = false;
        bool localExport = false;
        bool cloudSync = false; // profile allow-list entry (before cloud config)
    };

    static Features forProfile(const QString &profile);

    explicit AppFeatures(const QString &profile, bool cloudConfigured,
                         QObject *parent = nullptr);

    bool packEditing() const { return m_packEditing; }
    bool packAdding() const { return m_packAdding; }
    bool serviceMenu() const { return m_serviceMenu; }
    bool logging() const { return m_logging; }
    bool localExport() const { return m_localExport; }
    bool cloudSync() const { return m_cloudSync; }

private:
    bool m_packEditing = false;
    bool m_packAdding = false;
    bool m_serviceMenu = false;
    bool m_logging = false;
    bool m_localExport = false;
    bool m_cloudSync = false;
};

#endif
