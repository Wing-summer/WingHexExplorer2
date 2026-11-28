/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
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

#ifndef MUTISAVEDIALOG_H
#define MUTISAVEDIALOG_H

#include <functional>

#include <QEvent>
#include <QIcon>
#include <QList>
#include <QPointer>
#include <QString>

#include "control/editor/editorsaveresult.h"
#include "framelessdialogbase.h"

namespace Ui {
class MutiSaveDialog;
}

class MutiSaveDialog : public QWidget {
    Q_OBJECT

public:
    struct Details {
        QString name;
        QString tooltip;
    };

    struct Entry {
        QIcon icon;
        std::function<Details()> details;
        std::function<EditorSaveResult()> save;
        std::function<void()> discard;
    };

    template <typename Editor, typename Owner>
    static inline Entry entryFor(Editor *editor, const QIcon &icon,
                                 Owner *owner,
                                 EditorSaveResult (Owner::*save)(Editor *),
                                 void (Owner::*discard)(Editor *)) {
        const QPointer<Editor> view(editor);
        return {
            icon,
            [view] {
                return view ? Details{view->infoFileName(), view->infoTooltip()}
                            : Details{};
            },
            [view, owner, save] {
                return view ? (owner->*save)(view.data()) : EditorSaveResult{};
            },
            [view, owner, discard] {
                if (view) {
                    (owner->*discard)(view.data());
                }
            }};
    }

    explicit MutiSaveDialog(QList<Entry> entries, QWidget *parent = nullptr);
    virtual ~MutiSaveDialog() override;

public slots:
    int exec();

protected:
    virtual bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onClickFileButton(const QModelIndex &index);

private:
    bool saveRow(int row);
    void removeRow(int row);
    void saveAll();
    void discardAll();
    void discardRow(int row);

private:
    Ui::MutiSaveDialog *ui;
    FramelessDialogBase *m_dialog;

    QList<Entry> m_entries;
};

#endif // MUTISAVEDIALOG_H
