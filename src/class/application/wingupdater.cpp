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

#include "wingupdater.h"

#include <utility>

#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTextDocumentFragment>
#include <QVersionNumber>
#include <QXmlStreamReader>

namespace {
using CheckResult = WingUpdater::CheckResult;
using ErrorCode = WingUpdater::ErrorCode;

constexpr auto GitHubRepository =
    "https://github.com/Wing-summer/WingHexExplorer2";
constexpr auto GiteeRepository =
    "https://gitee.com/wing-cloud/WingHexExplorer2";
constexpr auto AtomNamespace = "http://www.w3.org/2005/Atom";

enum class RequestType { Get, Head };

struct HttpResponse {
    ErrorCode errorCode = ErrorCode::None;
    QString errorMessage;
    QByteArray data;
    QUrl redirect;
};

QVersionNumber parseStableVersion(QString version) {
    if (version.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)) {
        version.remove(0, 1);
    }

    const auto result = QVersionNumber::fromString(version);
    if (result.isNull() || result.toString() != version) {
        return {};
    }

    return result;
}

CheckResult failed(ErrorCode code, const QString &message) {
    return {code, {}, message};
}

bool isRateLimited(const QNetworkReply &reply, int status,
                   const QByteArray &data) {
    if (status == 429) {
        return true;
    }

    if (status != 401 && status != 403) {
        return false;
    }

    return reply.hasRawHeader("Retry-After") ||
           reply.rawHeader("X-RateLimit-Remaining").trimmed() == "0" ||
           data.toLower().contains("rate limit");
}

HttpResponse requestRelease(QNetworkAccessManager &manager, const QUrl &url,
                            RequestType type) {
    QNetworkRequest request(url);
    request.setTransferTimeout(20000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         type == RequestType::Head
                             ? QNetworkRequest::ManualRedirectPolicy
                             : QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setRawHeader("User-Agent", "WingHexExplorer2");

    QEventLoop loop;
    auto *reply = type == RequestType::Head ? manager.head(request)
                                            : manager.get(request);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    if (!reply->isFinished()) {
        loop.exec();
    }
    reply->deleteLater();

    const auto status =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    auto data = reply->readAll();
    if (isRateLimited(*reply, status, data)) {
        return {ErrorCode::RateLimited,
                WingUpdater::tr("The server limited update requests (HTTP %1)")
                    .arg(status),
                {},
                {}};
    }
    if (reply->error() != QNetworkReply::NoError) {
        return {ErrorCode::Network,
                WingUpdater::tr("Request failed: %1").arg(reply->errorString()),
                {},
                {}};
    }

    if (type == RequestType::Head && status >= 300 && status < 400) {
        const auto target =
            reply->attribute(QNetworkRequest::RedirectionTargetAttribute)
                .toUrl();
        if (!target.isEmpty()) {
            return {ErrorCode::None, {}, {}, url.resolved(target)};
        }
    }

    if (status < 200 || status >= 300) {
        return {ErrorCode::Network,
                WingUpdater::tr("Remote server returned HTTP %1").arg(status),
                {},
                {}};
    }

    return {ErrorCode::None, {}, std::move(data), {}};
}

struct ReleaseSource {
    QString name;
    QUrl repository;
    QString (*fetchNotes)(QNetworkAccessManager &manager, const QString &tag);
};

CheckResult fetchRelease(QNetworkAccessManager &manager,
                         const ReleaseSource &source,
                         const QString &localVersion) {
    const QUrl latestUrl(source.repository.toString() +
                         QStringLiteral("/releases/latest"));
    const auto response = requestRelease(manager, latestUrl, RequestType::Head);
    if (response.errorCode != ErrorCode::None) {
        return failed(response.errorCode, response.errorMessage);
    }

    return WingUpdater::parseReleasePage(response.redirect, source.repository,
                                         localVersion);
}

QString fetchGitHubReleaseNotes(QNetworkAccessManager &manager,
                                const QString &tag) {
    const auto repository = QString::fromLatin1(GitHubRepository);
    const auto response = requestRelease(
        manager, QUrl(repository + QStringLiteral("/releases.atom")),
        RequestType::Get);
    if (response.errorCode != ErrorCode::None) {
        return {};
    }

    const QUrl pageUrl(repository + QStringLiteral("/releases/tag/") + tag);
    return WingUpdater::parseGitHubReleaseNotes(response.data, pageUrl);
}

QString fetchGiteeReleaseNotes(QNetworkAccessManager &manager,
                               const QString &tag) {
    const auto api = QStringLiteral("https://gitee.com/api/v5/repos/wing-cloud/"
                                    "WingHexExplorer2/releases/tags/");
    const auto response =
        requestRelease(manager, QUrl(api + tag), RequestType::Get);
    if (response.errorCode != ErrorCode::None) {
        return {};
    }

    return WingUpdater::parseGiteeReleaseNotes(response.data, tag);
}

QString readAtomEntry(QXmlStreamReader &reader, const QUrl &pageUrl) {
    bool matchesPage = false;
    bool isHtml = false;
    QString notes;
    while (reader.readNextStartElement()) {
        const auto isAtom =
            reader.namespaceUri() == QLatin1String(AtomNamespace);
        if (isAtom && reader.name() == QLatin1String("link")) {
            const auto attributes = reader.attributes();
            const auto relation = attributes.value(QLatin1String("rel"));
            if (relation.isEmpty() || relation == QLatin1String("alternate")) {
                const QUrl link(
                    attributes.value(QLatin1String("href")).toString());
                matchesPage = matchesPage || link == pageUrl;
            }
        } else if (isAtom && reader.name() == QLatin1String("content")) {
            const auto type = reader.attributes().value(QLatin1String("type"));
            if (type == QLatin1String("html") ||
                type == QLatin1String("text") || type.isEmpty()) {
                isHtml = type == QLatin1String("html");
                notes = reader.readElementText();
                continue;
            }
        }
        reader.skipCurrentElement();
    }

    if (!matchesPage || reader.hasError()) {
        return {};
    }

    if (isHtml) {
        return QTextDocumentFragment::fromHtml(notes).toPlainText().trimmed();
    }
    return notes.trimmed();
}
} // namespace

bool WingUpdater::CheckResult::succeeded() const {
    return errorCode == ErrorCode::None;
}

WingUpdater::CheckResult WingUpdater::checkForUpdate(bool preferGitee) {
    const ReleaseSource github{QStringLiteral("GitHub"),
                               QUrl(QString::fromLatin1(GitHubRepository)),
                               fetchGitHubReleaseNotes};
    const ReleaseSource gitee{QStringLiteral("Gitee"),
                              QUrl(QString::fromLatin1(GiteeRepository)),
                              fetchGiteeReleaseNotes};
    const auto &preferred = preferGitee ? gitee : github;
    const auto &fallback = preferGitee ? github : gitee;

    QNetworkAccessManager manager;
    const auto localVersion = QStringLiteral(WINGHEX_VERSION);
    auto result = fetchRelease(manager, preferred, localVersion);
    auto *source = &preferred;
    auto *other = &fallback;
    if (!result.succeeded()) {
        auto fallbackResult = fetchRelease(manager, fallback, localVersion);
        if (!fallbackResult.succeeded()) {
            return failed(result.errorCode,
                          tr("%1: %2\n%3: %4")
                              .arg(preferred.name, result.errorMessage,
                                   fallback.name, fallbackResult.errorMessage));
        }
        result = std::move(fallbackResult);
        std::swap(source, other);
    }

    if (result.release.updateAvailable) {
        const auto &tag = result.release.tag;
        result.release.notes = source->fetchNotes(manager, tag);
        if (result.release.notes.isEmpty()) {
            result.release.notes = other->fetchNotes(manager, tag);
        }
    }
    return result;
}

WingUpdater::CheckResult
WingUpdater::parseReleasePage(const QUrl &pageUrl, const QUrl &repository,
                              const QString &localVersion) {
    const auto path = pageUrl.path();
    const QString prefix = repository.path() + QStringLiteral("/releases/tag/");
    if (!pageUrl.isValid() || pageUrl.scheme() != QLatin1String("https") ||
        pageUrl.host() != repository.host() || pageUrl.port(443) != 443 ||
        !pageUrl.userInfo().isEmpty() || pageUrl.hasQuery() ||
        pageUrl.hasFragment() || !path.startsWith(prefix)) {
        return failed(ErrorCode::InvalidRelease,
                      tr("The server did not return a valid release page URL"));
    }

    const auto tag = path.mid(prefix.size());
    const auto version = parseStableVersion(tag);
    const auto local = parseStableVersion(localVersion);
    if (version.isNull() || local.isNull()) {
        return failed(ErrorCode::InvalidVersion,
                      tr("The release tag or local version is invalid"));
    }

    return {ErrorCode::None,
            {tag, {}, pageUrl, QVersionNumber::compare(version, local) > 0},
            {}};
}

QString WingUpdater::parseGitHubReleaseNotes(const QByteArray &atom,
                                             const QUrl &pageUrl) {
    QXmlStreamReader reader(atom);
    if (!reader.readNextStartElement() ||
        reader.namespaceUri() != QLatin1String(AtomNamespace) ||
        reader.name() != QLatin1String("feed")) {
        return {};
    }

    while (reader.readNextStartElement()) {
        if (reader.namespaceUri() == QLatin1String(AtomNamespace) &&
            reader.name() == QLatin1String("entry")) {
            const auto notes = readAtomEntry(reader, pageUrl);
            if (!notes.isEmpty() && !reader.hasError()) {
                return notes;
            }
        } else {
            reader.skipCurrentElement();
        }
    }
    return {};
}

QString WingUpdater::parseGiteeReleaseNotes(const QByteArray &json,
                                            const QString &tag) {
    const auto document = QJsonDocument::fromJson(json);
    const auto metadata = document.object();
    if (metadata.value(QStringLiteral("tag_name")).toString() != tag) {
        return {};
    }

    return metadata.value(QStringLiteral("body")).toString().trimmed();
}
