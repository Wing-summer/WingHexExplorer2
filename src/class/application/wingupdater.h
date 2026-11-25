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

#ifndef WINGUPDATER_H
#define WINGUPDATER_H

#include <QByteArray>
#include <QCoreApplication>
#include <QString>
#include <QUrl>

class WingUpdater {
    Q_DECLARE_TR_FUNCTIONS(WingUpdater)

public:
    struct Release {
        QString tag;
        QString notes;
        QUrl pageUrl;
        bool updateAvailable = false;
    };

    enum class ErrorCode {
        None,
        Network,
        RateLimited,
        InvalidRelease,
        InvalidVersion
    };

    struct CheckResult {
        ErrorCode errorCode = ErrorCode::None;
        Release release;
        QString errorMessage;

        bool succeeded() const;
    };

    static CheckResult checkForUpdate(bool preferGitee);
    static CheckResult parseReleasePage(const QUrl &pageUrl,
                                        const QUrl &repository,
                                        const QString &localVersion);
    static QString parseGitHubReleaseNotes(const QByteArray &atom,
                                           const QUrl &pageUrl);
    static QString parseGiteeReleaseNotes(const QByteArray &json,
                                          const QString &tag);

private:
    inline WingUpdater() = delete;
};

#endif // WINGUPDATER_H
