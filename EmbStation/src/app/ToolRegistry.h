#ifndef TOOLREGISTRY_H
#define TOOLREGISTRY_H

#include <QAbstractListModel>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

#include "ToolDescriptor.h"

class ToolRegistry : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY allToolsChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        DescriptionRole,
        CategoryRole,
        IconGlyphRole,
        QmlSourceRole,
        StatusTextRole,
        ActiveRole,
        BuiltinRole,
        EnabledRole,
        LoadedRole,
        VersionRole,
        AuthorRole,
        BackendTypeRole
    };

    explicit ToolRegistry(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_visibleIndices.size(); }
    int totalCount() const { return m_allTools.size(); }

    void registerTool(const ToolDescriptor &descriptor);
    bool unregisterTool(const QString &id);
    void updateToolStatus(const QString &id, const QString &statusText, bool active);
    bool setToolEnabled(const QString &id, bool enabled);
    void setToolLoaded(const QString &id, bool loaded);
    bool moveTool(const QString &id, int delta); // -1 up, +1 down in allTools order
    void applyToolOrder(const QStringList &orderedIds);

    const ToolDescriptor *findDescriptor(const QString &id) const;
    const QVector<ToolDescriptor> &descriptors() const { return m_allTools; }

    Q_INVOKABLE int indexOf(const QString &id) const;
    Q_INVOKABLE QString idAt(int index) const;
    Q_INVOKABLE QVariantMap toolInfo(const QString &id) const;
    Q_INVOKABLE QVariantMap toolInfoAt(int index) const;
    Q_INVOKABLE QVariantList allTools() const;
    void retranslate();

signals:
    void countChanged();
    void allToolsChanged();
    void toolStatusUpdated(const QString &id);
    void toolRemoved(const QString &id);

private:
    int allIndexOf(const QString &id) const;
    void rebuildVisibleList();
    static QVariantMap toVariantMap(const ToolDescriptor &t);

    QVector<ToolDescriptor> m_allTools;
    QVector<int> m_visibleIndices;
};

#endif // TOOLREGISTRY_H
