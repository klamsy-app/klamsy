#ifndef EXAMPLEMATCH_H
#define EXAMPLEMATCH_H

#include <QHash>
#include <QList>
#include <QSqlDatabase>
#include <QString>

#include "examplestore.h"

// Names for a box a person drew, from the examples most like it
namespace ExampleMatch {

struct Calibration {
    double similarity;
    double chance; // that a name with this similarity is the right one
};

// What a similarity is worth, measured for one model; it comes with the model's description
struct Scale {
    double minSimilarity = 1; // below it a name is not offered
    // Rising. Similarity is not a chance: names more alike than the last point were not right
    // more often in the measurement, so no name is given a higher chance than that point's.
    QList<Calibration> chances;
};

inline constexpr int maxNames = 3;

// A class as people know it; the names come from the annotation database
struct NamedClass {
    ClassRef ref;
    QString name;
    QString projectName;
    bool hidden = false; // not offered for new boxes
};

struct Suggestion {
    NamedClass named;
    double similarity = 0;
    double chance = 0; // 0 to 1; those of one answer add up to 1 at most
};

// The classes of every project that have a name and are not deleted
QList<NamedClass> namedClasses(const QSqlDatabase &annotations);

// Up to maxNames names, those of the project's own classes first and then those of other
// projects, each part with the most alike first. Empty: nothing known is alike enough. Classes
// that point to the same entry give one name, the project's own if it has one. A name that is
// already offered, or that the project hides, is not offered from another project.
QList<Suggestion> suggest(const Fingerprint &fingerprint, const QList<ExampleStore::Example> &examples,
                          const QHash<ClassRef, int> &classObjects, const QList<NamedClass> &classes,
                          int projectId, const Scale &scale);

} // namespace ExampleMatch

#endif // EXAMPLEMATCH_H
