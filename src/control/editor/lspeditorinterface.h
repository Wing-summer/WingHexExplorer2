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

#ifndef LSPEDITORINTERFACE_H
#define LSPEDITORINTERFACE_H

#include <QTextCursor>
#include <QUrl>

#include "WingCodeEdit/wingsignaturetooltip.h"

#include "class/util/requestgeneration.h"
#include "luau/lsp/lsp.h"

class LspEditorInterace {
public:
    struct CursorPos {
        int blockNumber = -1;
        int positionInBlock = -1;
    };

public:
    LspEditorInterace();

    virtual lsp::DocumentUri lspFileNameURL() const = 0;
    virtual CursorPos currentPosition() const = 0;
    virtual CursorPos cursorPosition(const QTextCursor &cursor) const = 0;
    virtual int completionEditPosition(const QTextDocument *document,
                                       const lsp::Position &position) const;

    virtual void
    showFunctionTip(const QList<WingSignatureTooltip::Signature> &sigs) = 0;
    virtual void clearFunctionTip() = 0;

    virtual void syncDocChange() = 0;

protected:
    RequestGeneration::Id nextAnalysisRevision();
    bool isCurrentAnalysisRevision(RequestGeneration::Id revision) const;

private:
    RequestGeneration::Id m_analysisRevision = 0;
};

#endif // LSPEDITORINTERFACE_H
