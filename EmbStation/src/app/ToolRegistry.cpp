#include "ToolRegistry.h"

ToolRegistry::ToolRegistry(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ToolRegistry::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_tools.size();
}

QVariant ToolRegistry::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tools.size())
        return QVariant();

    const ToolDescriptor &t = m_tools.at(index.row());
    switch (role) {
    case IdRole: return t.id;
    case NameRole: return t.name;
    case DescriptionRole: return t.description;
    case CategoryRole: return t.category;
    case IconGlyphRole: return t.iconGlyph;
    case QmlSourceRole: return t.qmlSource;
    case StatusTextRole: return t.statusText;
    case ActiveRole: return t.active;
    default: return QVariant();
    }
}

QHash<int, QByteArray> ToolRegistry::roleNames() const
{
    return {
        { IdRole, "toolId" },
        { NameRole, "name" },
        { DescriptionRole, "description" },
        { CategoryRole, "category" },
        { IconGlyphRole, "iconGlyph" },
        { QmlSourceRole, "qmlSource" },
        { StatusTextRole, "statusText" },
        { ActiveRole, "active" }
    };
}

void ToolRegistry::registerTool(const ToolDescriptor &descriptor)
{
    if (descriptor.id.trimmed().isEmpty())
        return;

    const int existing = indexOf(descriptor.id);
    if (existing >= 0) {
        m_tools[existing] = descriptor;
        emit dataChanged(index(existing), index(existing));
        return;
    }

    const int row = m_tools.size();
    beginInsertRows(QModelIndex(), row, row);
    m_tools.push_back(descriptor);
    endInsertRows();
    emit countChanged();
}

void ToolRegistry::updateToolStatus(const QString &id, const QString &statusText, bool active)
{
    const int row = indexOf(id);
    if (row < 0)
        return;

    ToolDescriptor &t = m_tools[row];
    if (t.statusText == statusText && t.active == active)
        return;

    t.statusText = statusText;
    t.active = active;
    emit dataChanged(index(row), index(row), { StatusTextRole, ActiveRole });
    emit toolStatusUpdated(id);
}

int ToolRegistry::indexOf(const QString &id) const
{
    for (int i = 0; i < m_tools.size(); ++i) {
        if (m_tools.at(i).id == id)
            return i;
    }
    return -1;
}

QString ToolRegistry::idAt(int index) const
{
    if (index < 0 || index >= m_tools.size())
        return QString();
    return m_tools.at(index).id;
}

QVariantMap ToolRegistry::toolInfo(const QString &id) const
{
    const int idx = indexOf(id);
    if (idx < 0)
        return QVariantMap();
    return toVariantMap(m_tools.at(idx));
}

QVariantMap ToolRegistry::toolInfoAt(int index) const
{
    if (index < 0 || index >= m_tools.size())
        return QVariantMap();
    return toVariantMap(m_tools.at(index));
}

QVariantMap ToolRegistry::toVariantMap(const ToolDescriptor &t)
{
    return {
        { QStringLiteral("toolId"), t.id },
        { QStringLiteral("name"), t.name },
        { QStringLiteral("description"), t.description },
        { QStringLiteral("category"), t.category },
        { QStringLiteral("iconGlyph"), t.iconGlyph },
        { QStringLiteral("qmlSource"), t.qmlSource },
        { QStringLiteral("statusText"), t.statusText },
        { QStringLiteral("active"), t.active }
    };
}
