#ifndef CLASSLISTMODEL_H
#define CLASSLISTMODEL_H

#include <QAbstractListModel>

class ClassListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap names READ names WRITE setNames NOTIFY namesChanged)

public:
    // Whether one of the names is this one, letter case and spacing aside
    Q_INVOKABLE bool nameIn(const QVariantMap &names, const QString &name) const;
    explicit ClassListModel(QObject *parent = nullptr);

    enum RoleNames {
        DoneRole = Qt::UserRole,
        NameRole,
        ClassRole
    };

    // Basic functionality:
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    virtual QHash<int, QByteArray> roleNames() const override;

    void append(const QString &element);
    void insert(int index, const QString &element);
    void remove(int index);
    void clear();

    QVariantMap names() const;
    void setNames(const QVariantMap &names);

private:
    QVariantMap m_names;
    QStringList m_list;

    void refreshModel() {
        beginResetModel();
        endResetModel();
    }

    int getClassForElement(const QString &element) const;
signals:
    void namesChanged();
};

class RoleNamesProvider : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int doneRole READ doneRole CONSTANT)
    Q_PROPERTY(int nameRole READ nameRole CONSTANT)
    Q_PROPERTY(int classRole READ classRole CONSTANT)

public:
    explicit RoleNamesProvider(QObject *parent = nullptr) : QObject(parent) {}

    int doneRole() const { return ClassListModel::DoneRole; }
    int nameRole() const { return ClassListModel::NameRole; }
    int classRole() const { return ClassListModel::ClassRole; }
};
#endif // CLASSLISTMODEL_H
