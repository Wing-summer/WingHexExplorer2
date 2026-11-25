#include <cstdlib>
#include <iostream>

#include <QByteArray>
#include <QString>
#include <QUrl>

#include "class/application/wingupdater.h"

namespace {
void require(bool condition, const char *description) {
    if (!condition) {
        std::cerr << "FAILED: " << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}
} // namespace

int main() {
    const QUrl github(
        QStringLiteral("https://github.com/Wing-summer/WingHexExplorer2"));
    const QUrl gitee(
        QStringLiteral("https://gitee.com/wing-cloud/WingHexExplorer2"));
    const auto tag = QStringLiteral("v1.2.3");
    const auto newerThan = QStringLiteral("1.2.2");
    const auto tagPath = QStringLiteral("/releases/tag/");
    for (const auto &repository : {github, gitee}) {
        const QUrl pageUrl(repository.toString() + tagPath + tag);
        auto result =
            WingUpdater::parseReleasePage(pageUrl, repository, newerThan);
        require(result.succeeded() && result.release.updateAvailable &&
                    result.release.tag == tag &&
                    result.release.pageUrl == pageUrl,
                "read the version from the release redirect");

        result = WingUpdater::parseReleasePage(pageUrl, repository, tag);
        require(result.succeeded() && !result.release.updateAvailable,
                "report the same version as current");

        result = WingUpdater::parseReleasePage(pageUrl, repository,
                                               QStringLiteral("1.3.0"));
        require(result.succeeded() && !result.release.updateAvailable,
                "treat a newer local version as current");

        const QUrl prerelease(repository.toString() + tagPath + tag +
                              QStringLiteral("-rc1"));
        result =
            WingUpdater::parseReleasePage(prerelease, repository, newerThan);
        require(result.errorCode == WingUpdater::ErrorCode::InvalidVersion,
                "reject a prerelease tag");
    }

    const QUrl stablePage(github.toString() + tagPath + tag);
    require(!WingUpdater::parseReleasePage(stablePage, gitee, newerThan)
                 .succeeded(),
            "reject redirects to the other repository");
    const QUrl wrongPath(gitee.toString() +
                         QStringLiteral("/repository/archive/v1.2.3"));
    require(
        !WingUpdater::parseReleasePage(wrongPath, gitee, newerThan).succeeded(),
        "reject redirects to a source archive");

    const QByteArray atom = R"XML(
        <feed xmlns="http://www.w3.org/2005/Atom">
          <entry>
            <link href="https://github.com/Wing-summer/WingHexExplorer2/releases/tag/v1.3.0-rc1"/>
            <content type="html">&lt;p&gt;Prerelease&lt;/p&gt;</content>
          </entry>
          <entry>
            <content type="html">&lt;p&gt;Fixed &lt;b&gt;search&lt;/b&gt;&lt;/p&gt;</content>
            <link rel="alternate" href="https://github.com/Wing-summer/WingHexExplorer2/releases/tag/v1.2.3"/>
          </entry>
        </feed>)XML";
    require(WingUpdater::parseGitHubReleaseNotes(atom, stablePage) ==
                QLatin1String("Fixed search"),
            "read notes from the Atom entry matching the stable tag");
    require(WingUpdater::parseGitHubReleaseNotes(atom, wrongPath).isEmpty(),
            "leave notes empty when Atom has no matching release");
    require(WingUpdater::parseGitHubReleaseNotes(QByteArrayLiteral("<html>"),
                                                 stablePage)
                .isEmpty(),
            "ignore an invalid Atom response");

    const QByteArray json =
        R"JSON({"tag_name":"v1.2.3","body":"First change\nSecond change"})JSON";
    require(WingUpdater::parseGiteeReleaseNotes(json, tag) ==
                QLatin1String("First change\nSecond change"),
            "read Gitee notes for the matching tag");
    require(WingUpdater::parseGiteeReleaseNotes(json, newerThan).isEmpty(),
            "discard Gitee notes for a different tag");
    require(WingUpdater::parseGiteeReleaseNotes(QByteArrayLiteral("[]"), tag)
                .isEmpty(),
            "ignore an invalid Gitee response");

    std::cout << "All updater tests passed\n";
    return EXIT_SUCCESS;
}
