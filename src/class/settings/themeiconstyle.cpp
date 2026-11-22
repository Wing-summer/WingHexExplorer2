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

#include "themeiconstyle.h"

#include <cmath>

#include <QApplication>
#include <QDomDocument>
#include <QFile>
#include <QMetaEnum>
#include <QPainter>
#include <QPixmapCache>
#include <QRegularExpression>
#include <QStyleOption>
#include <QSvgRenderer>

#include "thememanager.h"

namespace {
QColor contrastColor(QColor color, const QColor &background) {
    const auto luminance = [](QColor value) {
        auto linear = [](qreal c) {
            return c <= 0.04045 ? c / 12.92
                                : std::pow((c + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(value.redF()) + 0.7152 * linear(value.greenF()) +
               0.0722 * linear(value.blueF());
    };
    const auto back = luminance(background);
    const auto whiteContrast = 1.05 / (back + 0.05);
    const auto blackContrast = (back + 0.05) / 0.05;
    const qreal step = whiteContrast > blackContrast ? 0.01 : -0.01;
    for (int i = 0; i < 100; ++i) {
        const auto value = luminance(color);
        if ((qMax(back, value) + 0.05) / (qMin(back, value) + 0.05) >= 3.2) {
            break;
        }
        auto hsl = color.toHsl();
        const auto lightness = qBound(0.0, hsl.lightnessF() + step, 1.0);
        color.setHslF(hsl.hslHueF(), hsl.hslSaturationF(), lightness,
                      color.alphaF());
    }
    return color;
}

void applyRoles(QDomElement element, const QHash<QString, QColor> &colors) {
    for (const auto &property :
         {QStringLiteral("fill"), QStringLiteral("stroke")}) {
        const QString attribute = QStringLiteral("data-theme-") + property;
        const auto role = element.attribute(attribute);
        const auto color = colors.value(role);
        if (role == QStringLiteral("auto")) {
            const QColor original(element.attribute(property));
            const auto background = colors.value(QStringLiteral("background"));
            if (original.isValid() && background.isValid()) {
                element.setAttribute(
                    property, contrastColor(original, background).name());
            }
        } else if (color.isValid()) {
            element.setAttribute(property, color.name());
        }
        element.removeAttribute(attribute);
    }
    for (auto child = element.firstChildElement(); !child.isNull();
         child = child.nextSiblingElement()) {
        applyRoles(child, colors);
    }
}

} // namespace

QString ThemeIconEngine::resourceName(StandardIcon icon) {
    const auto meta = QMetaEnum::fromType<StandardIcon>();
    const auto key = meta.valueToKey(int(icon));
    if (!key || icon == StandardIcon::None) {
        return {};
    }
    QString name = QString::fromLatin1(key);
    static QRegularExpression nameNormalize(
        QStringLiteral("(?|([A-Z]+)([A-Z][a-z])|([a-z0-9])([A-Z]))"));
    name.replace(nameNormalize, QStringLiteral("\\1-\\2"));
    return name.toLower();
}

QByteArray ThemeIconEngine::resourceData(const QString &path,
                                         const QHash<QString, QColor> &colors) {
    if (path.isEmpty()) {
        return {};
    }
    QFile file(path);
    if (!file.open(QFile::ReadOnly)) {
        return {};
    }
    const auto data = file.readAll();
    if (!data.contains("data-theme-")) {
        return data;
    }
    QDomDocument document;
    if (!document.setContent(data)) {
        return {};
    }
    applyRoles(document.documentElement(), colors);
    return document.toByteArray(0);
}

ThemeProxyStyle::ThemeProxyStyle(QStyle *base) : QProxyStyle(base) {}

QIcon ThemeProxyStyle::standardIcon(StandardPixmap role,
                                    const QStyleOption *option,
                                    const QWidget *widget) const {
    const auto icon = themedIcon(role);
    return icon.isNull() ? QProxyStyle::standardIcon(role, option, widget)
                         : icon;
}

QPixmap ThemeProxyStyle::standardPixmap(StandardPixmap role,
                                        const QStyleOption *option,
                                        const QWidget *widget) const {
    const auto size =
        QProxyStyle::pixelMetric(PM_SmallIconSize, option, widget);
    auto pixmap = themedIcon(role).pixmap(size, size);
    if (!pixmap.isNull()) {
        return pixmap;
    }
    return QProxyStyle::standardPixmap(role, option, widget);
}

void ThemeProxyStyle::setIcons(const QHash<int, QString> &paths,
                               const QString &iconPrefix) {
    m_paths = paths;
    m_iconPrefix = iconPrefix;
    m_icons.clear();
}

QIcon ThemeProxyStyle::themedIcon(StandardPixmap role) const {
    const auto found = m_icons.constFind(int(role));
    if (found != m_icons.cend()) {
        return found.value();
    }
    auto path = m_paths.value(int(role));
    if (path.isEmpty()) {
        // QSS cannot name every Qt standard role; QRC aliases cover the
        // rest.
        const auto roles = QMetaEnum::fromType<QStyle::StandardPixmap>();
        const auto key = roles.valueToKey(int(role));
        if (!key) {
            return {};
        }
        path = m_iconPrefix + QString::fromLatin1(key) + QStringLiteral(".svg");
        if (!QFile::exists(path)) {
            return {};
        }
    }
    const QIcon icon(path);
    m_icons.insert(int(role), icon);
    return icon;
}

ThemeIconEngine::ThemeIconEngine(StandardIcon icon) : m_icon(icon) {}

ThemeIconEngine::ThemeIconEngine(const QString &path) : m_path(path) {}

QIconEngine *ThemeIconEngine::clone() const {
    return new ThemeIconEngine(*this);
}

QString ThemeIconEngine::key() const { return QStringLiteral("WingThemeIcon"); }

QString ThemeIconEngine::iconName() {
    return m_path.isEmpty() ? resourceName(m_icon) : m_path;
}

bool ThemeIconEngine::isNull() {
    return m_path.isEmpty()
               ? ThemeManager::instance().iconResource(m_icon).isEmpty()
               : !QFile::exists(m_path);
}

QPixmap ThemeIconEngine::pixmap(const QSize &size, QIcon::Mode mode,
                                QIcon::State state) {
    return render(size, mode, state, 1.0);
}

QPixmap ThemeIconEngine::scaledPixmap(const QSize &size, QIcon::Mode mode,
                                      QIcon::State state, qreal scale) {
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    // QIcon passed physical pixels before Qt 6.8.
    return render(size, mode, state, scale);
#else
    return render(size * scale, mode, state, scale);
#endif
}

void ThemeIconEngine::paint(QPainter *painter, const QRect &rect,
                            QIcon::Mode mode, QIcon::State state) {
    const qreal ratio = painter->device()->devicePixelRatioF();
    const auto image = render(rect.size() * ratio, mode, state, ratio);
    painter->drawPixmap(rect, image);
}

QPixmap ThemeIconEngine::render(const QSize &size, QIcon::Mode mode,
                                QIcon::State state, qreal ratio) const {
    if (size.isEmpty() || ratio <= 0) {
        return {};
    }
    auto &theme = ThemeManager::instance();
    // QIconEngine does not cache custom SVG rasterizations. Use Qt's
    // bounded GUI cache so copies and repeated sizes share their pixels.
    // Palette/style also affect disabled and selected icon generation.
    const auto palette = QApplication::palette();
    auto *style = QApplication::style();
    QString cacheKey = QStringLiteral("wing-theme-icon/");
    cacheKey += m_path.isEmpty() ? QString::number(int(m_icon)) : m_path;
    for (const auto &part :
         {QString::number(int(theme.currentTheme())),
          QString::number(theme.iconCacheRevision()),
          QString::number(size.width()), QString::number(size.height()),
          QString::number(int(mode)), QString::number(int(state)),
          QString::number(ratio, 'g', 17), QString::number(palette.cacheKey()),
          QString::number(quintptr(style), 16)}) {
        cacheKey += QLatin1Char('|');
        cacheKey += part;
    }
    QPixmap cached;
    if (QPixmapCache::find(cacheKey, &cached)) {
        return cached;
    }
    const auto data = m_path.isEmpty() ? theme.standardIconData(m_icon)
                                       : theme.resourceIconData(m_path);
    if (data.isEmpty()) {
        return {};
    }
    QPixmap image(size);
    image.fill(Qt::transparent);
    QSvgRenderer renderer(data);
    if (!renderer.isValid()) {
        return {};
    }
    renderer.setAspectRatioMode(Qt::KeepAspectRatio);
    {
        QPainter painter(&image);
        renderer.render(&painter, QRectF(QPointF(), QSizeF(size)));
    }
    image.setDevicePixelRatio(ratio);
    if (mode == QIcon::Disabled || mode == QIcon::Selected) {
        QStyleOption option;
        option.palette = palette;
        image = style->generatedIconPixmap(mode, image, &option);
        image.setDevicePixelRatio(ratio);
    }
    QPixmapCache::insert(cacheKey, image);
    return image;
}
