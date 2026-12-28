#include "ToolRegistry.h"

#include <QCoreApplication>

namespace {
QString trTool(const QString &text)
{
    if (text.isEmpty())
        return text;
    return QCoreApplication::translate("ToolRegistry", text.toUtf8().constData());
}
} // namespace

ToolRegistry::ToolRegistry(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ToolRegistry::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_visibleIndices.size();
}

QVariant ToolRegistry::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleIndices.size())
        return QVariant();

    const ToolDescriptor &t = m_allTools.at(m_visibleIndices.at(index.row()));
    switch (role) {
    case IdRole:          return t.id;
    case NameRole:        return t.builtin ? trTool(t.name) : t.name;
    case DescriptionRole: return t.builtin ? trTool(t.description) : t.description;
    case CategoryRole:    return trTool(t.category);
    case IconGlyphRole:   return t.iconGlyph;
    case QmlSourceRole:   return t.qmlSource;
    case StatusTextRole:  return trTool(t.statusText);
    case ActiveRole:      return t.active;
    case BuiltinRole:     return t.builtin;
    case EnabledRole:     return t.enabled;
    case LoadedRole:      return t.loaded;
    case VersionRole:     return t.version;
    case AuthorRole:      return t.author;
    case BackendTypeRole: return t.backendType;
    default:              return QVariant();
    }
}

QHash<int, QByteArray> ToolRegistry::roleNames() const
{
    return {
        { IdRole,          "toolId" },
        { NameRole,        "name" },
        { DescriptionRole, "description" },
        { CategoryRole,    "category" },
        { IconGlyphRole,   "iconGlyph" },
        { QmlSourceRole,   "qmlSource" },
        { StatusTextRole,  "statusText" },
        { ActiveRole,      "active" },
        { BuiltinRole,     "builtin" },
        { EnabledRole,     "enabled" },
        { LoadedRole,      "loaded" },
        { VersionRole,     "version" },
        { AuthorRole,      "author" },
        { BackendTypeRole, "backendType" }
    };
}

int ToolRegistry::allIndexOf(const QString &id) const
{
    for (int i = 0; i < m_allTools.size(); ++i) {
        if (m_allTools.at(i).id == id)
            return i;
    }
    return -1;
}

void ToolRegistry::rebuildVisibleList()
{
    beginResetModel();
    m_visibleIndices.clear();
    m_visibleIndices.reserve(m_allTools.size());
    for (int i = 0; i < m_allTools.size(); ++i) {
        if (m_allTools.at(i).enabled)
            m_visibleIndices.push_back(i);
    }
    endResetModel();
    emit countChanged();
    emit allToolsChanged();
}

void ToolRegistry::registerTool(const ToolDescriptor &descriptor)
{
    if (descriptor.id.trimmed().isEmpty())
        return;

    const int existing = allIndexOf(descriptor.id);
    if (existing >= 0) {
        const bool wasEnabled = m_allTools[existing].enabled;
        m_allTools[existing] = descriptor;
        if (wasEnabled != descriptor.enabled) {
            rebuildVisibleList();
        } else {
            const int visRow = indexOf(descriptor.id);
            if (visRow >= 0)
                emit dataChanged(index(visRow), index(visRow));
            emit allToolsChanged();
        }
        return;
    }

    m_allTools.push_back(descriptor);
    if (descriptor.enabled) {
        const int visRow = m_visibleIndices.size();
        beginInsertRows(QModelIndex(), visRow, visRow);
        m_visibleIndices.push_back(m_allTools.size() - 1);
        endInsertRows();
        emit countChanged();
    }
    emit allToolsChanged();
}

bool ToolRegistry::unregisterTool(const QString &id)
{
    const int idx = allIndexOf(id);
    if (idx < 0)
        return false;

    m_allTools.removeAt(idx);
    rebuildVisibleList();
    emit toolRemoved(id);
    return true;
}

void ToolRegistry::updateToolStatus(const QString &id, const QString &statusText, bool active)
{
    const int allIdx = allIndexOf(id);
    if (allIdx < 0)
        return;

    ToolDescriptor &t = m_allTools[allIdx];
    if (t.statusText == statusText && t.active == active)
        return;

    t.statusText = statusText;
    t.active = active;

    const int visRow = indexOf(id);
    if (visRow >= 0)
        emit dataChanged(index(visRow), index(visRow), { StatusTextRole, ActiveRole });
    emit toolStatusUpdated(id);
}

bool ToolRegistry::setToolEnabled(const QString &id, bool enabled)
{
    const int allIdx = allIndexOf(id);
    if (allIdx < 0 || m_allTools[allIdx].enabled == enabled)
        return false;

    // Never allow hiding the last visible tool; emit allToolsChanged so UI switch snaps back
    if (!enabled && m_visibleIndices.size() <= 1) {
        emit allToolsChanged();
        return false;
    }

    m_allTools[allIdx].enabled = enabled;
    if (enabled) {
        int visPos = 0;
        while (visPos < m_visibleIndices.size() && m_visibleIndices.at(visPos) < allIdx)
            ++visPos;
        beginInsertRows(QModelIndex(), visPos, visPos);
        m_visibleIndices.insert(visPos, allIdx);
        endInsertRows();
    } else {
        const int visPos = indexOf(id);
        if (visPos >= 0) {
            beginRemoveRows(QModelIndex(), visPos, visPos);
            m_visibleIndices.removeAt(visPos);
            endRemoveRows();
        }
    }
    emit countChanged();
    emit allToolsChanged();
    return true;
}

void ToolRegistry::applyToolOrder(const QStringList &orderedIds)
{
    if (orderedIds.isEmpty() || m_allTools.size() <= 1)
        return;

    QVector<ToolDescriptor> reordered;
    reordered.reserve(m_allTools.size());
    QVector<bool> taken(m_allTools.size(), false);

    for (const QString &id : orderedIds) {
        const int idx = allIndexOf(id);
        if (idx >= 0 && !taken[idx]) {
            reordered.push_back(m_allTools.at(idx));
            taken[idx] = true;
        }
    }
    for (int i = 0; i < m_allTools.size(); ++i) {
        if (!taken[i])
            reordered.push_back(m_allTools.at(i));
    }

    bool changed = false;
    for (int i = 0; i < m_allTools.size(); ++i) {
        if (m_allTools.at(i).id != reordered.at(i).id) {
            changed = true;
            break;
        }
    }
    if (!changed)
        return;

    beginResetModel();
    m_allTools = std::move(reordered);
    m_visibleIndices.clear();
    for (int i = 0; i < m_allTools.size(); ++i) {
        if (m_allTools.at(i).enabled)
            m_visibleIndices.push_back(i);
    }
    endResetModel();
    emit countChanged();
    emit allToolsChanged();
}

void ToolRegistry::setToolLoaded(const QString &id, bool loaded)
{
    const int allIdx = allIndexOf(id);
    if (allIdx < 0 || m_allTools[allIdx].loaded == loaded)
        return;

    m_allTools[allIdx].loaded = loaded;
    const int visRow = indexOf(id);
    if (visRow >= 0)
        emit dataChanged(index(visRow), index(visRow), { LoadedRole });
    emit allToolsChanged();
}

bool ToolRegistry::moveTool(const QString &id, int delta)
{
    if (delta == 0)
        return false;
    const int idx = allIndexOf(id);
    const int target = idx + delta;
    if (idx < 0 || target < 0 || target >= m_allTools.size())
        return false;

    const bool aEnabled = m_allTools.at(idx).enabled;
    const bool bEnabled = m_allTools.at(target).enabled;
    const int v1 = aEnabled ? m_visibleIndices.indexOf(idx) : -1;
    const int v2 = bEnabled ? m_visibleIndices.indexOf(target) : -1;

    if (aEnabled && bEnabled && v1 >= 0 && v2 >= 0 && qAbs(v1 - v2) == 1) {
        const int dest = (v2 > v1) ? (v2 + 1) : v2;
        if (beginMoveRows(QModelIndex(), v1, v1, QModelIndex(), dest)) {
            m_allTools.swapItemsAt(idx, target);
            // m_visibleIndices stays sorted {min(idx,target), max(idx,target)}, matching swapped m_allTools!
            endMoveRows();
            emit allToolsChanged();
            return true;
        }
    } else if (aEnabled != bEnabled) {
        m_allTools.swapItemsAt(idx, target);
        if (v1 >= 0)
            m_visibleIndices[v1] = target;
        else if (v2 >= 0)
            m_visibleIndices[v2] = idx;
        emit allToolsChanged();
        return true;
    }

    m_allTools.swapItemsAt(idx, target);
    rebuildVisibleList();
    return true;
}

const ToolDescriptor *ToolRegistry::findDescriptor(const QString &id) const
{
    const int idx = allIndexOf(id);
    return (idx >= 0) ? &m_allTools.at(idx) : nullptr;
}

int ToolRegistry::indexOf(const QString &id) const
{
    for (int i = 0; i < m_visibleIndices.size(); ++i) {
        if (m_allTools.at(m_visibleIndices.at(i)).id == id)
            return i;
    }
    return -1;
}

QString ToolRegistry::idAt(int index) const
{
    if (index < 0 || index >= m_visibleIndices.size())
        return QString();
    return m_allTools.at(m_visibleIndices.at(index)).id;
}

QVariantMap ToolRegistry::toolInfo(const QString &id) const
{
    const int allIdx = allIndexOf(id);
    if (allIdx < 0)
        return QVariantMap();
    return toVariantMap(m_allTools.at(allIdx));
}

QVariantMap ToolRegistry::toolInfoAt(int index) const
{
    if (index < 0 || index >= m_visibleIndices.size())
        return QVariantMap();
    return toVariantMap(m_allTools.at(m_visibleIndices.at(index)));
}

QVariantList ToolRegistry::allTools() const
{
    QVariantList out;
    out.reserve(m_allTools.size());
    for (const ToolDescriptor &t : m_allTools)
        out.append(toVariantMap(t));
    return out;
}

void ToolRegistry::retranslate()
{
    if (!m_visibleIndices.isEmpty()) {
        emit dataChanged(index(0), index(m_visibleIndices.size() - 1),
                         { NameRole, DescriptionRole, CategoryRole, StatusTextRole });
    }
    emit allToolsChanged();
}

QVariantMap ToolRegistry::toVariantMap(const ToolDescriptor &t)
{
    return {
        { QStringLiteral("toolId"),      t.id },
        { QStringLiteral("name"),        t.builtin ? trTool(t.name) : t.name },
        { QStringLiteral("description"), t.builtin ? trTool(t.description) : t.description },
        { QStringLiteral("category"),    trTool(t.category) },
        { QStringLiteral("iconGlyph"),   t.iconGlyph },
        { QStringLiteral("qmlSource"),   t.qmlSource },
        { QStringLiteral("statusText"),  trTool(t.statusText) },
        { QStringLiteral("active"),      t.active },
        { QStringLiteral("builtin"),     t.builtin },
        { QStringLiteral("enabled"),     t.enabled },
        { QStringLiteral("loaded"),      t.loaded },
        { QStringLiteral("version"),     t.version },
        { QStringLiteral("author"),      t.author },
        { QStringLiteral("pluginDir"),   t.pluginDir },
        { QStringLiteral("backendType"), t.backendType }
    };
}
