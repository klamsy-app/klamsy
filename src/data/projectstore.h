#ifndef PROJECTSTORE_H
#define PROJECTSTORE_H

#include <functional>

#include <QMap>
#include <QSqlDatabase>
#include <QString>

// Projects in the annotation database. A project has its own list of classes, so a box's class
// number means the same whichever models the project uses.
namespace ProjectStore {

inline constexpr int schemaVersion = 1;

// What the migration needs to know about model packs
struct Packs {
    QString bundledId; // the pack of annotations that name none; empty when the build has none
    QString noPackTitle; // the name of the project of annotations made with no pack
    std::function<QString(const QString &packId)> title;
    std::function<QMap<int, QString>(const QString &packId)> classNames;
};

// Creates the project tables when they are missing and gives every annotation without a project
// the project of its model pack. The first time, the database is copied into backupDir before
// anything changes. All or nothing: on failure the database is left as it was, false is
// returned and *error says why. Running it again changes nothing.
bool migrate(QSqlDatabase db, const Packs &packs, const QString &backupDir, QString *error);

} // namespace ProjectStore

#endif // PROJECTSTORE_H
