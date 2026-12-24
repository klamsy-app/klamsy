#ifndef PROJECTSTORE_H
#define PROJECTSTORE_H

#include <functional>
#include <optional>

#include <QHash>
#include <QList>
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

struct Class {
    int id = 0;
    QString name;
    bool hidden = false;   // not offered for new boxes
    bool verified = false; // named by a model pack, not added by a person
    bool deleted = false;
};

struct BoxCount {
    int boxes = 0;
    int photos = 0;
};

// A new project without models, its classes copied from another project when one is given
std::optional<int> createProject(QSqlDatabase db, const QString &name, std::optional<int> classesFrom,
                                 QString *error);

// The classes of a project that have not been deleted, by number
QList<Class> classes(QSqlDatabase db, int projectId);

// Two names are the same class when they differ only in letter case or spacing
bool sameName(const QString &first, const QString &second);

// The number of the project's class with this name, adding the class when there is none. A
// deleted class of that name comes back under its old number. The one way to give a box a class
// by name, whether it was typed or said.
std::optional<int> classNamed(QSqlDatabase db, int projectId, const QString &name, QString *error);

// False when the name is empty or another class of the project has it
bool renameClass(QSqlDatabase db, int projectId, int classId, const QString &name, QString *error);

BoxCount boxesOfClass(QSqlDatabase db, int projectId, int classId);

// boxesOfClass() of every class that has a box, reading the annotations once
QHash<int, BoxCount> boxCounts(QSqlDatabase db, int projectId);

// The project of a pack, ready to be changed: created when there is none, with the pack's
// classes and with every saved annotation in its project
std::optional<int> openProjectOfPack(QSqlDatabase db, const Packs &packs, const QString &packId, QString *error);

// Deletes a class of a project. Its boxes get the class moveTo, or are removed when there is
// none. The annotations that change count as updated now. All or nothing.
bool deleteClass(QSqlDatabase db, int projectId, int classId, std::optional<int> moveTo, QString *error);

// The classes of the project of a photo's annotation, deleted ones included. An annotation that
// has no project yet belongs to the project of its pack. packId is empty for no pack.
QList<Class> classesOfPhoto(QSqlDatabase db, int fileId, const QString &packId);

// The classes of the project of a pack, deleted ones included; empty when it has none
QList<Class> classesOfPack(QSqlDatabase db, const QString &packId);

// classNamed() in the project of a pack, which is created when there is none
std::optional<int> classNamedForPack(QSqlDatabase db, const Packs &packs, const QString &packId,
                                     const QString &name, QString *error);

// A class known by its number only, "#17": no pack and no person has named it
bool isNumberOnly(const Class &projectClass);

// Which of a photo's class numbers the server does not know: a number it has no name for, or
// one that a person's class uses in the project. Such a photo is not sent.
QList<int> unknownToServer(const QList<int> &boxClasses, const QMap<int, QString> &serverClasses,
                           const QList<Class> &projectClasses);

} // namespace ProjectStore

#endif // PROJECTSTORE_H
