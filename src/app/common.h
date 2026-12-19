#ifndef COMMON_H
#define COMMON_H

#include <QStringList>

bool isVersionLessThan(const QString& v1, const QString& v2) {
    QStringList list1 = v1.split('.');
    QStringList list2 = v2.split('.');
    int count = qMax(list1.size(), list2.size());

    for (int i = 0; i < count; ++i) {
        int number1 = i < list1.size() ? list1[i].toInt() : 0;
        int number2 = i < list2.size() ? list2[i].toInt() : 0;
        if (number1 < number2)
            return true;
        if (number1 > number2)
            return false;
    }
    return false; // If all parts are equal, then v1 is not less than v2
}


#endif // COMMON_H

