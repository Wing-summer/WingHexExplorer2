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

#include "lspeditorinterface.h"

#include "editorlspevent.h"

LspEditorInterace::LspEditorInterace() {}

int LspEditorInterace::completionEditPosition(
    const QTextDocument *document, const lsp::Position &position) const {
    return EditorLspEvent::absolutePositionForLineCharacter(
        document, position.line, position.character);
}

RequestGeneration::Id LspEditorInterace::nextAnalysisRevision() {
    // Allocate across editor instances because a document URI can be reopened
    // before results from its previous editor arrive.
    static RequestGeneration revisions;
    m_analysisRevision = revisions.advance();
    return m_analysisRevision;
}

bool LspEditorInterace::isCurrentAnalysisRevision(
    RequestGeneration::Id revision) const {
    return revision == m_analysisRevision;
}
