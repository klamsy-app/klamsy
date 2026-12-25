#include "examplematch.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <numeric>
#include <tuple>

#include "classname.h"
#include "projectstore.h"

namespace ExampleMatch {
namespace {

double chanceAt(double confidence, const QList<Calibration> &points)
{
    const auto next = std::find_if(points.cbegin(), points.cend(),
                                   [&](const Calibration &point) { return point.confidence >= confidence; });
    if (next == points.cend())
        return points.isEmpty() ? 0 : points.last().chance;
    if (next == points.cbegin())
        return next->chance;
    const Calibration &before = *std::prev(next);
    const double share = (confidence - before.confidence) / (next->confidence - before.confidence);
    return before.chance + share * (next->chance - before.chance);
}

// What is known about one entry
struct Object {
    std::array<double, examplesPerScore> closest{}; // similarities, the highest first
    int examples = 0;                               // how many of them there are
    const NamedClass *own = nullptr;                // its class in the open project
    const NamedClass *other = nullptr;              // its most alike class in another project
    double otherSimilarity = 0;

    void add(double similarity)
    {
        for (int i = 0; i < examplesPerScore; ++i) {
            if (i == examples) {
                closest[size_t(i)] = similarity;
                ++examples;
                return;
            }
            if (similarity > closest[size_t(i)])
                std::swap(similarity, closest[size_t(i)]);
        }
    }

    double score() const { return std::accumulate(closest.cbegin(), closest.cbegin() + examples, 0.0) / examples; }
};

// The objects of one name
struct Name {
    const NamedClass *named;
    double score;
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
    for (const NamedClass &named : classes) {
        byRef.insert(named.ref, &named);
        if (named.ref.projectId != projectId)
            continue;
        if (const auto object = classObjects.constFind(named.ref); object != classObjects.cend())
            objects[*object].own = &named;
    }

    double closest = -1;
    for (const ExampleStore::Example &example : examples) {
        const NamedClass *named = byRef.value(example.owner);
        const auto objectId = classObjects.constFind(example.owner);
        if (!named || objectId == classObjects.cend() || example.fingerprint.size() != unit->size())
            continue;
        const double alike = similarity(*unit, example.fingerprint);
        closest = std::max(closest, alike);
        Object &object = objects[*objectId];
        object.add(alike);
        if (named->ref.projectId != projectId && (!object.other || alike > object.otherSimilarity)) {
            object.other = named;
            object.otherSimilarity = alike;
        }
    }

    // Two classes of a project can have one name. The one that stands for it is offered at all,
    // then is the most alike, then comes first
    const auto standing = [&](const NamedClass *named) {
        const auto objectId = classObjects.constFind(named->ref);
        const Object object = objectId == classObjects.cend() ? Object{} : objects.value(*objectId);
        return std::tuple(!named->hidden, object.examples > 0, object.examples > 0 ? object.score() : 0);
    };
    QHash<QString, const NamedClass *> ownNames;
    for (const NamedClass &named : classes) {
        if (named.ref.projectId != projectId)
            continue;
        const NamedClass *&chosen = ownNames[ClassName::tidied(named.name).toCaseFolded()];
        if (!chosen || standing(&named) > standing(chosen))
            chosen = &named;
    }

    // One name is one choice for the person, so two objects of a name do not compete: else a class
    // two projects have would never be ahead of itself
    QHash<QString, Name> byName;
    for (const Object &object : std::as_const(objects)) {
        if (object.examples == 0)
            continue;
        const NamedClass *named = object.own ? object.own : object.other;
        const QString key = ClassName::tidied(named->name).toCaseFolded();
        named = ownNames.value(key, named);
        const Name name{named, object.score()};
        const auto known = byName.find(key);
        if (known == byName.end())
            byName.insert(key, name);
        else if (std::tuple(-name.score, named->ref.projectId) < std::tuple(-known->score, known->named->ref.projectId))
            *known = name;
    }
    QList<Name> names = byName.values();
    if (names.isEmpty())
        return {};
    std::sort(names.begin(), names.end(), [](const Name &a, const Name &b) {
        return std::tuple(-a.score, a.named->ref.projectId, a.named->ref.classId)
               < std::tuple(-b.score, b.named->ref.projectId, b.named->ref.classId);
    });

    const double first = names.first().score;
    // With nothing to compare it to, a name is not ahead of anything
    const double lead = names.size() > 1 ? first - names[1].score : 0;
    if (closest + lead < scale.minConfidence)
        return {};
    QList<Suggestion> found;
    for (const Name &name : std::as_const(names)) {
        const bool isFirst = &name == &names.constFirst();
        const double confidence = closest + (isFirst ? lead : name.score - first);
        if (!isFirst && confidence < scale.minOtherConfidence)
            break;
        // It took part above: that a box is most like a hidden class speaks against the others
        if (name.named->hidden && name.named->ref.projectId == projectId)
            continue;
        found.append({*name.named, confidence, chanceAt(confidence, isFirst ? scale.chances : scale.otherChances)});
    }
    const auto others = std::stable_partition(found.begin(), found.end(), [&](const Suggestion &suggestion) {
        return suggestion.named.ref.projectId == projectId;
    });
    const qsizetype own = std::distance(found.begin(), others);
    if (own > ownNamesFirst && own < found.size()
        && found[own].chance - found[ownNamesFirst].chance >= scale.otherProjectLead)
        found.remove(ownNamesFirst, own - ownNamesFirst);
    found = found.first(std::min(found.size(), qsizetype(maxNames)));

    // Only one of them can be right
    const double total = std::accumulate(found.cbegin(), found.cend(), 0.0, [](double sum, const Suggestion &suggestion) {
        return sum + suggestion.chance;
    });
    if (total > 1) {
        for (Suggestion &suggestion : found)
            suggestion.chance /= total;
    }
    return found;
}

} // namespace ExampleMatch
