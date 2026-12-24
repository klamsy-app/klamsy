#include <algorithm> // For std::sort

#include <QDebug>

#include "classlistmodel.h"
#include "classname.h"

ClassListModel::ClassListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ClassListModel::rowCount(const QModelIndex &parent) const
{
    // For list models only the root node (an invalid parent) should return the list's size. For all
    // other (valid) parents, rowCount() should return 0 so that it does not become a tree model.
    if (parent.isValid())
        return 0;

    return m_list.count();
}
/*
QVariant ClassListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return QVariant();

    switch (role) {
    case DoneRole:
        return QVariant(false);
    case NameRole:
        return QVariant(QStringLiteral("PMF-1"));
    default:
        break;
    }
    return QVariant();
}
*/

QVariant ClassListModel::data(const QModelIndex &index, int role) const
{
    qDebug() << "ClassListModel::data, role:" << role;
    if (!index.isValid() || index.row() < 0 || index.row() >= m_list.size())
        return QVariant();

    // Get the element from the list based on the index
    QString element = m_list.at(index.row());

    switch (role) {
    case DoneRole:
        return QVariant(false);
    case NameRole:
        return QVariant(element); // Return the element as a variant
    case ClassRole:
        return getClassForElement(element);
    default:
        break;
    }
    return QVariant();
}

QHash<int, QByteArray> ClassListModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[DoneRole] = "done";
    roles[NameRole] = "name";
    roles[ClassRole] = "class";

    return roles;
}

void ClassListModel::append(const QString &element)
{
    // Append an element to the end of the list
    beginInsertRows(QModelIndex(), m_list.size(), m_list.size());
    m_list.append(element);
    endInsertRows();
}

void ClassListModel::insert(int index, const QString &element)
{
    // Insert an element at a given index in the list
    if (index < 0 || index > m_list.size())
        return; // Invalid index
    beginInsertRows(QModelIndex(), index, index);
    m_list.insert(index, element);
    endInsertRows();
}

void ClassListModel::remove(int index)
{
    // Remove an element at a given index from the list
    if (index < 0 || index >= m_list.size())
        return; // Invalid index
    beginRemoveRows(QModelIndex(), index, index);
    m_list.removeAt(index);
    endRemoveRows();
}

void ClassListModel::clear()
{
    // Clear the list
    beginResetModel();
    m_list.clear();
    endResetModel();
}

QVariantMap ClassListModel::names() const {
    return m_names;
}

#include <QDebug>
/*
void ClassListModel::setNames(const QVariantMap &names) {
    qDebug() << "Updating ClassListModel...";
    if (m_names != names) {
        qDebug() << "Updating ClassListModel with new names.";
        m_names = names;

        // Log the new names for debugging
        qDebug() << "New names received:" << m_names;

        // First, extract keys and sort them numerically
        QList<int> sortedKeys;
        for (auto it = m_names.cbegin(); it != m_names.cend(); ++it) {
            sortedKeys.append(it.key().toInt());
        }
        //std::sort(sortedKeys.begin(), sortedKeys.end());

        // Now, use sorted keys to append values in m_list
        m_list.clear();
        for (int key : sortedKeys) {
            QString name = m_names[QString::number(key)].toString();
            m_list.append(name);
            qDebug() << "Added name to model:" << name; // Log each name added
        }

        qDebug() << "Total names in the model:" << m_list.size();

        emit namesChanged();
        refreshModel(); // Call this method to update your model view

        qDebug() << "Model updated successfully.";
    } else {
        qDebug() << "Received names are identical to the current ones. No update needed.";
    }
}
*/


void ClassListModel::setNames(const QVariantMap &names) {
    qDebug() << "Updating ClassListModel...";

    if (m_names != names) {
        m_names = names;
        qDebug() << "New names received:" << m_names;

        // Convert QVariantMap to QList<QPair<int, QString>> for sorting
        QList<QPair<int, QString>> sortableList;
        for (auto it = m_names.begin(); it != m_names.end(); ++it) {
            int classKey = it.key().toInt();
            QString name = it.value().toString();
            sortableList.append(qMakePair(classKey, name));
        }

        // Sort the list by name
        std::sort(sortableList.begin(), sortableList.end(),
                  [](const QPair<int, QString> &a, const QPair<int, QString> &b) -> bool {
                      return a.second < b.second; // Sort by the name part of the pair
                  });

        // Clear the existing list and fill with sorted names
        m_list.clear();
        for (const auto &pair : sortableList) {
            m_list.append(pair.second);
            qDebug() << "Added name to model:" << pair.second;
        }

        qDebug() << "Total names in the model:" << m_list.size();
        emit namesChanged();
        refreshModel();
    } else {
        qDebug() << "Received names are identical to the current ones. No update needed.";
    }
}

bool ClassListModel::nameIn(const QVariantMap &names, const QString &name) const
{
    return std::any_of(names.cbegin(), names.cend(), [&name](const QVariant &other) {
        return ClassName::same(other.toString(), name);
    });
}

int ClassListModel::getClassForElement(const QString &element) const {
    qDebug() << "ClassListModel::getClassForElement " << element;
    // This function needs to find the class number for a given element name
    for (auto it = m_names.constBegin(); it != m_names.constEnd(); ++it) {
        if (it.value().toString() == element) {
            return it.key().toInt();
        }
    }
    return -1; // Return an invalid class if not found
}

