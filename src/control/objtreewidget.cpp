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
#include "objtreewidget.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QHeaderView>
#include <QTreeWidgetItemIterator>

#include "control/editor/codeinfotip.h"
#include "utilities.h"

ObjTreeWidget::ObjTreeWidget(QWidget *parent) : SearchableTreeWidget(parent) {
    Utilities::applyTreeViewProperty(this);
    setColumnCount(2);
    header()->setSortIndicator(0, Qt::AscendingOrder);
    setHeaderLabels({tr("Symbol"), tr("Declaration")});
    auto &server = LuauLanguageServer::instance();
    connect(&server, &LuauLanguageServer::sigOnInitialized, this,
            &ObjTreeWidget::refresh);
    connect(&server, &LuauLanguageServer::sigOnSymbolCatalogChanged, this,
            &ObjTreeWidget::refresh);
    connect(this, &QTreeWidget::itemExpanded, this,
            &ObjTreeWidget::populateChildren);
    connect(qApp, &QApplication::focusChanged, this,
            [this](QWidget *old, QWidget *now) {
                if (old && (old == this || isAncestorOf(old)) && now &&
                    now != this && !isAncestorOf(now)) {
                    clearSelection();
                }
            });
    refresh();
}

void ObjTreeWidget::refresh() {
    m_restore.expanded.clear();
    m_restore.selected = currentItem()
                             ? currentItem()->data(0, Qt::UserRole).toString()
                             : QString();
    for (QTreeWidgetItemIterator it(this); *it; ++it) {
        if ((*it)->isExpanded()) {
            m_restore.expanded.insert((*it)->data(0, Qt::UserRole).toString());
        }
    }
    const auto symbols = LuauLanguageServer::instance().builtinSymbols();
    setSortingEnabled(false);
    clear();
    m_symbols.entries.clear();
    m_symbols.loaded.clear();
    using Category = LuauLanguageServer::SymbolCategory;

    struct CategoryEntry {
        Category kind;
        QString id;
        QString title;
    };

    const QList<CategoryEntry> categories = {
        {Category::Standard, QStringLiteral("standard"),
         tr("Standard library")},
        {Category::Document, QStringLiteral("document"), tr("Document access")},
        {Category::Logging, QStringLiteral("logging"),
         tr("Logging and output")},
        {Category::Values, QStringLiteral("values"), tr("Value types")},
        {Category::Data, QStringLiteral("data"), tr("Data processing")},
        {Category::Services, QStringLiteral("services"), tr("Host services")},
        {Category::Network, QStringLiteral("network"), tr("Networking")},
        {Category::Qt, QStringLiteral("qt"), tr("Qt")},
        {Category::Ffi, QStringLiteral("ffi"), tr("FFI")},
        {Category::Plugins, QStringLiteral("plugins"), tr("Plugin extensions")},
    };
    for (const auto &category : categories) {
        QList<LuauLanguageServer::Symbol> members;
        for (const auto &symbol : symbols) {
            if (symbol.category == category.kind) {
                members.append(symbol);
            }
        }
        if (members.isEmpty()) {
            continue;
        }
        auto *item = new QTreeWidgetItem(this, {category.title});
        const QString identity = QStringLiteral("category:") + category.id;
        item->setData(0, Qt::UserRole, identity);
        createObjNodes(members, item);
        item->setExpanded(m_restore.expanded.contains(identity));
    }
    setSortingEnabled(true);
}

void ObjTreeWidget::populateChildren(QTreeWidgetItem *item) {
    const auto identity = item->data(0, Qt::UserRole).toString();
    if (!m_symbols.entries.contains(identity) ||
        m_symbols.loaded.contains(identity)) {
        return;
    }
    m_symbols.loaded.insert(identity);
    const auto symbol = m_symbols.entries.value(identity);
    const auto children = LuauLanguageServer::instance().symbolChildren(symbol);
    createObjNodes(children, item);
    item->setChildIndicatorPolicy(children.isEmpty()
                                      ? QTreeWidgetItem::DontShowIndicator
                                      : QTreeWidgetItem::ShowIndicator);
}

void ObjTreeWidget::createObjNodes(
    const QList<LuauLanguageServer::Symbol> &nodes, QTreeWidgetItem *parent) {
    QList<LuauLanguageServer::Symbol> rows;
    for (const auto &node : nodes) {
        if (node.overloads.size() > 1) {
            for (const auto &signature : node.overloads) {
                auto overload = node;
                overload.id +=
                    QStringLiteral("/overload:") +
                    QString::fromLatin1(
                        QCryptographicHash::hash(signature.toUtf8(),
                                                 QCryptographicHash::Sha256)
                            .toHex());
                overload.item.detail = signature;
                overload.fullDeclaration = signature;
                overload.overloads.clear();
                rows.append(std::move(overload));
            }
        } else {
            rows.append(node);
        }
    }
    for (const auto &node : rows) {
        const auto &symbol = node.item;
        const auto detail = symbol.detail.value_or(QString());
        const bool root = node.moduleRoot;
        auto item = new QTreeWidgetItem(
            parent,
            {symbol.label,
             root
                 ? (node.requiresImport
                        ? QStringLiteral("require(\"%1\")").arg(node.importPath)
                        : tr("Global"))
                 : detail});
        item->setData(0, Qt::UserRole, node.id);
        m_symbols.entries.insert(node.id, node);
        if (node.hasChildren) {
            item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        }
        const auto declaration =
            node.fullDeclaration.isEmpty() ? detail : node.fullDeclaration;
        const auto tooltip =
            symbol.documentation.value.isEmpty()
                ? declaration
                : declaration + '\n' + symbol.documentation.value;
        item->setToolTip(0, tooltip);
        item->setToolTip(1, tooltip);
        item->setIcon(0, CodeInfoTip::getDisplayIcon(symbol.kind.value_or(
                             lsp::CompletionItemKind::Missing)));
        if (symbol.deprecated) {
            auto font = item->font(0);
            font.setStrikeOut(true);
            item->setFont(0, font);
        }
        if (m_restore.expanded.contains(node.id)) {
            item->setExpanded(true);
        }
        if (m_restore.selected == node.id) {
            setCurrentItem(item);
        }
    }
}

void ObjTreeWidget::prepareSearchItem(QTreeWidgetItem *item) {
    populateChildren(item);
}

bool ObjTreeWidget::isSearchableItem(const QTreeWidgetItem *item) const {
    return m_symbols.entries.contains(item->data(0, Qt::UserRole).toString());
}
