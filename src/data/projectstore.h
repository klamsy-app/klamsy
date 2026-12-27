#ifndef PROJECTSTORE_H
#define PROJECTSTORE_H

#include <functional>
#include <optional>

#include <QHash>
#include <QList>
#include <QMap>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

// Projects in the annotation database. A project has its own list of classes, so a box's class
// number means the same whichever models the project uses.
namespace ProjectStore {

inline constexpr int schemaVersion = 6;
// From this version on there are only projects: the bundled model's is a person's first one
inline constexpr int firstOnlyProjectsVersion = 4;

// What the migration needs to know about model packs
struct Packs {
    QString bundledId; // the pack of annotations that name none; empty when the build has none
    QString noPackTitle; // the name of the project of annotations made with no pack
    std::function<QString(const QString &packId)> title;
    std::function<QMap<int, QString>(const QString &packId)> classNames;
    // The names the model itself gives its classes, which classNames may override with the
    // server's; when unset, classNames are the model's own
    std::function<QMap<int, QString>(const QString &packId)> modelNames = {};
    // The project a person opened: every pack then works in it, not in a project of its own
    std::optional<int> chosen = {};
    // The name of a person's first project, the one of the bundled model; when unset, a model's
    // project is made only for its boxes
    QString firstProjectName = {};
};

// Whether the database has the layout this app writes, or a newer one
bool isCurrent(QSqlDatabase db);

// Creates the project tables when they are missing and gives every annotation without a project
// the project of its model pack. The first time, the database is copied into backupDir before
// anything changes. All or nothing: on failure the database is left as it was, false is
// returned and *error says why. Running it again changes nothing.
bool migrate(QSqlDatabase db, const Packs &packs, const QString &backupDir, QString *error);

// The copy of the database that migrate() makes in backupDir
QString backupPath(const QString &backupDir);

// Whether a failed migrate() is for want of space: SQLite said so, or less is free than another
// copy of the database takes. freeBytes below zero means it is not known
bool isOutOfSpace(const QString &error, qint64 freeBytes, qint64 databaseBytes);

struct Class {
    int id = 0;
    QString name;
    bool hidden = false;   // not offered for new boxes
    bool verified = false; // named by a model pack, not added by a person
    bool deleted = false;
    bool linked = false;    // a model has a class that stands for this one
    bool relocated = false; // the model means another class by this number, or knows this one by another
    QString addedByPack;    // the pack that brought it into a list already made; empty otherwise
    bool kept = false;      // a person asked for it by name or moved boxes into it
};

struct BoxCount {
    int boxes = 0;
    int photos = 0;
};

// What a model added to a project and no person has used: classes it brought into a list already
// made, not renamed or asked for by a person since, without a box a person made, confirmed or
// moved there
struct UnusedClasses {
    QList<int> ids;
    int boxes = 0; // the model's own boxes of those classes
};
UnusedClasses unusedModelClasses(QSqlDatabase db, int projectId);

// Deletes the unused classes of a model and their boxes. All or nothing.
bool deleteUnusedModelClasses(QSqlDatabase db, int projectId, QString *error);

// {class number: model class} of the pack's project, where they differ; -1 where the class is
// no model's
QHash<int, int> modelClassesOfPack(QSqlDatabase db, const QString &packId, std::optional<int> chosen = {});

// The packs a pack's project uses beside it, in the order they were added
QStringList extraModelsOfPack(QSqlDatabase db, const QString &packId, std::optional<int> chosen = {});

// The project's class for a class a pack's model reports, as linked so far; none when the
// project has no class for it. Changes nothing
std::optional<int> projectClassOfModel(QSqlDatabase db, const QString &packId, int modelClass,
                                       std::optional<int> chosen = {});

// The packs a project recognises with, in the order they were added
QStringList modelsOfProject(QSqlDatabase db, int projectId);
// Those of them that are ticked to recognise
QStringList tickedModelsOfProject(QSqlDatabase db, int projectId);
bool setModelTicked(QSqlDatabase db, int projectId, const QString &packId, bool ticked, QString *error);
// Marks a ticked model as switched off by a cloud model, which recognises alone
bool switchOffByCloud(QSqlDatabase db, int projectId, const QString &packId, QString *error);
// The models a cloud model switched off: ticked again, or left off for good
bool settleSwitchedOff(QSqlDatabase db, int projectId, bool tickedAgain, QString *error);

// Adds a pack to a project's models or takes it out. Its links stay, so that adding it again
// brings the same classes back.
bool setExtraModel(QSqlDatabase db, int projectId, const QString &packId, bool used, QString *error);

// The model's classes that would go with it: those without boxes that no other model of the project has
std::optional<QList<int>> classesLeavingWithModel(QSqlDatabase db, int projectId, const QString &packId,
                                                  QString *error);

// Adds a model to a project, or takes it out, with its classes. Adding links or adds them at
// once; *joined gets the names of the classes a person made that the model uses from now on.
// Taking it out removes its classes that have no box, that no person asked for and that no
// other model in use stands for; they come back under their numbers when it is added again.
// All or nothing
bool useModel(QSqlDatabase db, const Packs &packs, int projectId, const QString &packId, bool used,
              QStringList *joined, QString *error);

// The project's class for a class a model reports. A project numbers its classes itself and
// links each model class to one of them: the link holds while the model keeps the name, else the
// name decides. A class of another name keeps its number and the model class gets a new one.
// Only the pack the project was made from may number a class after its own; a class another
// pack brings gets the next free number.
std::optional<int> classOfModel(QSqlDatabase db, int projectId, const QString &packId, int modelClass,
                                const QMap<int, QString> &modelNames,
                                const QMap<int, QString> &displayNames, QString *error,
                                bool markAdded = true);

// Model class numbers of a pack that stand for a class with another number, where the project
// has no class of that number
QList<int> numbersOnlyOfModel(QSqlDatabase db, const QString &packId, std::optional<int> chosen = {});

// The names a pack's class numbers are shown, exported and sent under: the pack's, as the
// project has them. modelOnly are numbersOnlyOfModel().
QMap<int, QString> shownNames(const QMap<int, QString> &packNames, const QList<Class> &projectClasses,
                              const QList<int> &modelOnly);

// A new project without models. Its classes are those copied from another project, then the
// typed ones; an empty line or a name it already has adds none. All or nothing.
std::optional<int> createProject(QSqlDatabase db, const QString &name, std::optional<int> classesFrom,
                                 QString *error, const QStringList &classNames = {});

// What ProjectModels.Ticked holds. Readers ask for "on": every other value is not ticked
namespace ModelTick {
inline constexpr int off = 0;
inline constexpr int on = 1;
inline constexpr int offByCloud = 2; // ticked again when the cloud model goes
}

struct Project {
    int id = 0;
    QString name;
    QString originPackId; // null for a project a person made
    QString description;
};

// The name and the description of a project. False for an empty name
bool updateProject(QSqlDatabase db, int projectId, const QString &name, const QString &description, QString *error);

// Removes a project with its classes. Its boxes go to the project moveTo, under its classes of
// the same names (added where it has none), or are removed when there is none. All or nothing,
// except that classes added for the boxes stay.
// classesThere, when given, is filled with the class of moveTo that each class of the boxes became.
bool deleteProject(QSqlDatabase db, int projectId, std::optional<int> moveTo, QString *error,
                   QHash<int, int> *classesThere = nullptr, int *joined = nullptr);

// Copies the boxes of a photo into another project, under its classes of the same names (added
// where it has none). The two sets of boxes are changed separately afterwards. Boxes that project
// has on the photo already are kept and joined with these.
bool copyPhoto(QSqlDatabase db, int fileId, int from, int to, QString *error, int *joined = nullptr);

// The names of the projects besides "projectId" that the photo was put into
QStringList otherProjectsOfPhoto(QSqlDatabase db, int fileId, int projectId);

// Every project, the oldest first
QList<Project> projects(QSqlDatabase db);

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
QList<Class> classesOfPhoto(QSqlDatabase db, int fileId, const QString &packId, std::optional<int> chosen = {});

// The classes of the project of a pack, deleted ones included; empty when it has none
QList<Class> classesOfPack(QSqlDatabase db, const QString &packId, std::optional<int> chosen = {});

// classNamed() in the project of a pack, which is created when there is none
std::optional<int> classNamedForPack(QSqlDatabase db, const Packs &packs, const QString &packId,
                                     const QString &name, QString *error);

// A class known by its number only, "#17": no pack and no person has named it
bool isNumberOnly(const Class &projectClass);

// Which of a photo's class numbers the server does not know: a number it has no name for, or
// one under which the project has another class, a person's or one moved from the model's
// number. Such a photo is not sent.
QList<int> unknownToServer(const QList<int> &boxClasses, const QMap<int, QString> &serverClasses,
                           const QList<Class> &projectClasses);

// The number the server knows each of a photo's classes by. modelClasses is
// modelClassesOfPack() of the server's model: the model's number is sent for a class linked to
// it under another one. A class the server does not know has no entry.
QHash<int, int> serverNumbers(const QList<int> &boxClasses, const QMap<int, QString> &serverClasses,
                              const QList<Class> &projectClasses, const QHash<int, int> &modelClasses);

} // namespace ProjectStore

#endif // PROJECTSTORE_H
