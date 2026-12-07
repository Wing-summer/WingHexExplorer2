/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
**
** This program is free software: you can redistribute it and/or modify it under
** the terms of the GNU Affero General Public License as published by the Free
** Software Foundation, version 3.
**
** This program is distributed in the hope that it will be useful, but WITHOUT
** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
** FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
** details.
**
** You should have received a copy of the GNU Affero General Public License
** along with this program. If not, see <https://www.gnu.org/licenses/>.
** =============================================================================
*/

#include "thememanager.h"

#include <QApplication>
#include <QFile>
#include <QMetaEnum>
#include <QStyleFactory>
#include <QStyleHints>

#include "themeiconstyle.h"
#include "themestylesheet.h"

namespace {

QString readStyleSheet(ThemeManager::Theme theme) {
    const auto directory = theme == ThemeManager::Theme::Dark
                               ? QStringLiteral("dark")
                               : QStringLiteral("light");
    QFile sheet(QStringLiteral(":/") + directory +
                QStringLiteral("/stylesheet.qss"));
    if (!sheet.open(QFile::ReadOnly | QFile::Text)) {
        qWarning("Cannot load the application theme stylesheet");
        return {};
    }
    return QString::fromUtf8(sheet.readAll());
}

} // namespace

ThemeManager::ThemeManager() {
    connect(qApp->styleHints(), &QStyleHints::colorSchemeChanged, this,
            [this](Qt::ColorScheme scheme) {
                if (m_requestedTheme == Theme::System) {
                    applyTheme(scheme == Qt::ColorScheme::Dark ? Theme::Dark
                                                               : Theme::Light);
                }
            });
}

ThemeManager::~ThemeManager() = default;

ThemeManager &ThemeManager::instance() {
    static ThemeManager manager;
    return manager;
}

void ThemeManager::setTheme(Theme theme) {
    if (theme != Theme::System && theme != Theme::Dark &&
        theme != Theme::Light) {
        return;
    }

    m_requestedTheme = theme;
    if (theme == Theme::System) {
        theme = qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark
                    ? Theme::Dark
                    : Theme::Light;
    }
    applyTheme(theme);
}

void ThemeManager::applyTheme(Theme theme) {
    if (m_initialized && m_theme == theme) {
        return;
    }
    const QString directory =
        theme == Theme::Dark ? QStringLiteral("dark") : QStringLiteral("light");
    auto styleSheet = readStyleSheet(theme);
    if (styleSheet.isEmpty()) {
        return;
    }
    const auto settings = ThemeStyleSheet::extractSettings(styleSheet);
    const QString iconPrefix =
        QStringLiteral(":/") + directory + QStringLiteral("/standard-icons/");
    auto *proxy = static_cast<ThemeProxyStyle *>(m_themeStyle.data());
    if (!proxy) {
#ifdef Q_OS_WIN
        proxy = new ThemeProxyStyle(
            QStyleFactory::create(QStringLiteral("windowsvista")));
#else
        proxy = new ThemeProxyStyle(
            QStyleFactory::create(QStringLiteral("fusion")));
#endif
        proxy->setIcons(settings.standardIcons, iconPrefix);
        m_themeStyle = proxy;
        qApp->setStyle(proxy);
    } else {
        proxy->setIcons(settings.standardIcons, iconPrefix);
    }
    m_theme = theme;
    m_iconColors = settings.iconColors;
    ++m_iconCacheRevision;
    m_initialized = true;
    m_icons.clear();
    m_data.clear();
    m_pixmaps.clear();
    m_resourceData.clear();

    auto palette = qApp->style()->standardPalette();
    for (auto it = settings.paletteColors.cbegin();
         it != settings.paletteColors.cend(); ++it) {
        palette.setColor(it.key(), it.value());
    }
    qApp->setPalette(palette);
    if (m_styleSheetDeferred) {
        m_pendingStyleSheet = styleSheet;
        m_styleSheetPending = true;
    } else {
        qApp->setStyleSheet(styleSheet);
    }
    Q_EMIT sigOnThemeChanged(theme);
    for (auto &widget : QApplication::allWidgets()) {
        widget->update();
    }
}

void ThemeManager::setStyleSheetDeferred(bool deferred) {
    m_styleSheetDeferred = deferred;
    if (!deferred && m_styleSheetPending) {
        m_styleSheetPending = false;
        ++m_iconCacheRevision;
        qApp->setStyleSheet(m_pendingStyleSheet);
        m_pendingStyleSheet.clear();
    }
}

quint64 ThemeManager::iconCacheRevision() const { return m_iconCacheRevision; }

QString ThemeManager::currentStyleSheet() const {
    return m_styleSheetPending ? m_pendingStyleSheet : qApp->styleSheet();
}

ThemeManager::Theme ThemeManager::currentTheme() const { return m_theme; }

ThemeManager::Theme ThemeManager::requestedTheme() const {
    return m_requestedTheme;
}

QList<ThemeManager::StandardIcon> ThemeManager::standardIcons() {
    QList<StandardIcon> result;
    const auto meta = QMetaEnum::fromType<StandardIcon>();
    result.reserve(meta.keyCount() - 1);
    for (int i = 0; i < meta.keyCount(); ++i) {
        const auto id = StandardIcon(meta.value(i));
        if (id != StandardIcon::None) {
            result.append(id);
        }
    }
    return result;
}

QString ThemeManager::iconResource(StandardIcon icon) const {
    const auto name = ThemeIconEngine::resourceName(icon);
    if (name.isEmpty()) {
        return {};
    }
    const QString directory = m_theme == Theme::Dark ? QStringLiteral("dark")
                                                     : QStringLiteral("light");
    const QString base = QStringLiteral(":/com.wingsummer.winghex/images/");
    const QString variant =
        base + directory + QLatin1Char('/') + name + QStringLiteral(".svg");
    if (QFile::exists(variant)) {
        return variant;
    }
    const QString svg = base + name + QStringLiteral(".svg");
    return QFile::exists(svg) ? svg : QString();
}

QIcon ThemeManager::standardIcon(StandardIcon icon) const {
    const int id = static_cast<int>(icon);
    auto cached = m_icons.constFind(id);
    if (cached != m_icons.cend()) {
        return cached.value();
    }
    if (iconResource(icon).isEmpty()) {
        return {};
    }
    QIcon result(new ThemeIconEngine(icon));
    m_icons.insert(id, result);
    return result;
}

QPixmap ThemeManager::standardPixmap(StandardIcon icon) const {
    const auto id = int(icon);
    auto cached = m_pixmaps.constFind(id);
    if (cached != m_pixmaps.cend()) {
        return cached.value();
    }
    const auto image = standardIcon(icon).pixmap(200, 200);
    if (!image.isNull()) {
        m_pixmaps.insert(id, image);
    }
    return image;
}

QIcon ThemeManager::resourceIcon(const QString &path) const {
    if (!path.startsWith(QStringLiteral(":/")) || !QFile::exists(path)) {
        return {};
    }
    return QIcon(new ThemeIconEngine(path));
}

QByteArray ThemeManager::resourceIconData(const QString &path) const {
    if (!path.startsWith(QStringLiteral(":/"))) {
        return {};
    }
    auto cached = m_resourceData.constFind(path);
    if (cached != m_resourceData.cend()) {
        return cached.value();
    }
    if (!m_iconColors) {
        auto sheet = readStyleSheet(m_theme);
        m_iconColors = ThemeStyleSheet::extractSettings(sheet).iconColors;
    }
    const auto data = ThemeIconEngine::resourceData(path, *m_iconColors);
    m_resourceData.insert(path, data);
    return data;
}

QByteArray ThemeManager::resolveIconData(StandardIcon icon) const {
    return resourceIconData(iconResource(icon));
}

QByteArray ThemeManager::standardIconData(StandardIcon icon) const {
    const int id = int(icon);
    auto cached = m_data.constFind(id);
    if (cached != m_data.cend()) {
        return cached.value();
    }
    const auto data = resolveIconData(icon);
    m_data.insert(id, data);
    return data;
}

void ThemeManager::translate() {
    tr("System");
    tr("Dark");
    tr("Light");
}
