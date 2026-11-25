# Update checks / 更新检查

The system locale determines the first source. The application checks Gitee
first in mainland China and GitHub first elsewhere. Both sites provide the
version through their public `releases/latest` redirect. If the first site
cannot provide a valid release tag, the application tries the other site.
Automatic and manual checks share any request already in progress.

When a newer tag is available, the application fetches its notes from the same
site. GitHub supplies notes through its Atom feed and Gitee supplies them through
its Releases API for the selected tag. If the notes cannot be fetched, including
when Gitee rate-limits the API, the application tries the other site for the
same tag. The update dialog can still open without notes and always links to
the release page that supplied the version.

Publish stable tags in `vX.Y.Z` form and write the update notes in the release
description. Users choose and download a package from the release page in
their browser.

应用按系统地区选择首选来源：中国大陆优先 Gitee，其他地区优先 GitHub。两站都
通过公开的 `releases/latest` 跳转地址提供版本号。首选站点无法提供有效发行标签
时，应用会查询另一站点。启动检查和手动检查共用已经发出的请求。

发现新版本后，应用先从提供版本号的站点读取更新日志。GitHub 使用 Atom 订阅，
Gitee 使用按标签查询的发行接口。如果取不到日志，例如 Gitee 接口限流，应用会
尝试从另一站点读取同一标签的日志。两站均未提供日志时仍会显示更新提示，发行页
入口始终指向提供版本号的站点。

发布时使用 `vX.Y.Z` 格式的稳定版本标签，并将更新日志写入发行说明。用户在浏览器
中的发行页选择并下载安装包。
