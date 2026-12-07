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

#include "languagemanager.h"

#include <algorithm>
#include <utility>

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QMap>
#include <QSet>
#include <QTranslator>
#include <qmicroz.h>

#include "class/file/fileutilities.h"
#include "class/settings/settingmanager.h"

namespace {

QLocale systemUiLocale(const QMap<QString, QLocale> &installedLocales) {
    const auto system = QLocale::system();
    const auto preferences = system.uiLanguages();
    QSet<QLocale::Language> specificLanguages;
    for (const auto &preference : preferences) {
        const QLocale locale(preference);
        const auto language = locale.language();
        if (language == QLocale::English || language == QLocale::C) {
            return locale;
        }
        if (preference.contains(QLatin1Char('-'))) {
            specificLanguages.insert(language);
        } else if (specificLanguages.contains(language)) {
            // Qt also lists bare language tags. Re-parsing one can change the
            // script of a more specific preference that we already tried.
            continue;
        }
        const auto installed = installedLocales.constFind(locale.name());
        if (installed != installedLocales.cend() && *installed == locale) {
            return *installed;
        }
        const auto script = locale.script();
        const auto compatible =
            std::find_if(installedLocales.cbegin(), installedLocales.cend(),
                         [language, script](const QLocale &candidate) {
                             return candidate.language() == language &&
                                    candidate.script() == script;
                         });
        if (compatible != installedLocales.cend()) {
            return *compatible;
        }
    }
    return QLocale(preferences.value(0, system.name()));
}

} // namespace

LanguageManager &LanguageManager::instance() {
    static LanguageManager ins;
    return ins;
}

QString LanguageManager::langDisplay(const QString &lang) const {
    return m_langMap.value(lang, lang);
}

LanguageManager::LanguageManager() {
    m_langMap = {{"zh_CN", QStringLiteral("简体中文")},
                 {"zh_TW", QStringLiteral("繁體中文")},
                 {"en_US", QStringLiteral("English")}};

    // English is built in and must work without an external language directory.
    const QLocale english(QStringLiteral("en_US"));
    m_defaultLocale = english;

    QFile file(QStringLiteral(":/i18n/en/about.md"));
    if (file.open(QIODevice::ReadOnly)) {
        m_data.about = QString::fromUtf8(file.readAll());
    } else {
        qWarning("Cannot read built-in about language resource");
    }

    const QString langPath =
        qApp->applicationDirPath() + QStringLiteral("/lang");
    QMap<QString, QLocale> localeMap;
    const auto langFiles = FileUtilities::directoryEntries(
        langPath, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const auto &langinfo : langFiles) {
        const auto lang = langinfo.fileName();
        const QLocale locale(lang);
        if (locale.language() == QLocale::C ||
            locale.language() == QLocale::English) {
            continue;
        }
        if (QFile::exists(langinfo.absoluteFilePath() + QStringLiteral("/") +
                          QStringLiteral(LANG_PAK_NAME))) {
            localeMap.insert(lang, locale);
        }
    }
    m_langs = localeMap.keys();
    m_langs.prepend(QStringLiteral("en_US"));

    const auto configured = SettingManager::instance().defaultLang();
    const QLocale requested =
        configured.isEmpty() ? systemUiLocale(localeMap) : QLocale(configured);
    if (requested.language() != QLocale::English &&
        requested.language() != QLocale::C) {
        const auto key = requested.name();
        const auto available = localeMap.value(key, english);
        if (localeMap.contains(key) &&
            available.language() == requested.language() &&
            available.script() == requested.script() &&
            available.territory() == requested.territory()) {
            LanguageData candidate;
            const QString package = langPath + QStringLiteral("/") + key +
                                    QStringLiteral("/") +
                                    QStringLiteral(LANG_PAK_NAME);
            auto translator = new QTranslator(qApp);
            if (unpackTr(package, requested, candidate) &&
                translator->load(reinterpret_cast<const uchar *>(
                                     candidate.trFiles.constData()),
                                 candidate.trFiles.size()) &&
                qApp->installTranslator(translator)) {
                m_data = std::move(candidate);
                m_defaultLocale = requested;
            } else {
                qWarning("Cannot load language package; using English: %s",
                         qUtf8Printable(package));
                delete translator;
            }
        } else {
            qWarning("Unsupported UI language; using English: %s",
                     qUtf8Printable(requested.name()));
        }
    } else if (!configured.isEmpty() && requested.language() == QLocale::C) {
        qWarning("Invalid UI language setting; using English: %s",
                 qUtf8Printable(configured));
    }

    auto qtPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);

    auto qtTranslator = new QTranslator(qApp);
    if (qtTranslator->load(m_defaultLocale, QStringLiteral("qtbase"),
                           QStringLiteral("_"), qtPath)) {

        qApp->installTranslator(qtTranslator);
    }

    qtTranslator = new QTranslator(qApp);
    if (qtTranslator->load(m_defaultLocale, QStringLiteral("qt"),
                           QStringLiteral("_"), qtPath)) {

        qApp->installTranslator(qtTranslator);
    }
}

bool LanguageManager::unpackTr(const QString &filename, const QLocale &locale,
                               LanguageData &data) {
    QMicroz archive(filename, QMicroz::ModeRead);
    if (!archive) {
        return false;
    }

    LanguageData candidate;
    const QString translation =
        QStringLiteral("winghex_") + locale.name() + QStringLiteral(".qm");

    auto idx = archive.findIndex(translation);
    if (idx < 0) {
        return false;
    }
    candidate.trFiles = archive.extractData(idx);

    idx = archive.findIndex(QStringLiteral("about.md"));
    if (idx < 0) {
        return false;
    }
    candidate.about = QString::fromUtf8(archive.extractData(idx));

    data = std::move(candidate);
    return true;
}

QStringList LanguageManager::langs() const { return m_langs; }

QLocale LanguageManager::defaultLocale() const { return m_defaultLocale; }

QTranslator *LanguageManager::try2LoadPluginLang(const QString &plgID) {
    QDir langDir(QStringLiteral(":/PLGLANG"));
    if (!langDir.cd(plgID)) {
        return nullptr;
    }
    auto translator = new QTranslator(qApp);
    if (translator->load(m_defaultLocale, plgID, QStringLiteral("_"),
                         langDir.absolutePath())) {
        if (qApp->installTranslator(translator)) {
            return translator;
        }
    }

    translator->deleteLater();
    return nullptr;
}

LanguageManager::LanguageData LanguageManager::data() const { return m_data; }
