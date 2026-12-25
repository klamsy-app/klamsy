#include "objectlinks.h"

#include <algorithm>

#include <QSet>

#include "classname.h"
#include "projectstore.h"

namespace ObjectLinks {

QList<ExampleMatch::NamedClass> sameNameElsewhere(const ExampleStore &store, const ClassRef &ref,
                                                  const QList<ExampleMatch::NamedClass> &classes)
{
    const auto self = std::find_if(classes.cbegin(), classes.cend(),
                                   [&](const ExampleMatch::NamedClass &named) { return named.ref == ref; });
    if (self == classes.cend())
        return {};

    QList<ExampleMatch::NamedClass> toAsk;
    QSet<ClassRef> covered; // one object with a class that is asked about or was said to differ
    for (const ExampleMatch::NamedClass &named : classes) {
        if (!store.areDifferent(ref, named.ref))
            continue;
        const QList<ClassRef> linked = store.linkedTo(named.ref);
        covered.unite(QSet<ClassRef>(linked.cbegin(), linked.cend()));
        covered.insert(named.ref);
    }
    for (const ExampleMatch::NamedClass &named : classes) {
        if (!ClassName::same(named.name, self->name) || covered.contains(named.ref)
            || !store.canLink(ref, named.ref))
            continue;
        const QList<ClassRef> linked = store.linkedTo(named.ref);
        covered.unite(QSet<ClassRef>(linked.cbegin(), linked.cend()));
        toAsk.append(named);
    }
    return toAsk;
}

std::optional<int> take(ExampleStore &store, const QSqlDatabase &annotations, int projectId,
                        const ExampleMatch::NamedClass &suggested, QString *error)
{
    if (suggested.ref.projectId == projectId)
        return suggested.ref.classId;
    const std::optional<int> classId = ProjectStore::classNamed(annotations, projectId, suggested.name, error);
    if (!classId)
        return std::nullopt;
    const ClassRef own{projectId, *classId};
    // The box has its class whether or not the memory can be written
    if (store.canLink(own, suggested.ref))
        store.link(own, suggested.ref, error);
    return classId;
}

} // namespace ObjectLinks
