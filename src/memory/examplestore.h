#ifndef EXAMPLESTORE_H
#define EXAMPLESTORE_H

#include <functional>
#include <optional>

#include <QHash>
#include <QList>
#include <QRectF>
#include <QSqlDatabase>
#include <QString>

using Fingerprint = QList<float>;

// The fingerprint scaled to length 1; none when it is empty, all zeros or not finite
std::optional<Fingerprint> unitLength(const Fingerprint &fingerprint);

// How alike two fingerprints of length 1 are: 1 the same, 0 unrelated
double similarity(const Fingerprint &first, const Fingerprint &second);

// A class of a project, by the numbers the annotation database gives them
struct ClassRef {
    int projectId = 0;
    int classId = 0;

    friend bool operator==(const ClassRef &a, const ClassRef &b)
    {
        return a.projectId == b.projectId && a.classId == b.classId;
    }
    friend size_t qHash(const ClassRef &ref, size_t seed = 0)
    {
        return qHashMulti(seed, ref.projectId, ref.classId);
    }
};

// The memory of examples: fingerprints of the objects people drew boxes around, for all projects
// together. It has a database file of its own, so nothing here can harm the annotations, and it
// holds no names: those stay in the annotation database.
//
// Every class with an example points to an entry in one shared list of objects. Classes of
// different projects that a person said are the same object point to the same entry. An example
// belongs to the class of its box, not to the entry, so it stays with its class whatever the
// class points to.
//
// Use a store from the thread that opened it. Methods return false on failure and set *error;
// the file is then as it was before the call.
class ExampleStore
{
public:
    static constexpr int schemaVersion = 1;
    // Per class and model. When there are more, the one most like the others goes.
    static constexpr int maxExamplesPerClass = 24;
    // A saved box comes back rounded, and moved off the photo's edge by up to a pixel
    static constexpr double sameBoxTolerance = 1.5;

    struct Box {
        QRectF rect;
        int classId = 0;
    };
    struct Example {
        ClassRef owner;
        Fingerprint fingerprint; // of length 1
    };

    // A saved box: the photo, the project and the rectangle it was saved with
    struct SavedBox {
        int projectId = 0;
        QString photoHash;
        QRectF rect;
    };
    // Where the boxes of a deleted project went
    struct ProjectMove {
        int projectId = 0;
        QHash<int, int> classNumbers; // {class of the deleted project: its class there}
    };

    ExampleStore();
    ~ExampleStore();
    ExampleStore(const ExampleStore &) = delete;
    ExampleStore &operator=(const ExampleStore &) = delete;

    // Opens the file, creating it when it is missing. A damaged file is renamed to
    // "<path>.damaged" and an empty memory takes its place; startedOver() then says so. A file
    // of a newer version of the app is left alone and not opened.
    bool open(const QString &path, QString *error);
    bool startedOver() const { return m_startedOver; }

    // Remembers the object in a box. What the class remembers of the same box is replaced. A photo
    // can have two boxes of different classes at one place, so when the box had another class
    // before, keepOnly() removes that example.
    bool add(const ClassRef &owner, const QString &photoHash, const QRectF &rect,
             const QString &modelId, const Fingerprint &fingerprint, QString *error);

    // Call with all boxes a photo has in a project whenever they change: examples of boxes that
    // are gone, moved or of another class now are removed. No boxes, no examples.
    bool keepOnly(int projectId, const QString &photoHash, const QList<Box> &boxes, QString *error);

    // The photo was deleted: its examples go from every project
    bool forgetPhoto(const QString &photoHash, QString *error);

    // The class was deleted. Its examples follow its boxes to the class moveTo, or go when there
    // is none. Classes of other projects keep their examples and their entry, and those it was
    // linked to keep what was said about it being a different object.
    bool forgetClass(const ClassRef &owner, std::optional<int> moveTo, QString *error);

    // The project was deleted. Its examples follow its boxes, or go when there is no moveTo; those
    // of a class that classNumbers leaves out go too. Of a box
    // both projects remember under one class the example of the other project is kept. Links and "different objects" answers are treated as in
    // forgetClass(): the classes the boxes went to are not linked by this.
    bool forgetProject(int projectId, const std::optional<ProjectMove> &moveTo, QString *error);

    // Every example of the model, the oldest first. To suggest a name for a box that is saved
    // already, leave it out: else it is compared with itself and gets the name it has.
    std::optional<QList<Example>> examples(const QString &modelId, QString *error,
                                           const std::optional<SavedBox> &leaveOut = std::nullopt) const;

    // {class: the entry it points to}, also of classes that have no example now
    std::optional<QHash<ClassRef, int>> classObjects(QString *error) const;

    // The entry the class points to; none for a class nothing is known about
    std::optional<int> objectOf(const ClassRef &ref) const;

    // Whether link() would make two classes one object: they are of different projects, are not
    // one already, at least one of them has no links yet, so that undoing one never touches
    // another, and the project of the one that joins has no class there. A person who said "these
    // are different" about these two may change their mind; a class that differs only from another
    // class of the group cannot join it, since that is not what is being answered. False too when
    // the memory cannot be read.
    bool canLink(const ClassRef &first, const ClassRef &second) const;

    // A person said that two classes of different projects are the same object: they point to
    // one entry from now on
    bool link(const ClassRef &first, const ClassRef &second, QString *error);

    // Undoes the link of a class: it gets an entry of its own and keeps its examples; the classes
    // it was linked to stay together. They count as different from now on.
    bool unlink(const ClassRef &ref, QString *error);

    // A person said that two classes are different objects, and is not asked again. A later
    // link() of the two overrules it, for all classes linked to them.
    bool setDifferent(const ClassRef &first, const ClassRef &second, QString *error);
    // True too when the memory cannot be read, so that nothing is linked then
    bool areDifferent(const ClassRef &first, const ClassRef &second) const;

    // The other classes that point to the entry of a class; none when the memory cannot be read
    std::optional<QList<ClassRef>> linkedTo(const ClassRef &ref, QString *error) const;

private:
    bool change(const std::function<bool()> &steps, QString *error);
    std::optional<int> ensureObject(const ClassRef &ref, QString *error);
    bool moveExamples(const ClassRef &from, const ClassRef &to, QString *error);
    bool dropClass(const ClassRef &owner, QString *error);
    bool dropUnusedObjects(QString *error);
    std::optional<bool> saidDifferent(const ClassRef &first, const ClassRef &second) const;
    bool markDifferent(const ClassRef &first, const ClassRef &second, QString *error);
    bool unmarkDifferent(const ClassRef &first, const ClassRef &second, QString *error);
    bool trim(const ClassRef &owner, const QString &modelId, QString *error);
    bool openFile(const QString &path, bool *damaged, QString *error);
    void close();

    QString m_connection;
    QSqlDatabase m_db;
    bool m_startedOver = false;
};

#endif // EXAMPLESTORE_H
