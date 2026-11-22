/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
**
** This program is free software: you can redistribute it and/or modify it under
** the terms of the GNU Affero General Public License as published by the Free
** Software Foundation, version 3.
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

#ifndef LUAUCOMPLETION_H
#define LUAUCOMPLETION_H

#include <memory>

#include "Luau/Cancellation.h"

#include "WingCodeEdit/wingcompleter.h"

#include "class/util/requestgeneration.h"
#include "class/util/resettabletimer.h"
#include "lspeditorinterface.h"

class LuauCompletion : public WingCompleter {
    Q_OBJECT

public:
    explicit LuauCompletion(LspEditorInterace *inter, WingCodeEdit *editor);
    virtual ~LuauCompletion() override;

public:
    virtual QString wordSeperators() const override;
    void clearFunctionTip();

protected:
    bool processTrigger(const QString &trigger,
                        const QString &content) override;

public:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onSignatureHelpRefreshRequested();
    void onSignatureHelpUpdate();
    void onActivatedCodeComplete(const QModelIndex &index);

private:
    bool canShowSignatureHelp() const;
    void cancelCompletion();

private:
    ResettableTimer *m_signatureTimer = nullptr;
    LspEditorInterace *m_inter = nullptr;
    const WingCodeEdit *m_editor;
    RequestGeneration m_completionRequests;
    std::shared_ptr<Luau::FrontendCancellationToken> m_completionToken;
    bool m_signatureHelpDismissed = false;
    RequestGeneration m_signatureRequests;
};

#endif // LUAUCOMPLETION_H
