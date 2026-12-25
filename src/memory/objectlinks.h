#ifndef OBJECTLINKS_H
#define OBJECTLINKS_H

#include <optional>

#include <QList>
#include <QSqlDatabase>
#include <QString>

#include "examplematch.h"
#include "examplestore.h"

// When classes of different projects become one object. Only a person links them, by taking a
// name suggested from another project or by answering "the same object?"; nothing links by itself.
namespace ObjectLinks {

// The classes of other projects to ask "the same object?" about: they have the name of this
// class, could be linked to it, and nobody said yet that they are different. Of classes that are
// one object already, only the first.
QList<ExampleMatch::NamedClass> sameNameElsewhere(const ExampleStore &store, const ClassRef &ref,
                                                  const QList<ExampleMatch::NamedClass> &classes);

// A person took a suggested name for a box in a project. Returns the project's class for the box:
// the suggested one, or for a name from another project the class of that name, added when there
// is none and linked to the suggested one. A class whose links rule this one out, or that a
// person said is a different object, gets the box without the link.
std::optional<int> take(ExampleStore &store, const QSqlDatabase &annotations, int projectId,
                        const ExampleMatch::NamedClass &suggested, QString *error);

} // namespace ObjectLinks

#endif // OBJECTLINKS_H
