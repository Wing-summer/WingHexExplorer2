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

#ifndef THEMEICONSTYLE_H
#define THEMEICONSTYLE_H

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QIconEngine>
#include <QProxyStyle>
#include <QString>

#include "WingPlugin/wingplugin_global.h"

class ThemeProxyStyle final : public QProxyStyle {
public:
    explicit ThemeProxyStyle(QStyle *base);

public:
    virtual QIcon standardIcon(StandardPixmap role, const QStyleOption *option,
                               const QWidget *widget) const override;

    virtual QPixmap standardPixmap(StandardPixmap role,
                                   const QStyleOption *option,
                                   const QWidget *widget) const override;

    void setIcons(const QHash<int, QString> &paths, const QString &iconPrefix);

private:
    QIcon themedIcon(StandardPixmap role) const;

private:
    QHash<int, QString> m_paths;
    QString m_iconPrefix;
    mutable QHash<int, QIcon> m_icons;
};

class ThemeIconEngine final : public QIconEngine {
    using StandardIcon = WingHex::StandardIcon;

public:
    explicit ThemeIconEngine(StandardIcon icon);

    explicit ThemeIconEngine(const QString &path);

    static QString resourceName(StandardIcon icon);
    static QByteArray resourceData(const QString &path,
                                   const QHash<QString, QColor> &colors);

public:
    virtual QIconEngine *clone() const override;

    virtual QString key() const override;

    virtual QString iconName() override;

    virtual bool isNull() override;

    virtual QPixmap pixmap(const QSize &size, QIcon::Mode mode,
                           QIcon::State state) override;

    virtual QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode,
                                 QIcon::State state, qreal scale) override;

    virtual void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode,
                       QIcon::State state) override;

private:
    QPixmap render(const QSize &size, QIcon::Mode mode, QIcon::State state,
                   qreal ratio) const;

private:
    StandardIcon m_icon = StandardIcon::None;
    QString m_path;
};

#endif // THEMEICONSTYLE_H
