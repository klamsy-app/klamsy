#include "examplematch.h"

#include <algorithm>
#include <iterator>

#include <QStringList>

#include "classname.h"
#include "projectstore.h"

namespace ExampleMatch {
namespace {

double chanceAt(double similarity, const QList<Calibration> &points)
{
    const auto next = std::find_if(points.cbegin(), points.cend(),
                                   [&](const Calibration &point) { return point.similarity >= similarity; });
    if (next == points.cend())
        return points.isEmpty() ? 0 : points.last().chance;
    if (next == points.cbegin())
        return next->chance;
    const Calibration &before = *std::prev(next);
    const double share = (similarity - before.similarity) / (next->similarity - before.similarity);
    return before.chance + share * (next->chance - before.chance);
}

// What is known about one entry
struct Object {
    double similarity = -1;            // of its most alike example, whichever class that is of
    const NamedClass *own = nullptr;   // its class in the open project
    const NamedClass *other = nullptr; // its most alike class in another project
    double otherSimilarity = -1;
};

} // namespace

QList<NamedClass> namedClasses(const QSqlDatabase &annotations)
{
    QList<NamedClass> named;
    const auto projects = ProjectStore::projects(annotations);
    for (const ProjectStore::Project &project : projects) {
        const auto classes = ProjectStore::classes(annotations, project.id);
        for (const ProjectStore::Class &projectClass : classes) {
            if (!ProjectStore::isNumberOnly(projectClass))
                named.append({{project.id, projectClass.id}, projectClass.name, project.name, projectClass.hidden});
        }
    }
    return named;
}

QList<Suggestion> suggest(const Fingerprint &fingerprint, const QList<ExampleStore::Example> &examples,
                          const QHash<ClassRef, int> &classObjects, const QList<NamedClass> &classes,
                          int projectId, const Scale &scale)
{
    const std::optional<Fingerprint> unit = unitLength(fingerprint);
    if (!unit)
        return {};

    QHash<ClassRef, const NamedClass *> byRef;
    QHash<int, Object> objects;
    QStringList hiddenNames;
    for (const NamedClass &named : classes) {
        byRef.insert(named.ref, &named);
        if (named.ref.projectId != projectId)
            continue;
        if (named.hidden)
            hiddenNames.append(named.name);
        if (const auto object = classObjects.constFind(named.ref); object != classObjects.cend())
            objects[*object].own = &named;
    }

    for (const ExampleStore::Example &example : examples) {
        const NamedClass *named = byRef.value(example.owner);
        const auto objectId = classObjects.constFind(example.owner);
        if (!named || objectId == classObjects.cend() || example.fingerprint.size() != unit->size())
            continue;
        const double alike = similarity(*unit, example.fingerprint);
        Object &object = objects[*objectId];
        object.similarity = std::max(object.similarity, alike);
        if (named->ref.projectId != projectId && alike > object.otherSimilarity) {
            object.other = named;
            object.otherSimilarity = alike;
        }
    }

    QList<Suggestion> found;
    for (const Object &object : std::as_const(objects)) {
        if (object.similarity < scale.minSimilarity)
            continue;
        const NamedClass *named = object.own ? object.own : object.other;
        const bool hidden = std::any_of(hiddenNames.cbegin(), hiddenNames.cend(), [&](const QString &name) {
            return ClassName::same(name, named->name);
        });
        if (!hidden)
            found.append({*named, object.similarity, chanceAt(object.similarity, scale.chances)});
    }
    std::sort(found.begin(), found.end(), [&](const Suggestion &a, const Suggestion &b) {
        const bool aOwn = a.named.ref.projectId == projectId;
        const bool bOwn = b.named.ref.projectId == projectId;
        if (aOwn != bOwn)
            return aOwn;
        if (a.similarity != b.similarity)
            return a.similarity > b.similarity;
        return std::pair(a.named.ref.projectId, a.named.ref.classId)
               < std::pair(b.named.ref.projectId, b.named.ref.classId);
    });

    QList<Suggestion> offered;
    double total = 0;
    for (const Suggestion &suggestion : std::as_const(found)) {
        if (offered.size() == maxNames)
            break;
        const bool repeated = std::any_of(offered.cbegin(), offered.cend(), [&](const Suggestion &earlier) {
            return ClassName::same(earlier.named.name, suggestion.named.name);
        });
        if (repeated)
            continue;
        offered.append(suggestion);
        total += suggestion.chance;
    }
    // Only one of them can be right
    if (total > 1) {
        for (Suggestion &suggestion : offered)
            suggestion.chance /= total;
    }
    return offered;
}

} // namespace ExampleMatch
