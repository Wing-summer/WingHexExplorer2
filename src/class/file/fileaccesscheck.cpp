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

#include "fileaccesscheck.h"

#include <cerrno>
#include <cstdlib>
#include <vector>

#ifdef Q_OS_WIN
#include <aclapi.h>
#include <windows.h>
#endif

#ifdef Q_OS_UNIX
#include <grp.h>
#include <pwd.h>
#include <sys/wait.h>
#endif

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#ifdef Q_OS_MACOS
#include <SystemConfiguration/SystemConfiguration.h>
#endif

FileAccessCheck::Status
FileAccessCheck::canStandardUserWriteFile(const QFileInfo &file) {
    if (!file.isFile()) {
        return Status::Unknown;
    }
    return canStandardUserWriteFile(file.absoluteFilePath());
}

#ifdef Q_OS_UNIX

namespace {

using Status = FileAccessCheck::Status;

Status checkCurrentUserAccess(const char *path) {
    if (access(path, W_OK) == 0) {
        return Status::Ok;
    }
    return errno == EACCES || errno == EPERM || errno == EROFS
               ? Status::Deny
               : Status::Unknown;
}

#ifdef Q_OS_LINUX

bool getActiveDesktopUid(uid_t &uid) {
    const auto *runtime = std::getenv("XDG_RUNTIME_DIR");

    if (!runtime) {
        return false;
    }

    const QLatin1String path(runtime);
    const auto st = QLatin1String("/run/user/");
    if (!path.startsWith(st)) {
        return false;
    }

    bool ok = false;
    uid = path.sliced(st.size()).toUInt(&ok);
    return ok;
}

#endif

bool getStandardUserIds(uid_t &uid, gid_t &gid) {
#ifndef Q_OS_LINUX
    uid_t candidate = getuid();

    if (candidate == 0) {
        char login[256] = {};
        if (getlogin_r(login, sizeof(login)) == 0) {
            const auto *pw = getpwnam(login);
            if (pw && pw->pw_uid != 0) {
                candidate = pw->pw_uid;
            }
        }
    }

#ifdef Q_OS_MACOS
    if (candidate == 0) {
        uid_t consoleUid = 0;
        if (const auto consoleUser =
                SCDynamicStoreCopyConsoleUser(nullptr, &consoleUid, nullptr)) {
            CFRelease(consoleUser);
            candidate = consoleUid;
        }
    }
#endif

    if (candidate == 0) {
        return false;
    }

    const auto *pw = getpwuid(candidate);
    if (!pw || pw->pw_uid == 0) {
        return false;
    }

    uid = pw->pw_uid;
    gid = pw->pw_gid;
    return true;
#else
    uid_t targetUid = 0;
    if (!getActiveDesktopUid(targetUid)) {
        return false;
    }

    const auto *pw = getpwuid(targetUid);
    if (!pw || pw->pw_uid == 0) {
        return false;
    }

    uid = pw->pw_uid;
    gid = pw->pw_gid;
    return true;
#endif
}

Status checkAccessAsUser(uid_t uid, gid_t gid, const char *path) {
    const auto *account = getpwuid(uid);
    if (!account) {
        return Status::Unknown;
    }
    const QByteArray userName(account->pw_name);
#ifdef Q_OS_MACOS
    using NativeGroup = int;
#else
    using NativeGroup = gid_t;
#endif
    std::vector<NativeGroup> nativeGroups(16);
    auto groupCount = int(nativeGroups.size());
    const auto primaryGroup = NativeGroup(gid);
    if (getgrouplist(userName.constData(), primaryGroup, nativeGroups.data(),
                     &groupCount) == -1) {
        if (groupCount <= int(nativeGroups.size())) {
            return Status::Unknown;
        }
        nativeGroups.resize(groupCount);
        if (getgrouplist(userName.constData(), primaryGroup,
                         nativeGroups.data(), &groupCount) == -1) {
            return Status::Unknown;
        }
    }
    const std::vector<gid_t> groups(nativeGroups.begin(),
                                    nativeGroups.begin() + groupCount);
    const auto *groupData = groups.data();
    const auto pid = fork();
    if (pid == -1) {
        return Status::Unknown;
    }

    if (pid == 0) {
        if (setgroups(groupCount, groupData) == -1) {
            _exit(int(Status::Unknown));
        }
        if (setgid(gid) == -1) {
            _exit(int(Status::Unknown));
        }
        if (setuid(uid) == -1) {
            _exit(int(Status::Unknown));
        }
        _exit(int(checkCurrentUserAccess(path)));
    }

    int status = 0;
    while (waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            return Status::Unknown;
        }
    }

    if (!WIFEXITED(status)) {
        return Status::Unknown;
    }

    switch (WEXITSTATUS(status)) {
    case int(Status::Ok):
        return Status::Ok;
    case int(Status::Deny):
        return Status::Deny;
    default:
        return Status::Unknown;
    }
}

} // namespace

#endif

FileAccessCheck::Status
FileAccessCheck::canStandardUserWriteFile(const QString &filePath) {
#ifdef Q_OS_WIN
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE,
                          &hToken)) {
        return Status::Unknown;
    }

    HANDLE hAccessToken = nullptr;
    BOOL isAdmin = FALSE;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    PSID pAdminSid = nullptr;

    if (!AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                  &pAdminSid)) {
        CloseHandle(hToken);
        return Status::Unknown;
    }

    if (!CheckTokenMembership(nullptr, pAdminSid, &isAdmin)) {
        FreeSid(pAdminSid);
        CloseHandle(hToken);
        return Status::Unknown;
    }
    if (isAdmin) {
        SID_AND_ATTRIBUTES sidToDisable = {pAdminSid, 0};
        HANDLE hRestrictedToken = nullptr;
        if (!CreateRestrictedToken(hToken, DISABLE_MAX_PRIVILEGE, 1,
                                   &sidToDisable, 0, nullptr, 0, nullptr,
                                   &hRestrictedToken)) {

            FreeSid(pAdminSid);
            CloseHandle(hToken);
            return Status::Unknown;
        }
        if (!DuplicateToken(hRestrictedToken, SecurityImpersonation,
                            &hAccessToken)) {

            CloseHandle(hRestrictedToken);
            FreeSid(pAdminSid);
            CloseHandle(hToken);
            return Status::Unknown;
        }
        CloseHandle(hRestrictedToken);
    } else {
        if (!DuplicateToken(hToken, SecurityImpersonation, &hAccessToken)) {
            FreeSid(pAdminSid);
            CloseHandle(hToken);
            return Status::Unknown;
        }
    }

    FreeSid(pAdminSid);
    CloseHandle(hToken);

    PSECURITY_DESCRIPTOR pSD = nullptr;
    DWORD err = GetNamedSecurityInfoW(
        reinterpret_cast<LPCWSTR>(filePath.utf16()), SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
            DACL_SECURITY_INFORMATION,
        nullptr, nullptr, nullptr, nullptr, &pSD);

    if (err != ERROR_SUCCESS) {
        CloseHandle(hAccessToken);
        return Status::Unknown;
    }

    DWORD desiredAccess = FILE_GENERIC_WRITE;
    GENERIC_MAPPING mapping = {FILE_GENERIC_READ, FILE_GENERIC_WRITE,
                               FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    MapGenericMask(&desiredAccess, &mapping);

    PRIVILEGE_SET privilegeSet{};
    DWORD privilegeSetLength = sizeof(privilegeSet);
    DWORD grantedAccess = 0;
    BOOL accessStatus = FALSE;
    BOOL accessCheckResult =
        AccessCheck(pSD, hAccessToken, desiredAccess, &mapping, &privilegeSet,
                    &privilegeSetLength, &grantedAccess, &accessStatus);

    LocalFree(pSD);
    CloseHandle(hAccessToken);
    if (!accessCheckResult) {
        return Status::Unknown;
    }
    return accessStatus ? Status::Ok : Status::Deny;
#elif defined(Q_OS_UNIX)
    const auto path = filePath.toUtf8();
    if (geteuid() != 0) {
        return checkCurrentUserAccess(path.constData());
    }

    uid_t targetUid = 0;
    gid_t targetGid = 0;
    if (!getStandardUserIds(targetUid, targetGid)) {
        return Status::Unknown;
    }

    return checkAccessAsUser(targetUid, targetGid, path.constData());
#else
    Q_UNUSED(filePath);
    return Status::Unknown;
#endif
}
