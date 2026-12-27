#ifndef CLASSNAME_H
#define CLASSNAME_H

#include <QString>

// Class names as people type them
namespace ClassName {

inline QString tidied(const QString &name)
{
    return name.normalized(QString::NormalizationForm_C).simplified();
}

// Two names are the same class when they differ only in letter case or spacing
inline bool same(const QString &first, const QString &second)
{
    return tidied(first).toCaseFolded() == tidied(second).toCaseFolded();
}

} // namespace ClassName

#endif // CLASSNAME_H
