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

#include "finddialog.h"
#include "ui_finddialog.h"

#include <algorithm>
#include <limits>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QKeySequence>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSpinBox>
#include <QStringConverter>
#include <QTabWidget>
#include <QTextDocument>
#include <QVariant>
#include <QWidget>

#include "class/settings/messagecolors.h"
#include "class/settings/thememanager.h"
#include "control/binarypatternedit.h"
#include "utilities.h"

namespace {

void configureChoiceLayout(QGroupBox *group) {
    auto *layout = qobject_cast<QGridLayout *>(group->layout());
    if (!layout) {
        return;
    }
    layout->setHorizontalSpacing(group->fontMetrics().height());
    for (int column = 0; column < layout->columnCount(); ++column) {
        layout->setColumnStretch(column, 1);
    }
    // Keep the checkbox rows from being compressed by the page layout.
    layout->setSizeConstraint(QLayout::SetMinimumSize);
}

void selectItem(QComboBox *combo, const QVariant &value) {
    const int index = combo->findData(value);
    combo->setCurrentIndex(index >= 0 ? index : 0);
}

} // namespace

FindDialog::FindDialog(const State &initial, bool hasSelection, QWidget *parent)
    : QDialog(parent), ui(std::make_unique<Ui::FindDialog>()) {
    ui->setupUi(this);
    setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Find));
    initialize(initial, hasSelection);
}

FindDialog::~FindDialog() = default;

void FindDialog::initialize(const State &initial, bool hasSelection) {
    ui->tabs->setUsesScrollButtons(false);
    ui->hint->setTextFormat(Qt::PlainText);
    auto *find = ui->buttons->button(QDialogButtonBox::Ok);
    find->setText(tr("Find"));
    find->setDefault(true);
    setupScopes(hasSelection, initial.scope);

    m_strings = createStringFilters();
    applyFilters(m_strings, initial.strings.encodings,
                 initial.strings.categories, initial.strings.minimumLength,
                 initial.strings.nullTerminated);
    setupStringPage(initial.string);

    m_regex = createRegexFilters();
    applyFilters(m_regex, initial.regex.encodings, initial.regex.categories,
                 initial.regex.minimumLength, initial.regex.nullTerminated);
    setupRegexPage(initial.regex);

    setupPatternPage(initial.binary);
    setupNumberPage(initial.numeric);

    const int tabCount = ui->tabs->count();
    ui->tabs->setCurrentIndex(
        std::clamp(initial.tab, 0, tabCount > 0 ? tabCount - 1 : 0));
    setupConnections();
    refreshHintColor();
    focusPage();
}

void FindDialog::setupScopes(bool hasSelection, SearchScope scope) {
    m_scopeGroup = new QButtonGroup(this);
    addScope(tr("Entire file"), SearchScope::Entire);
    addScope(tr("Before cursor"), SearchScope::Before);
    addScope(tr("After cursor"), SearchScope::After);
    if (hasSelection) {
        addScope(tr("Selection"), SearchScope::Selection);
    }
    auto *selected = m_scopeGroup->button(
        int(hasSelection ? SearchScope::Selection : scope));
    if (!selected) {
        selected = m_scopeGroup->button(int(SearchScope::Entire));
    }
    selected->setChecked(true);
}

void FindDialog::addScope(const QString &text, SearchScope scope) {
    auto *button = new QPushButton(text, ui->scope);
    button->setCheckable(true);
    m_scopeGroup->addButton(button, int(scope));
    ui->scopeButtonsLayout->addWidget(button);
}

void FindDialog::setupStringPage(const WingHex::StringQuery &initial) {
    ui->text->setText(initial.text);

    const auto encodings = Utilities::getEncodings();
    for (const auto &name : encodings) {
        const auto encoding = Utilities::encodingForName(name);
        const auto canonical =
            QString::fromLatin1(QStringConverter::nameForEncoding(encoding));
        ui->encoding->addItem(name, canonical);
    }
    selectItem(ui->encoding, initial.encoding);
    ui->escapes->setChecked(initial.escapes);
    ui->escapes->setToolTip(
        tr("Use \\xHH for raw bytes and \\uHHHH for Unicode characters"));
}

void FindDialog::setupRegexPage(const WingHex::RegexQuery &initial) {
    ui->expression->setText(initial.pattern);
    ui->mode->addItem(tr("Contains"), int(WingHex::RegexMode::Contains));
    ui->mode->addItem(tr("Full match"), int(WingHex::RegexMode::Full));
    ui->mode->addItem(tr("Extract matches"), int(WingHex::RegexMode::Extract));
    selectItem(ui->mode, int(initial.mode));
}

void FindDialog::setupPatternPage(const WingHex::BinaryPatternQuery &initial) {
    ui->pattern->setPlainText(initial.pattern);
    ui->pattern->setAccessibleDescription(ui->patternHelp->text());
}

void FindDialog::setupNumberPage(const WingHex::NumericQuery &initial) {
    const QString types[] = {
        QStringLiteral("Int8"),    QStringLiteral("UInt8"),
        QStringLiteral("Int16"),   QStringLiteral("UInt16"),
        QStringLiteral("Int32"),   QStringLiteral("UInt32"),
        QStringLiteral("Int64"),   QStringLiteral("UInt64"),
        QStringLiteral("Float32"), QStringLiteral("Float64")};
    for (int i = 0; i < 10; ++i) {
        ui->type->addItem(types[i], i);
    }
    selectItem(ui->type, int(initial.type));
    ui->minimum->setText(initial.minimum);
    ui->maximum->setText(initial.maximum);
    ui->maximum->setPlaceholderText(tr("Leave empty for an exact match"));
    ui->order->addItem(tr("Little endian"), false);
    ui->order->addItem(tr("Big endian"), true);
    selectItem(ui->order, initial.bigEndian);
    ui->stride->addItem(tr("Every byte"), int(WingHex::SearchStride::Byte));
    ui->stride->addItem(tr("Align to type width"),
                        int(WingHex::SearchStride::Aligned));
    ui->stride->addItem(tr("Custom step"), int(WingHex::SearchStride::Custom));
    selectItem(ui->stride, int(initial.stride));
    ui->step->setRange(1, std::numeric_limits<int>::max());
    ui->step->setValue(int(std::clamp<qsizetype>(
        initial.step, 1, std::numeric_limits<int>::max())));
}

FindDialog::Filters FindDialog::createStringFilters() const {
    configureChoiceLayout(ui->stringsPageEncodings);
    configureChoiceLayout(ui->stringsPageCharacters);
    Filters filters;
    filters.encodings = {
        {ui->stringsPageEncodingsAscii, int(WingHex::SearchEncoding::Ascii)},
        {ui->stringsPageEncodingsUtf8, int(WingHex::SearchEncoding::Utf8)},
        {ui->stringsPageEncodingsUtf16LE,
         int(WingHex::SearchEncoding::Utf16LE)},
        {ui->stringsPageEncodingsUtf16BE,
         int(WingHex::SearchEncoding::Utf16BE)},
    };
    filters.categories = {
        {ui->stringsPageCharactersUpper, int(WingHex::SearchCharacter::Upper)},
        {ui->stringsPageCharactersLower, int(WingHex::SearchCharacter::Lower)},
        {ui->stringsPageCharactersOtherLetter,
         int(WingHex::SearchCharacter::OtherLetter)},
        {ui->stringsPageCharactersNumber,
         int(WingHex::SearchCharacter::Number)},
        {ui->stringsPageCharactersSpace, int(WingHex::SearchCharacter::Space)},
        {ui->stringsPageCharactersPunctuation,
         int(WingHex::SearchCharacter::Punctuation)},
        {ui->stringsPageCharactersSymbol,
         int(WingHex::SearchCharacter::Symbol)},
    };
    filters.minimum = ui->stringsPageMinimum;
    filters.minimum->setRange(1, 1048576);
    filters.terminated = ui->stringsPageTerminated;
    return filters;
}

FindDialog::Filters FindDialog::createRegexFilters() const {
    configureChoiceLayout(ui->regexPageEncodings);
    configureChoiceLayout(ui->regexPageCharacters);
    Filters filters;
    filters.encodings = {
        {ui->regexPageEncodingsAscii, int(WingHex::SearchEncoding::Ascii)},
        {ui->regexPageEncodingsUtf8, int(WingHex::SearchEncoding::Utf8)},
        {ui->regexPageEncodingsUtf16LE, int(WingHex::SearchEncoding::Utf16LE)},
        {ui->regexPageEncodingsUtf16BE, int(WingHex::SearchEncoding::Utf16BE)},
    };
    filters.categories = {
        {ui->regexPageCharactersUpper, int(WingHex::SearchCharacter::Upper)},
        {ui->regexPageCharactersLower, int(WingHex::SearchCharacter::Lower)},
        {ui->regexPageCharactersOtherLetter,
         int(WingHex::SearchCharacter::OtherLetter)},
        {ui->regexPageCharactersNumber, int(WingHex::SearchCharacter::Number)},
        {ui->regexPageCharactersSpace, int(WingHex::SearchCharacter::Space)},
        {ui->regexPageCharactersPunctuation,
         int(WingHex::SearchCharacter::Punctuation)},
        {ui->regexPageCharactersSymbol, int(WingHex::SearchCharacter::Symbol)},
    };
    filters.minimum = ui->regexPageMinimum;
    filters.minimum->setRange(1, 1048576);
    filters.terminated = ui->regexPageTerminated;
    return filters;
}

int FindDialog::choiceMask(const QList<Choice> &choices) {
    int mask = 0;
    for (const auto &choice : choices) {
        if (choice.box->isChecked()) {
            mask |= choice.mask;
        }
    }
    return mask;
}

void FindDialog::setChoiceMask(const QList<Choice> &choices, int mask) {
    for (const auto &choice : choices) {
        choice.box->setChecked(mask & choice.mask);
    }
}

void FindDialog::applyFilters(const Filters &filters, int encodings,
                              int categories, int minimum, bool terminated) {
    setChoiceMask(filters.encodings, encodings);
    setChoiceMask(filters.categories, categories);
    filters.minimum->setValue(minimum);
    filters.terminated->setChecked(terminated);
}

void FindDialog::setupConnections() {
    connect(ui->buttons, &QDialogButtonBox::accepted, this,
            &FindDialog::accept);
    connect(ui->buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(ui->tabs, &QTabWidget::currentChanged, this,
            &FindDialog::focusPage);
    connect(ui->pattern, &QPlainTextEdit::textChanged, this,
            &FindDialog::validate);
    connect(ui->pattern, &BinaryPatternEdit::sigOnInvalidPatternInput, this,
            &FindDialog::invalidInput);
    watchFilters(m_strings);
    watchFilters(m_regex);
    connect(ui->step, &QSpinBox::valueChanged, this, &FindDialog::validate);
    const auto edits = {ui->text, ui->expression, ui->minimum, ui->maximum};
    for (const auto edit : edits) {
        connect(edit, &QLineEdit::textChanged, this, &FindDialog::validate);
    }
    const auto combos = {ui->encoding, ui->mode, ui->type, ui->order,
                         ui->stride};
    for (const auto combo : combos) {
        connect(combo, &QComboBox::currentIndexChanged, this,
                &FindDialog::validate);
    }
    connect(m_scopeGroup, &QButtonGroup::idToggled, this,
            &FindDialog::validate);
    auto submit = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), this);
    connect(submit, &QShortcut::activated, this, &FindDialog::accept);
    auto &theme = ThemeManager::instance();
    connect(&theme, &ThemeManager::sigOnThemeChanged, this,
            &FindDialog::refreshTheme);
}

void FindDialog::watchFilters(const Filters &filters) {
    for (const auto &choice : filters.encodings) {
        connect(choice.box, &QCheckBox::toggled, this, &FindDialog::validate);
    }
    for (const auto &choice : filters.categories) {
        connect(choice.box, &QCheckBox::toggled, this, &FindDialog::validate);
    }
    connect(filters.terminated, &QCheckBox::toggled, this,
            &FindDialog::validate);
    connect(filters.minimum, &QSpinBox::valueChanged, this,
            &FindDialog::validate);
}

void FindDialog::focusPage() {
    const auto *page = ui->tabs->currentWidget();
    QWidget *target = nullptr;
    if (page == ui->textPage) {
        target = ui->text;
    } else if (page == ui->regexPage) {
        target = ui->expression;
    } else if (page == ui->patternPage) {
        target = ui->pattern;
    } else if (page == ui->numberPage) {
        target = ui->minimum;
    }
    if (target) {
        target->setFocus();
    }
    validate();
}

FindDialog::State FindDialog::state() const {
    State result;
    result.tab = ui->tabs->currentIndex();
    result.scope = SearchScope(m_scopeGroup->checkedId());
    auto &s = result.strings;
    s.encodings = choiceMask(m_strings.encodings);
    s.categories = choiceMask(m_strings.categories);
    s.minimumLength = m_strings.minimum->value();
    s.nullTerminated = m_strings.terminated->isChecked();
    result.string.text = ui->text->text();
    result.string.encoding = ui->encoding->currentData().toString();
    result.string.escapes = ui->escapes->isChecked();
    auto &r = result.regex;
    r.encodings = choiceMask(m_regex.encodings);
    r.categories = choiceMask(m_regex.categories);
    r.minimumLength = m_regex.minimum->value();
    r.nullTerminated = m_regex.terminated->isChecked();
    r.pattern = ui->expression->text();
    r.mode = WingHex::RegexMode(ui->mode->currentData().toInt());
    result.binary.pattern = ui->pattern->toPlainText();
    auto &n = result.numeric;
    n.minimum = ui->minimum->text();
    n.maximum = ui->maximum->text();
    n.type = WingHex::SearchNumber(ui->type->currentData().toInt());
    n.bigEndian = ui->order->currentData().toBool();
    n.stride = WingHex::SearchStride(ui->stride->currentData().toInt());
    n.step = ui->step->value();
    return result;
}

SearchQuery FindDialog::query() const {
    const auto current = state();
    const auto *page = ui->tabs->currentWidget();
    if (page == ui->stringsPage) {
        return {current.strings, current.scope};
    }
    if (page == ui->textPage) {
        return {current.string, current.scope};
    }
    if (page == ui->regexPage) {
        return {current.regex, current.scope};
    }
    if (page == ui->numberPage) {
        return {current.numeric, current.scope};
    }
    return {current.binary, current.scope};
}

bool FindDialog::currentInputIsEmpty() const {
    const auto *page = ui->tabs->currentWidget();
    if (page == ui->textPage) {
        return ui->text->text().isEmpty();
    }
    if (page == ui->regexPage) {
        return ui->expression->text().isEmpty();
    }
    if (page == ui->patternPage) {
        return ui->pattern->document()->isEmpty();
    }
    if (page == ui->numberPage) {
        return ui->minimum->text().isEmpty() && ui->maximum->text().isEmpty();
    }
    return false;
}

void FindDialog::invalidInput() {
    ui->hint->setText(tr("Only hexadecimal digits, ?, spaces, parentheses, "
                         "braces and commas are allowed"));
}

bool FindDialog::validate() {
    ui->step->setEnabled(ui->stride->currentData().toInt() ==
                         int(WingHex::SearchStride::Custom));
    ui->order->setEnabled(ui->type->currentData().toInt() >=
                          int(WingHex::SearchNumber::Int16));
    const auto check = Search::validate(query().pattern);
    const bool valid = check.message.isEmpty();
    ui->buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
    const auto *page = ui->tabs->currentWidget();
    const bool showPatternError = page == ui->patternPage && !valid;
    ui->pattern->markError(
        showPatternError ? check.position : -1,
        MessageColors::foreground(MessageColors::Role::Error));
    ui->hint->setText(currentInputIsEmpty() ? QString() : check.message);
    return valid;
}

void FindDialog::accept() {
    if (validate()) {
        QDialog::accept();
    }
}

void FindDialog::refreshTheme() {
    refreshHintColor();
    validate();
}

void FindDialog::refreshHintColor() {
    const auto errorColor =
        MessageColors::foreground(MessageColors::Role::Error);
    ui->hint->setStyleSheet(QStringLiteral("color: %1").arg(errorColor.name()));
}
