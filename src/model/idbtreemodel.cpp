/*==============================================================================
 ** Copyright (C) 2026-2029 WingSummer
 **
 ** This program is free software: you can redistribute it and/or modify it
 ** under the terms of the GNU Affero General Public License as published by the
 ** Free Software Foundation, version 3.
 **
 ** This program is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License
 ** for more details.
 **
 ** You should have received a copy of the GNU Affero General Public License
 ** along with this program. If not, see <https://www.gnu.org/licenses/>.
 ** =============================================================================
 */

#include "idbtreemodel.h"

#include <algorithm>
#include <utility>

#include <QSet>
#include <QStringList>

#include "luau/luauvariableregistry.h"
#include "luau/runtime/scriptmachine.h"

namespace {
constexpr int NameColumn = 0;
constexpr int ValueColumn = 1;
constexpr int ScopeColumn = 2;

} // namespace

IDBTreeModel::IDBTreeModel(QObject *parent) : QAbstractItemModel(parent) {}

void IDBTreeModel::setRoot(LuauVariableRegistry *r, const LuauScope &scope) {
    m_showScopes = false;
    m_mergedVariables.clear();
    m_variableScopes.clear();
    m_root = r;
    m_rootScope = scope;
    refresh();
}

void IDBTreeModel::setVariableScopes(LuauVariableRegistry *registry,
                                     const LuauScope &local,
                                     const LuauScope &upvalue,
                                     const LuauScope &global) {
    beginResetModel();
    m_root = registry;
    m_rootScope = global;
    m_showScopes = true;
    m_proxyMap.clear();
    m_variableNodes.clear();
    m_variableScopes.clear();
    m_mergedVariables = LuauVariableList::create();
    if (registry) {
        for (const auto &[scope, label] :
             {qMakePair(local, tr("Local")), qMakePair(upvalue, tr("Upvalue")),
              qMakePair(global, tr("Global"))}) {
            const auto variables = registry->getVariables(scope, false);
            if (!variables) {
                continue;
            }
            for (const auto &variable : std::as_const(*variables)) {
                m_mergedVariables->append(variable);
                m_variableScopes.insert(variable.get(), label);
            }
        }
    }
    endResetModel();
}

LuauVariableList IDBTreeModel::rootVariables(bool load) const {
    return m_showScopes ? m_mergedVariables
                        : m_root->getVariables(m_rootScope, load);
}

LuauVariableList IDBTreeModel::pageVariables(const ProxyNode &page,
                                             bool load) const {
    return page.owner ? m_root->getVariables(page.scope, load)
                      : rootVariables(load);
}

void IDBTreeModel::resetRoot() {
    beginResetModel();
    m_proxyMap.clear();
    m_variableNodes.clear();
    m_mergedVariables.clear();
    m_variableScopes.clear();
    m_root = nullptr;
    m_rootScope = LuauScope();
    endResetModel();
}

void IDBTreeModel::updateScope(const LuauScope &scope) {
    m_rootScope = scope;
    refresh();
}

void IDBTreeModel::refresh() {
    beginResetModel();
    m_proxyMap.clear();
    m_variableNodes.clear();
    auto L = m_rootScope.getLuaState();
    if (m_root && L) {
        m_root->update(ScriptMachine::instance().getThreadAncestors(L));
    }
    endResetModel();
}

void IDBTreeModel::setPageSize(int s) {
    s = std::max(1, s);
    if (m_pageSize == s) {
        return;
    }

    beginResetModel();
    m_pageSize = s;
    m_proxyMap.clear();
    m_variableNodes.clear();
    endResetModel();
}

QModelIndex
IDBTreeModel::createVariableIndex(int row, int column,
                                  const QModelIndex &parent, void *payload,
                                  const LuauVariable::Ptr &variable) const {
    if (!m_showScopes) {
        return createIndex(row, column, payload);
    }
    // Table fields can share registry entries across multiple visible paths.
    const auto key = qMakePair(parent.internalId(), row);
    auto it = m_variableNodes.constFind(key);
    if (it == m_variableNodes.cend()) {
        auto node = std::make_shared<VariableNode>();
        node->parent = parent;
        node->variable = variable;
        node->payload = payload;
        it = m_variableNodes.insert(key, std::move(node));
    }
    return createIndex(row, column, it.value().get());
}

void *IDBTreeModel::nodePayload(const QModelIndex &index) const {
    auto *data = index.internalPointer();
    if (m_showScopes && data) {
        return static_cast<VariableNode *>(data)->payload;
    }
    return data;
}

QString IDBTreeModel::variablePath(const QModelIndex &index) const {
    QStringList names;
    for (auto item = index; item.isValid(); item = parent(item)) {
        auto *data = nodePayload(item);
        if (isProxy(data)) {
            names.prepend(QString::number(decodeProxy(data)->pageIndex));
        } else if (auto *variable = decodeVar(data)) {
            const auto scope = m_variableScopes.value(variable);
            names.prepend(
                QStringLiteral("%1:%2").arg(scope, variable->getName()));
        }
    }
    return names.join(QLatin1Char('/'));
}

QModelIndex IDBTreeModel::index(int row, int column,
                                const QModelIndex &parent) const {
    if (row < 0 || column < 0 || column >= columnCount(parent) || !m_root ||
        m_rootScope.getType() == LuauScope::Type::Unknown ||
        (m_showScopes && parent.column() > 0)) {
        return {};
    }

    LuauVariableList variables;
    LuauVariable::Ptr owner;
    int pageIndex = 0;

    if (!parent.isValid()) {
        variables = rootVariables(true);
    } else {
        void *ip = nodePayload(parent);
        if (!ip) {
            return {};
        }

        if (isProxy(ip)) {
            auto *proxy = decodeProxy(ip);
            if (!proxy) {
                return {};
            }
            owner = proxy->owner;
            pageIndex = proxy->pageIndex;
            variables = pageVariables(*proxy, true);
        } else {
            auto *rawOwner = decodeVar(ip);
            if (!rawOwner || !rawOwner->hasFields()) {
                return {};
            }
            owner = variableAt(parent);
            variables = m_root->getVariables(rawOwner->getScope(), true);
        }
    }

    if (!variables) {
        return {};
    }

    const int start = pageIndex * m_pageSize;
    const int total = static_cast<int>(variables->size());
    const int visibleCount = std::max(0, std::min(m_pageSize, total - start));

    if (row < visibleCount) {
        const auto &variable = variables->at(start + row);
        return createVariableIndex(row, column, parent,
                                   encodeVar(variable.get()), variable);
    }

    if (row == visibleCount && start + visibleCount < total) {
        auto proxy = owner ? getOrCreateProxy(owner, pageIndex + 1)
                           : getOrCreateProxy(m_rootScope, pageIndex + 1);
        return createVariableIndex(row, column, parent,
                                   encodeProxy(proxy.get()));
    }

    return {};
}

bool IDBTreeModel::hasChildren(const QModelIndex &parent) const {
    if (!m_root || m_rootScope.getType() == LuauScope::Type::Unknown ||
        (m_showScopes && parent.column() > 0)) {
        return false;
    }

    if (!parent.isValid()) {
        auto variables = rootVariables(true);
        return variables && !variables->isEmpty();
    }

    void *ip = nodePayload(parent);
    if (!ip) {
        return false;
    }

    if (isProxy(ip)) {
        auto *proxy = decodeProxy(ip);
        if (!proxy) {
            return false;
        }
        auto variables = pageVariables(*proxy, false);
        if (!variables) {
            return false;
        }
        return proxy->pageIndex * m_pageSize <
               static_cast<int>(variables->size());
    }

    auto *variable = decodeVar(ip);
    return variable && variable->hasContent();
}

QModelIndex IDBTreeModel::parent(const QModelIndex &child) const {
    if (!child.isValid() || !m_root) {
        return {};
    }

    if (m_showScopes) {
        auto *node = static_cast<VariableNode *>(child.internalPointer());
        return node ? node->parent : QModelIndex();
    }

    void *ip = child.internalPointer();
    if (!ip) {
        return {};
    }

    if (isProxy(ip)) {
        auto *proxy = decodeProxy(ip);
        if (!proxy || proxy->pageIndex <= 0) {
            return {};
        }

        if (proxy->pageIndex == 1) {
            if (!proxy->owner) {
                return {};
            }
            return findIndexForOwner(proxy->owner);
        }

        auto parentProxy =
            proxy->owner ? getOrCreateProxy(proxy->owner, proxy->pageIndex - 1)
                         : getOrCreateProxy(m_rootScope, proxy->pageIndex - 1);
        auto variables = pageVariables(*proxy, false);
        if (!variables) {
            return {};
        }

        const int parentStart = (proxy->pageIndex - 1) * m_pageSize;
        const int parentShow = std::max(
            0, std::min(m_pageSize,
                        static_cast<int>(variables->size()) - parentStart));
        return createIndex(parentShow, 0, encodeProxy(parentProxy.get()));
    }

    const auto location = findVariable(decodeVar(ip));
    if (!location.variable) {
        return {};
    }

    const int pageIndex = location.row / m_pageSize;
    if (pageIndex == 0) {
        if (!location.owner) {
            return {};
        }
        return findIndexForOwner(location.owner);
    }

    auto proxy = location.owner ? getOrCreateProxy(location.owner, pageIndex)
                                : getOrCreateProxy(m_rootScope, pageIndex);
    auto variables = pageVariables(*proxy, false);
    if (!variables) {
        return {};
    }

    const int parentStart = (pageIndex - 1) * m_pageSize;
    const int proxyRow =
        std::max(0, std::min(m_pageSize, static_cast<int>(variables->size()) -
                                             parentStart));
    return createIndex(proxyRow, 0, encodeProxy(proxy.get()));
}

int IDBTreeModel::rowCount(const QModelIndex &parent) const {
    if (!m_root || m_rootScope.getType() == LuauScope::Type::Unknown ||
        (m_showScopes && parent.column() > 0)) {
        return 0;
    }

    LuauVariableList variables;
    int pageIndex = 0;

    if (!parent.isValid()) {
        variables = rootVariables(true);
    } else {
        void *ip = nodePayload(parent);
        if (!ip) {
            return 0;
        }

        if (isProxy(ip)) {
            auto *proxy = decodeProxy(ip);
            if (!proxy) {
                return 0;
            }
            pageIndex = proxy->pageIndex;
            variables = pageVariables(*proxy, true);
        } else {
            auto *variable = decodeVar(ip);
            if (!variable || !variable->hasFields()) {
                return 0;
            }
            variables = m_root->getVariables(variable->getScope(), true);
        }
    }

    if (!variables) {
        return 0;
    }

    const int start = pageIndex * m_pageSize;
    const int total = static_cast<int>(variables->size());
    if (start >= total) {
        return 0;
    }

    const int visibleCount = std::min(m_pageSize, total - start);
    return visibleCount + (start + visibleCount < total ? 1 : 0);
}

int IDBTreeModel::columnCount(const QModelIndex &p) const {
    Q_UNUSED(p);
    return m_showScopes ? 3 : 2;
}

QVariant IDBTreeModel::headerData(int section, Qt::Orientation orientation,
                                  int role) const {
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal) {
        return {};
    }

    switch (section) {
    case NameColumn:
        return tr("Name");
    case ValueColumn:
        return tr("Value");
    case ScopeColumn:
        return m_showScopes ? tr("Scope") : QVariant();
    default:
        return {};
    }
}

QVariant IDBTreeModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid()) {
        return {};
    }

    void *ip = nodePayload(index);
    if (!ip) {
        return {};
    }

    if (role == Qt::UserRole) {
        return getVariableIdentifier(index);
    }

    if (role != Qt::DisplayRole && role != Qt::EditRole) {
        return {};
    }

    if (isProxy(ip)) {
        if (index.column() == NameColumn) {
            return tr("Load more...");
        }
        return {};
    }

    const auto variable = variableAt(index);
    if (!variable) {
        return {};
    }

    if (index.column() == ScopeColumn) {
        return m_variableScopes.value(variable.get());
    }
    if (index.column() == NameColumn) {
        return variable->getName();
    }
    if (index.column() == ValueColumn) {
        return variable->getValue();
    }

    return {};
}

Qt::ItemFlags IDBTreeModel::flags(const QModelIndex &idx) const {
    if (!idx.isValid()) {
        return {};
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant IDBTreeModel::getVariableIdentifier(const QModelIndex &index) const {
    if (!index.isValid()) {
        return {};
    }

    void *ip = nodePayload(index);
    if (!ip) {
        return {};
    }

    if (isProxy(ip)) {
        auto info = getProxyNodeInfo(index);
        if (!info.isValid) {
            return {};
        }
        return QStringLiteral("proxy_%1_%2_%3")
            .arg(info.ownerIdentifier)
            .arg(info.startIndex)
            .arg(info.pageIndex);
    }

    const auto variable = variableAt(index);
    if (!variable) {
        return {};
    }

    if (m_showScopes) {
        return variablePath(index);
    }
    return QStringLiteral("var_%1_%2_%3")
        .arg(variable->getScope().getKey())
        .arg(variable->getName(), variable->getType());
}

bool IDBTreeModel::isProxyNode(const QModelIndex &index) const {
    return index.isValid() && isProxy(nodePayload(index));
}

int IDBTreeModel::getPageSize() const { return m_pageSize; }

IDBTreeModel::ProxyNodeInfo
IDBTreeModel::getProxyNodeInfo(const QModelIndex &index) const {
    if (!index.isValid() || !isProxyNode(index) || !m_root) {
        return {};
    }

    auto *proxy = decodeProxy(nodePayload(index));
    if (!proxy) {
        return {};
    }

    ProxyNodeInfo info;
    info.isValid = true;
    info.pageIndex = proxy->pageIndex;
    info.startIndex = proxy->pageIndex * m_pageSize;
    info.ownerIdentifier =
        proxy->owner ? proxy->owner->getName() : proxy->scope.getName();
    if (m_showScopes) {
        info.ownerIdentifier = variablePath(index);
    }

    auto variables = pageVariables(*proxy, false);
    if (!variables) {
        info.itemCount = 0;
        return info;
    }

    const int total = static_cast<int>(variables->size());
    info.itemCount = std::max(0, std::min(m_pageSize, total - info.startIndex));
    return info;
}

QModelIndex
IDBTreeModel::findIndexForOwner(const LuauVariable::Ptr &owner) const {
    const auto location = findVariable(owner.get());
    if (!location.variable) {
        return {};
    }
    return createIndex(location.row % m_pageSize, 0, encodeVar(owner.get()));
}

LuauVariable::Ptr IDBTreeModel::variableAt(const QModelIndex &index) const {
    if (m_showScopes) {
        const auto *node =
            static_cast<const VariableNode *>(index.internalPointer());
        return node ? node->variable : LuauVariable::Ptr{};
    }
    return findVariable(decodeVar(index.internalPointer())).variable;
}

IDBTreeModel::VariableLocation
IDBTreeModel::findVariable(const LuauVariable *target) const {
    if (!target || !m_root ||
        m_rootScope.getType() == LuauScope::Type::Unknown) {
        return {};
    }

    QSet<int> visitedScopes;
    const auto locate =
        [&](const auto &self, const LuauVariableList &variables,
            const LuauVariable::Ptr &owner) -> VariableLocation {
        if (!variables) {
            return {};
        }
        for (int row = 0; row < variables->size(); ++row) {
            const auto &variable = variables->at(row);
            if (variable.get() == target) {
                return {owner, variable, row};
            }
        }
        for (const auto &variable : std::as_const(*variables)) {
            if (!variable || !variable->hasFields()) {
                continue;
            }
            const auto scope = variable->getScope();
            const auto key = scope.getKey();
            if (visitedScopes.contains(key)) {
                continue;
            }
            visitedScopes.insert(key);
            const auto found =
                self(self, m_root->getVariables(scope, false), variable);
            if (found.variable) {
                return found;
            }
        }
        return {};
    };
    return locate(locate, rootVariables(false), {});
}

std::shared_ptr<IDBTreeModel::ProxyNode>
IDBTreeModel::getOrCreateProxy(const LuauScope &scope, int pageIndex) const {
    ProxyKey key{nullptr, scope.getKey(), pageIndex};
    auto it = m_proxyMap.find(key);
    if (it != m_proxyMap.end()) {
        return it->second;
    }

    auto proxy = std::make_shared<ProxyNode>();
    proxy->scope = scope;
    proxy->pageIndex = pageIndex;
    m_proxyMap[key] = proxy;
    return proxy;
}

std::shared_ptr<IDBTreeModel::ProxyNode>
IDBTreeModel::getOrCreateProxy(const LuauVariable::Ptr &owner,
                               int pageIndex) const {
    if (!owner) {
        return getOrCreateProxy(m_rootScope, pageIndex);
    }

    ProxyKey key{owner.get(), owner->getScope().getKey(), pageIndex};
    auto it = m_proxyMap.find(key);
    if (it != m_proxyMap.end()) {
        return it->second;
    }

    auto proxy = std::make_shared<ProxyNode>();
    proxy->owner = owner;
    proxy->scope = owner->getScope();
    proxy->pageIndex = pageIndex;
    m_proxyMap[key] = proxy;
    return proxy;
}
