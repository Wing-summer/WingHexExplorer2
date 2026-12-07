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

#ifndef SCRIPTSETTINGS_H
#define SCRIPTSETTINGS_H

#include <QFont>
#include <QObject>
#include <QString>

#include <KSyntaxHighlighting/Theme>

class ScriptSettings : public QObject {
    Q_OBJECT

public:
    enum Setting {
        Editor = 1,
        Console = 2,
        Format = 4,
        All = Editor | Console | Format
    };
    Q_DECLARE_FLAGS(Settings, Setting)

public:
    static ScriptSettings &instance();
    static KSyntaxHighlighting::Theme syntaxTheme(const QString &name);

    void load();
    void reset(Settings cat = Setting::All);

    void __reset(Settings cat);

public:
    QFont editorFont() const;
    QFont consoleFont() const;
    QString editorFontFamily() const;
    QString consoleFontFamily() const;
    int editorFontSize() const;
    int consoleFontSize() const;
    QString editorTheme() const;
    QString consoleTheme() const;
    int editorTabWidth() const;
    int consoleTabWidth() const;
    int editorInden() const;
    int consoleInden() const;
    bool editorMatchBraces() const;
    bool consoleMatchBraces() const;
    bool editorWordWrap() const;
    bool editorShowLineNumber() const;
    bool editorFolding() const;
    bool editorShowGuideLine() const;
    bool editorShowWhiteSpace() const;
    bool consoleShowWhiteSpace() const;
    bool editorAutoCloseChar() const;
    bool consoleAutoCloseChar() const;
    bool editorAutoIden() const;
    bool consoleAutoIden() const;

    int fmtIndentSpace() const;
    int fmtStrQuoteStyle() const;
    bool fmtUseTabIndent() const;
    bool fmtKeepNewLineGap() const;
    bool autofmt() const;

public slots:
    void setEditorFontFamily(const QString &newEditorFontFamily);
    void setConsoleFontFamily(const QString &newConsoleFontFamily);
    void setEditorFontSize(int newEditorfontSize);
    void setConsoleFontSize(int newConsolefontSize);
    void setEditorTheme(const QString &newEditorTheme);
    void setConsoleTheme(const QString &newConsoleTheme);
    void setEditorTabWidth(int newEditorTabWidth);
    void setConsoleTabWidth(int newConsoleTabWidth);
    void setEditorInden(int newEditorInden);
    void setConsoleInden(int newConsoleInden);
    void setEditorMatchBraces(bool newEditorMatchBraces);
    void setConsoleMatchBraces(bool newConsoleMatchBraces);
    void setEditorWordWrap(bool newEditorWordWrap);
    void setEditorShowLineNumber(bool newEditorShowLineNumber);
    void setEditorFolding(bool newEditorFolding);
    void setEditorShowGuideLine(bool newEditorShowGuidLine);
    void setEditorShowWhiteSpace(bool newEditorShowWhiteSpace);
    void setConsoleShowWhiteSpace(bool newConsoleShowWhiteSpace);
    void setEditorAutoCloseChar(bool newEditorAutoCloseChar);
    void setConsoleAutoCloseChar(bool newConsoleAutoCloseChar);
    void setEditorAutoIden(bool newEditorAutoIden);
    void setConsoleAutoIden(bool newConsoleAutoIden);

    void setFmtIndentSpace(int newIndentSpace);
    void setFmtStrQuoteStyle(int newStrQuoteStyle);
    void setFmtUseTabIndent(bool newUseTabIndent);
    void setFmtKeepNewLineGap(bool newKeepNewLineGap);
    void setAutofmt(bool newAutofmt);

private:
    explicit ScriptSettings();

signals:
    void sigOnEditorSettingsUpdate();
    void sigOnConsoleSettingUpdate();

private:
    QFont m_defaultFont;

    QString m_editorFontFamily;
    QString m_consoleFontFamily;

    int m_editorfontSize = 10;
    int m_consolefontSize = 10;

    QString m_editorTheme;
    QString m_consoleTheme;

    int m_editorTabWidth = 4;
    int m_consoleTabWidth = 4;

    int m_editorInden = 0;
    int m_consoleInden = 0;

    bool m_editorMatchBraces = true;
    bool m_consoleMatchBraces = true;

    bool m_editorWordWrap = false;
    bool m_editorShowLineNumber = true;
    bool m_editorFolding = true;
    bool m_editorShowGuideLine = true;

    bool m_editorAutoIden = true;
    bool m_consoleAutoIden = true;

    bool m_editorShowWhiteSpace = false;
    bool m_consoleShowWhiteSpace = false;

    bool m_editorAutoCloseChar = true;
    bool m_consoleAutoCloseChar = true;

    int m_indentSpace = 4;
    int m_quoteStyle = 0;
    bool m_keepNewLineGap = false;
    bool m_useTabIndent = false;
    bool m_autofmt = true;

private:
    Q_DISABLE_COPY_MOVE(ScriptSettings)
};

#endif // SCRIPTSETTINGS_H
