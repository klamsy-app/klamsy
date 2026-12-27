#ifndef APPFEATURES_H
#define APPFEATURES_H

#include <QObject>
#include <QString>

// What the brand gives besides its profile: whether packs may recognise on a server, and which
// services of its cloud have an address in cloud-config.json.
struct BrandServices
{
    bool cloudPacks = true;
    bool backup = true;
    bool classList = true;
    bool userSettings = true;
    bool log = true;
    bool ownTargets = true; // an upload target that needs no cloud of ours
};

// Feature flags for the resolved brand profile. QML binds these and never compares
// profile name strings. cloudSync is our own cloud: true only when the profile allows it
// and a cloud config is bundled. sending is any upload, and also holds without a cloud
// config when the brand allows a target that runs on the person's own key.
class AppFeatures : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool packEditing READ packEditing CONSTANT)
    Q_PROPERTY(bool packAdding READ packAdding CONSTANT)
    Q_PROPERTY(bool serviceMenu READ serviceMenu CONSTANT)
    Q_PROPERTY(bool logging READ logging CONSTANT)
    Q_PROPERTY(bool localExport READ localExport CONSTANT)
    Q_PROPERTY(bool cloudSync READ cloudSync CONSTANT)
    Q_PROPERTY(bool sending READ sending CONSTANT)
    Q_PROPERTY(bool cloudPackAdding READ cloudPackAdding CONSTANT)
    Q_PROPERTY(bool backupUpload READ backupUpload CONSTANT)
    Q_PROPERTY(bool classListSync READ classListSync CONSTANT)
    Q_PROPERTY(bool settingsSync READ settingsSync CONSTANT)
    Q_PROPERTY(bool logUpload READ logUpload CONSTANT)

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
                         QObject *parent = nullptr, const BrandServices &services = {});

    bool packEditing() const { return m_packEditing; }
    bool packAdding() const { return m_packAdding; }
    bool serviceMenu() const { return m_serviceMenu; }
    bool logging() const { return m_logging; }
    bool localExport() const { return m_localExport; }
    bool cloudSync() const { return m_cloudSync; }
    bool sending() const { return m_sending; }
    bool cloudPackAdding() const { return m_packAdding && m_services.cloudPacks; }
    bool backupUpload() const { return m_cloudSync && m_services.backup; }
    bool classListSync() const { return m_cloudSync && m_services.classList; }
    bool settingsSync() const { return m_cloudSync && m_services.userSettings; }
    bool logUpload() const { return m_cloudSync && m_logging && m_services.log; }

private:
    bool m_packEditing = false;
    bool m_packAdding = false;
    bool m_serviceMenu = false;
    bool m_logging = false;
    bool m_localExport = false;
    bool m_cloudSync = false;
    bool m_sending = false;
    BrandServices m_services;
};

#endif
