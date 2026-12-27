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

#include "framelesshelper.h"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QDockWidget>
#include <QLabel>
#include <QMainWindow>
#include <QProgressDialog>
#include <QStyle>
#include <QTimer>

#include <QWKWidgets/widgetwindowagent.h>

#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "control/common/eventfilter.h"
#include "windowbutton.h"

FramelessHelper::FramelessHelper(QWidget *parent) : QObject(parent) {
    Q_ASSERT(parent);

    auto windowAgent = new QWK::WidgetWindowAgent(parent);
    windowAgent->setup(parent);

#ifndef Q_OS_MACOS
    auto iconButton = new QWK::WindowButton();
    iconButton->setObjectName(QStringLiteral("icon-button"));
    iconButton->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    iconButton->setIconNormal(parent->windowIcon());
    connect(parent, &QWidget::windowIconChanged, iconButton,
            &QWK::WindowButton::setIconNormal);

    auto minButton = new QWK::WindowButton();
    minButton->setObjectName(QStringLiteral("min-button"));
    minButton->setProperty("system-button", true);
    minButton->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    auto maxButton = new QWK::WindowButton();
    maxButton->setCheckable(true);
    maxButton->setObjectName(QStringLiteral("max-button"));
    maxButton->setProperty("system-button", true);
    maxButton->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    auto closeButton = new QWK::WindowButton();
    closeButton->setObjectName(QStringLiteral("close-button"));
    closeButton->setProperty("system-button", true);
    closeButton->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
#endif

    m_windowBar = new QWK::WindowBar(parent);

#ifndef Q_OS_MACOS
    m_windowBar->setIconButton(iconButton);
    m_windowBar->setMinButton(minButton);
    m_windowBar->setMaxButton(maxButton);
    m_windowBar->setCloseButton(closeButton);
#endif
    m_windowBar->setHostWidget(parent);
    parent->installEventFilter(this);

    windowAgent->setTitleBar(m_windowBar);

#ifndef Q_OS_MACOS
    windowAgent->setSystemButton(QWK::WindowAgentBase::WindowIcon, iconButton);
    windowAgent->setSystemButton(QWK::WindowAgentBase::Minimize, minButton);
    windowAgent->setSystemButton(QWK::WindowAgentBase::Maximize, maxButton);
    windowAgent->setSystemButton(QWK::WindowAgentBase::Close, closeButton);
    if (parent->windowType() == Qt::Dialog) {
        minButton->hide();
        maxButton->hide();
    }
#endif

    windowAgent->setHitTestVisible(m_windowBar, false);

#ifdef Q_OS_WIN
    auto &themes = ThemeManager::instance();
    windowAgent->setWindowAttribute(QStringLiteral("dark-mode"),
                                    themes.currentTheme() ==
                                        ThemeManager::Theme::Dark);
    connect(&themes, &ThemeManager::sigOnThemeChanged, this,
            [windowAgent](ThemeManager::Theme theme) {
                windowAgent->setWindowAttribute(QStringLiteral("dark-mode"),
                                                theme ==
                                                    ThemeManager::Theme::Dark);
            });
#endif

#ifndef Q_OS_MACOS
    connect(m_windowBar, &QWK::WindowBar::sigOnMinimizeRequested, parent,
            &QWidget::showMinimized);
    connect(m_windowBar, &QWK::WindowBar::sigOnMaximizeRequested, parent,
            [parent, maxButton](bool max) {
                if (max) {
                    parent->showMaximized();
                } else {
                    parent->showNormal();
                }

                // It's a Qt issue that if a QAbstractButton::clicked triggers a
                // window's maximization, the button remains to be hovered until
                // the mouse move. As a result, we need to manually send leave
                // events to the button.
                emulateLeaveEvent(maxButton);
            });
    connect(m_windowBar, &QWK::WindowBar::sigOnCloseRequested, parent,
            &QWidget::close);
#endif
}

void FramelessHelper::emulateLeaveEvent(QWidget *widget) {
    Q_ASSERT(widget);
    if (!widget) {
        return;
    }
    QTimer::singleShot(0, widget, [widget]() {
        const QScreen *screen = widget->screen();
        const QPoint globalPos = QCursor::pos(screen);
        if (!QRect(widget->mapToGlobal(QPoint{0, 0}), widget->size())
                 .contains(globalPos)) {
            QCoreApplication::postEvent(widget, new QEvent(QEvent::Leave));
            if (widget->testAttribute(Qt::WA_Hover)) {
                const QPoint scenePos =
                    widget->window()->mapFromGlobal(globalPos);
                static constexpr const auto oldPos = QPoint{};
                const Qt::KeyboardModifiers modifiers =
                    QGuiApplication::keyboardModifiers();
                const auto event = new QHoverEvent(
                    QEvent::HoverLeave, scenePos, globalPos, oldPos, modifiers);
                QCoreApplication::postEvent(widget, event);
            }
        }
    });
}

void FramelessHelper::initialize() {
    auto *filter = new EventFilter(QEvent::Polish, qApp);
    connect(filter, &EventFilter::sigOnEventTriggered, filter,
            [](QObject *object) {
                if (auto *window = qobject_cast<QWidget *>(object);
                    window && window->isWindow()) {
                    install(window);
                }
            });
    qApp->installEventFilter(filter);
}

void FramelessHelper::install(QWidget *window) {
    Q_ASSERT(window);
    const auto type = window->windowType();
    if ((type != Qt::Dialog && type != Qt::Window) ||
        window->windowFlags().testFlag(Qt::FramelessWindowHint) ||
        window->testAttribute(Qt::WA_DontShowOnScreen) ||
        qobject_cast<QDockWidget *>(window) ||
        window->findChild<FramelessHelper *>(Qt::FindDirectChildrenOnly)) {
        return;
    }
    // A parentless control may still be waiting to join a layout.
    if (type == Qt::Window && !qobject_cast<QMainWindow *>(window) &&
        (!window->layout() || !window->testAttribute(Qt::WA_WState_Created))) {
        return;
    }
    if (SettingManager::instance().useNativeTitleBar()) {
        return;
    }

    auto *helper = new FramelessHelper(window);
    auto *bar = helper->m_windowBar;
    bar->setText(window->windowTitle());
    bar->ensurePolished();
    const QMargins inset(0, bar->height(), 0, 0);
    if (auto *progress = qobject_cast<QProgressDialog *>(window)) {
        // QProgressDialog positions its controls itself, ignoring
        // contentsRect().
        for (auto &&label :
             progress->findChildren<QLabel *>(Qt::FindDirectChildrenOnly)) {
            if (label != bar) {
                label->setContentsMargins(label->contentsMargins() + inset);
            }
        }
    } else if (qobject_cast<QAbstractScrollArea *>(window)) {
        // The scroll area recalculates its frame margins when shown. Reserve
        // space for both the viewport and its scroll bars in the frame style.
        window->setStyleSheet(
            window->styleSheet() +
            QStringLiteral("\nQAbstractScrollArea:window { margin-top: %1px; }")
                .arg(inset.top()));
    } else {
        window->setContentsMargins(window->contentsMargins() + inset);
        // Designer forms without a layout use coordinates relative to the
        // window.
        if (type == Qt::Dialog && !window->layout()) {
            for (auto &&child :
                 window->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
                if (child != bar && !child->isWindow()) {
                    child->move(child->x(), child->y() + inset.top());
                }
            }
        }
    }
    bar->resize(window->width(), bar->height());
    bar->raise();
}

bool FramelessHelper::eventFilter(QObject *object, QEvent *event) {
    auto *window = static_cast<QWidget *>(object);
    switch (event->type()) {
    case QEvent::Resize:
        m_windowBar->resize(window->width(), m_windowBar->height());
        break;
    case QEvent::WindowActivate:
    case QEvent::WindowDeactivate:
        m_windowBar->setProperty("bar-active",
                                 event->type() == QEvent::WindowActivate);
        window->style()->polish(m_windowBar);
        break;
    default:
        break;
    }
    return false;
}
