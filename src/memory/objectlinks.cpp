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
    QSet<ClassRef> covered; // one object with a class that is asked about
    for (const ExampleMatch::NamedClass &named : classes) {
        if (!ClassName::same(named.name, self->name) || covered.contains(named.ref)
            || store.areDifferent(ref, named.ref) || !store.canLink(ref, named.ref))
            continue;
        QString error;
        const QList<ClassRef> linked = store.linkedTo(named.ref, &error).value_or(QList<ClassRef>());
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
    // The box has its class whether or not the memory can be written. Naming one box does not take
    // back an earlier "these are different objects".
    if (!store.areDifferent(own, suggested.ref) && store.canLink(own, suggested.ref))
        store.link(own, suggested.ref, error);
    return classId;
}

} // namespace ObjectLinks
