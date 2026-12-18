#ifndef TOOLREGISTRY_H
#define TOOLREGISTRY_H

#include <QAbstractListModel>
#include <QVariantMap>
#include <QVector>

#include "ToolDescriptor.h"

class ToolRegistry : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        DescriptionRole,
        CategoryRole,
        IconGlyphRole,
        QmlSourceRole,
        StatusTextRole,
        ActiveRole
    };

    explicit ToolRegistry(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_tools.size(); }

    void registerTool(const ToolDescriptor &descriptor);
    void updateToolStatus(const QString &id, const QString &statusText, bool active);

    Q_INVOKABLE int indexOf(const QString &id) const;
    Q_INVOKABLE QString idAt(int index) const;
    Q_INVOKABLE QVariantMap toolInfo(const QString &id) const;
    Q_INVOKABLE QVariantMap toolInfoAt(int index) const;

signals:
    void countChanged();
    void toolStatusUpdated(const QString &id);

private:
    static QVariantMap toVariantMap(const ToolDescriptor &t);
    QVector<ToolDescriptor> m_tools;
};

#endif // TOOLREGISTRY_H
