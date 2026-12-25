#ifndef PACKMANAGER_H
#define PACKMANAGER_H

#include "modelpack.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>

#include <optional>

// The model packs the app can use and the one in use, for QML: switching a pack points the
// detector at it and is remembered across starts. Packs the user adds from a .zip live in
// installDir(). Create it after QCoreApplication's organization and application names are set.
class PackManager : public QObject
{
    Q_OBJECT
    // [{id, name, version, bundled}], the bundled pack first
    Q_PROPERTY(QVariantList packs READ packs NOTIFY packsChanged)
    Q_PROPERTY(QString activeId READ activeId NOTIFY activeChanged)
    // The active pack as packInfo(); empty when there is no pack
    Q_PROPERTY(QVariantMap active READ active NOTIFY activeChanged)
    Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)

public:
    explicit PackManager(QObject *parent = nullptr);

    // <app data>/packs
    static QString installDir();

    QVariantList packs() const;
    // Installed pack ids (bundled first), for upload-settings migration.
    QStringList packIds() const;
    QString activeId() const { return m_activeId; }
    QVariantMap active() const;
    bool importing() const { return m_importing; }

    // The key of the bundled pack, or an empty string when the app has none.
    QString bundledId() const { return m_bundledId; }
    std::optional<ModelPack> pack(const QString &id) const;

    // Makes the pack with this id the active one. Returns false if there is no such pack.
    Q_INVOKABLE bool activate(const QString &id);

    // Installs the pack in a .zip (a file path, file:// URL or Android content:// URL) on a
    // worker thread, then activates it. Emits importFinished.
    Q_INVOKABLE void importZip(const QString &url);

    // The "Add a cloud pack" wizard. answers: service, model, url, body, keyHeader, responseList,
    // name (see CloudWizard::Answers), and apiKey and allowed (the user agreed to send photos to the
    // server). Makes the pack, saves the key and the consent for it, and starts using it.
    // Returns an error message the user can read, or an empty string.
    Q_INVOKABLE QString createCloudPack(const QVariantMap &answers);

    // For the wizard: {error, host}. error is empty when the answers so far make a usable pack,
    // else says why not; host is the server's host as the consent shows it (ASCII), empty when the
    // answers are not usable.
    Q_INVOKABLE QVariantMap checkCloudAnswers(const QVariantMap &answers) const;

    // Sends one photo (a file path, file:// URL or Android content:// URL) to the server the answers
    // describe, without making a pack, to see whether the key and the model work. Needs
    // answers.allowed. Emits cloudTestFinished.
    Q_INVOKABLE void testCloudPack(const QVariantMap &answers, const QString &photoUrl);

    // Deletes an installed pack; the bundled one cannot be deleted. If it was active, the
    // first remaining pack becomes active. Returns an error message, or an empty string.
    Q_INVOKABLE QString removePack(const QString &id);

    // {"<class id>": name} of a pack, for photos annotated with a pack that is not active.
    Q_INVOKABLE QVariantMap labelNames(const QString &id) const;

    // The pack's own labels as the wizard's "Class names" text (one "id = name" per line): the
    // advanced way to edit them. Empty when it has none or there is no such pack.
    Q_INVOKABLE QString classNamesText(const QString &id) const;

    // Writes class names into an installed pack (same text rules as the cloud wizard). The
    // built-in pack cannot be changed. Returns an error the user can read, or an empty string.
    Q_INVOKABLE QString setClassNames(const QString &id, const QString &text);

    // The classes of a pack for Edit pack: each a map of classId, original (the name its server
    // gave, may be empty), alias, description, infoUrl and display (what a box shows). The list
    // holds the classes the server has named on a photo and those the pack has labels for.
    Q_INVOKABLE QVariantList classList(const QString &id) const;

    // Removes a class from the list: the server's name for it that was remembered, and the
    // pack's label for it. It comes back when the server returns it again.
    Q_INVOKABLE void forgetClass(const QString &id, int classId);

    // Forgets every class a server named on a photo, for when the model behind the endpoint was
    // replaced and has other class ids. The aliases the user wrote stay (remove them one by one).
    Q_INVOKABLE void forgetServerClasses(const QString &id);

    // Sets one class's alias, description and link (the label's name, description, infoUrl).
    // All three empty removes the label, so the class shows the server's name again. Returns an
    // error the user can read, or an empty string.
    Q_INVOKABLE QString setClassProperties(const QString &id, int classId, const QString &alias,
                                           const QString &description, const QString &infoUrl);

    // Like active, for any installed pack; empty when there is no such pack.
    Q_INVOKABLE QVariantMap packInfo(const QString &id) const;

    // Cloud packs. A pack's API key is never in the pack: it is kept per pack id so another pack
    // on the same host never reuses it. Replacing a pack clears the stored key.
    Q_INVOKABLE QString apiKey(const QString &id) const;
    Q_INVOKABLE void setApiKey(const QString &id, const QString &key);
    // Whether the user agreed to send this pack's photos to its server's host
    Q_INVOKABLE bool cloudAllowed(const QString &id) const;
    // The QSettings key that holds that consent, so a worker thread can check it again right
    // before sending (QSettings, unlike this object, may be read from any thread)
    QString cloudConsentKey(const QString &id) const;
    Q_INVOKABLE void allowCloud(const QString &id, bool allowed);
    // Remembers the class names a cloud pack's server gave, so its boxes are named without a
    // labels.json; labelNames() includes them
    void rememberClassNames(const QString &id, const QHash<int, QString> &names);

signals:
    void packsChanged();
    void cloudSettingsChanged();
    void classNamesChanged(const QString &id);
    void activeChanged();
    void importingChanged();
    void importFinished(bool success, const QString &message);
    // A model a person just added, already in use
    void packAdded(const QString &id);
    // message: what was found (class names when the server gives them) or why nothing was
    void cloudTestFinished(bool success, const QString &message);

private:
    void reload();
    void apply(const QString &id);
    // Drops a pack's consent, API key and learned class names, when it is deleted or replaced
    void forgetCloudSettings(const QString &id);
    // Moves legacy host-named keys (and an http pack's id@host key) to the pack that used them, then
    // drops the legacy group.
    void migrateHostScopedApiKeys();

    QList<ModelPack> m_packs;
    QString m_bundledId;
    QString m_activeId;
    bool m_importing = false;
    bool m_testing = false;
};

#endif // PACKMANAGER_H
