#ifndef EXAMPLEMATCH_H
#define EXAMPLEMATCH_H

#include <QHash>
#include <QList>
#include <QSqlDatabase>
#include <QString>

#include "examplestore.h"

// Names for a box a person drew, from the examples most like it.
//
// An object scores the mean similarity of its closest examples, up to three. The confidence in a
// name is the similarity of the closest example of all, plus how far the name's score is ahead of
// the best other name; for a name that is not ahead, less how far it is behind the first.
namespace ExampleMatch {

struct Calibration {
    double confidence;
    double chance; // that a name with this confidence is the right one
};

// What a confidence is worth, measured for one model; it comes with the model's description
struct Scale {
    double minConfidence = 1;      // the first name has less: no names, the object is not known
    double minOtherConfidence = 1; // a second or third name with less is left out
    // How much higher the chance of another project's best name must be than that of the open
    // project's third, to take its place
    double otherProjectLead = 1;
    // Both rising. Names after the first are right far less often at the same confidence. No name
    // is given a higher chance than the last point's.
    QList<Calibration> chances;
    QList<Calibration> otherChances;
};

inline constexpr int examplesPerScore = 3; // fewer when an object has fewer
inline constexpr int maxNames = 3;
inline constexpr int ownNamesFirst = 2; // places another project's name never takes

// A class as people know it; the names come from the annotation database
struct NamedClass {
    ClassRef ref;
    QString name;
    QString projectName;
    bool hidden = false; // not offered for new boxes
};

struct Suggestion {
    NamedClass named;
    double confidence = 0;
    double chance = 0; // 0 to 1; those of one answer add up to 1 at most
};

// The classes of every project that have a name and are not deleted
QList<NamedClass> namedClasses(const QSqlDatabase &annotations);

// Up to maxNames names, those of the project's own classes first and then those of other
// projects, each part with the most confident first. The third own name gives way to another
// project's best name that is clearly likelier (Scale::otherProjectLead); places the project has
// no name for go to other projects. Empty: nothing known is alike enough.
// Classes that point to the same entry are one object, under the project's own name if it has
// one. Classes of the same name count as one name, and it is the project's own class when there is
// one, since a box with that name gets that class. Names the project hides are not offered.
QList<Suggestion> suggest(const Fingerprint &fingerprint, const QList<ExampleStore::Example> &examples,
                          const QHash<ClassRef, int> &classObjects, const QList<NamedClass> &classes,
                          int projectId, const Scale &scale);

} // namespace ExampleMatch

#endif // EXAMPLEMATCH_H
