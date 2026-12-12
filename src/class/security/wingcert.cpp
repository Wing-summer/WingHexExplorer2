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

#include "wingcert.h"

#include <optional>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QScopeGuard>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QString>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#include "class/file/fileaccesscheck.h"
#include "class/util/environment.h"

namespace {
constexpr qint64 MaxSignedContentSize = 500LL * 1024 * 1024; // 500 MB
constexpr qint64 MaxCertSize = 64 * 1024;                    // 64 KB
constexpr qint64 ExpectedSigSize = 64; // Ed25519 fixed size
constexpr char Magic[8]{'W', 'I', 'N', 'G', 'S', 'I', 'G', '1'};
constexpr qint64 MagicSize = sizeof(Magic);
constexpr qint64 InternalSigSize = MagicSize + ExpectedSigSize;

std::optional<QByteArray> readSignedContent(QIODevice &device) {
    if (!device.isReadable() ||
        (!device.isSequential() &&
         device.size() - device.pos() > MaxSignedContentSize)) {
        return std::nullopt;
    }
    QByteArray data;
    char buffer[64 * 1024];
    while (!device.atEnd()) {
        const auto count = device.read(buffer, sizeof(buffer));
        if (count <= 0 || data.size() + count > MaxSignedContentSize) {
            return std::nullopt;
        }
        data.append(buffer, qsizetype(count));
    }
    return data;
}

int rejectPassphrase(char *, int, int, void *) { return 0; }

EVP_PKEY *loadPkeyFromCertificate(const QSslCertificate &cert) {
    const QByteArray pem = cert.toPem();
    if (pem.isEmpty()) {
        return nullptr;
    }

    BIO *bio = BIO_new_mem_buf(pem.constData(), static_cast<int>(pem.size()));
    if (!bio) {
        return nullptr;
    }

    X509 *x509 = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);

    if (!x509) {
        return nullptr;
    }

    EVP_PKEY *pkey = X509_get_pubkey(x509);
    X509_free(x509);

    if (!pkey) {
        return nullptr;
    }

    if (EVP_PKEY_id(pkey) != EVP_PKEY_ED25519) {
        EVP_PKEY_free(pkey);
        return nullptr;
    }

    return pkey;
}

bool matchingKey(const QSslCertificate &cert, const QByteArray &key) {
    const auto pem = cert.toPem();
    BIO *certBio = BIO_new_mem_buf(pem.constData(), int(pem.size()));
    BIO *keyBio = BIO_new_mem_buf(key.constData(), int(key.size()));
    X509 *certificate =
        certBio ? PEM_read_bio_X509(certBio, nullptr, nullptr, nullptr)
                : nullptr;
    EVP_PKEY *privateKey =
        keyBio ? PEM_read_bio_PrivateKey(keyBio, nullptr, nullptr, nullptr)
               : nullptr;
    const bool matches = certificate && privateKey &&
                         X509_check_private_key(certificate, privateKey) == 1;
    EVP_PKEY_free(privateKey);
    X509_free(certificate);
    BIO_free(keyBio);
    BIO_free(certBio);
    return matches;
}
} // namespace

WingCert &WingCert::instance() {
    static WingCert ins;
    return ins;
}

QString WingCert::signatureFilePath(const QFileInfo &file) {
    return file.absoluteDir().filePath(file.baseName() +
                                       QStringLiteral(".sig"));
}

bool WingCert::verify(const QFileInfo &file,
                      const QByteArray &fingerprint) const {
    QFile content(file.absoluteFilePath());
    return file.isFile() && content.open(QIODevice::ReadOnly) &&
           verify(content, fingerprint, signatureFilePath(file));
}

bool WingCert::verify(QIODevice &content, const QByteArray &fingerprint,
                      const QString &signatureFile) const {
    const auto certificate = m_cs.constFind(fingerprint);
    if (certificate == m_cs.cend() || !isValidCert(certificate.value())) {
        return false;
    }
    auto contents = readSignedContent(content);
    if (!contents) {
        return false;
    }
    const auto payload = contentWithoutSignature(*contents);
    QByteArray sig;
    if (payload.size() != contents->size()) {
        sig = contents->last(ExpectedSigSize);
    }

    if (sig.isEmpty()) {
        const QFileInfo sigInfo(signatureFile);
        if (!sigInfo.exists() || !sigInfo.isFile() || !sigInfo.isReadable()) {
            return false;
        }
        if (sigInfo.size() != ExpectedSigSize) {
            return false;
        }
        QFile fsig(signatureFile);
        if (fsig.open(QIODevice::ReadOnly)) {
            sig = fsig.readAll();
            fsig.close();
        }
    }

    return verifySignature(payload, sig, certificate.value());
}

QByteArrayView WingCert::contentWithoutSignature(QByteArrayView content) {
    if (content.size() >= InternalSigSize) {
        const auto trailer = content.last(InternalSigSize);
        if (trailer.first(MagicSize) == QByteArrayView::fromArray(Magic)) {
            return content.first(content.size() - InternalSigSize);
        }
    }
    return content;
}

QFileInfo WingCert::certLocation(const QByteArray &fprint) {
    auto c = cert(fprint);
    if (c.isNull()) {
        return {};
    }
    return certLocation(c);
}

QFileInfo WingCert::certLocation(const QSslCertificate &cert) {
    return m_certs.value(cert);
}

QSslCertificate WingCert::cert(const QByteArray &fprint) {
    return m_cs.value(fprint);
}

bool WingCert::isSysCert(const QSslCertificate &cert) const {
    if (m_sysCert.isNull()) {
        return false;
    }
    return m_sysCert == cert;
}

QHash<QSslCertificate, QFileInfo> WingCert::certificates() const {
    return m_certs;
}

bool WingCert::isValidFingerPrint(const QSslCertificate &cert) const {
    return m_cs.contains(fingerPrint(cert));
}

QByteArray WingCert::fingerPrint(const QSslCertificate &cert) {
    return cert.digest(QCryptographicHash::Sha256);
}

bool WingCert::isValidCert(const QSslCertificate &cert) {
    // valid crt file but it's invalid
    if (cert.isNull() || cert.isBlacklisted()) {
        return false;
    }

    auto date = QDateTime::currentDateTime();
    if (date < cert.effectiveDate() || date > cert.expiryDate()) {
        return false;
    }
    return true;
}

bool WingCert::verifySignature(QByteArrayView file, QByteArrayView sig,
                               const QSslCertificate &cert) {
    if (cert.isNull()) {
        return false;
    }

    EVP_PKEY *pkey = loadPkeyFromCertificate(cert);
    if (!pkey) {
        return false;
    }

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) {
        EVP_PKEY_free(pkey);
        return false;
    }

    bool ok = false;
    do {
        if (EVP_DigestVerifyInit(ctx, nullptr, nullptr, nullptr, pkey) != 1) {
            break;
        }

        ok = (EVP_DigestVerify(
                  ctx, reinterpret_cast<const unsigned char *>(sig.constData()),
                  static_cast<size_t>(sig.size()),
                  reinterpret_cast<const unsigned char *>(file.constData()),
                  static_cast<size_t>(file.size())) == 1);
    } while (false);

    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(pkey);
    return ok;
}

WingCert::WingCert() {
    // load internal cert
    QFile f(QStringLiteral(":/com.wingsummer.winghex/src/WingCloudStudio.crt"));
    if (f.open(QFile::ReadOnly)) {
        QSslCertificate cert(&f, QSsl::Pem);
        if (!cert.isNull()) {
            if (isValidCert(cert)) {
                m_certs.insert(cert, {});
                m_sysCert = cert;
                m_cs.insert(fingerPrint(cert), cert);
            }
        }
    }

    // load user cert
    QDir data(QCoreApplication::applicationDirPath());
    auto certdir = QStringLiteral("certs");
    if (!data.exists(certdir)) {
        return;
    }

    if (!data.cd(certdir)) {
        return;
    }

    const auto certs =
        data.entryInfoList({"*.crt"}, QDir::Files | QDir::NoSymLinks);
    for (const auto &c : certs) {
        if (c.isHidden()) {
            continue;
        }

        QFile f(c.absoluteFilePath());
        if (f.size() > MaxCertSize) {
            continue;
        }
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        QSslCertificate cert(&f, QSsl::Pem);
        if (cert.isNull() || m_certs.contains(cert)) {
            continue;
        }

        if (FileAccessCheck::canStandardUserWriteFile(c) !=
            FileAccessCheck::Status::Deny) {
            // untrusted cert, maybe modified
            m_certs.insert(cert, c);
            continue;
        }

        if (!isValidCert(cert)) {
            m_certs.insert(cert, c);
            continue;
        }

        m_certs.insert(cert, c);
        m_cs.insert(fingerPrint(cert), cert);
    }
}

bool WingCert::isTrustedCertificate(const QSslCertificate &certificate) const {
    return isValidFingerPrint(certificate) && isValidCert(certificate);
}

QList<QSslCertificate> WingCert::trustedCertificates() const {
    QList<QSslCertificate> trusted;
    for (const auto &certificate : m_cs) {
        if (isValidCert(certificate)) {
            trusted.append(certificate);
        }
    }
    return trusted;
}

bool WingCert::verifyPeer(const QSslCertificate &certificate,
                          const QList<QSslError> &errors) const {
    if (!isTrustedCertificate(certificate)) {
        return false;
    }
    // A registered leaf is explicitly pinned, not implicitly trusted through
    // system CAs. Only chain-trust errors can be replaced by that pin.
    for (const auto &error : errors) {
        switch (error.error()) {
        case QSslError::SelfSignedCertificate:
        case QSslError::SelfSignedCertificateInChain:
        case QSslError::UnableToGetLocalIssuerCertificate:
        case QSslError::UnableToVerifyFirstCertificate:
        case QSslError::CertificateUntrusted:
            break;
        default:
            return false;
        }
    }
    return true;
}

WingCert::ServerConfigurationResult
WingCert::serverConfiguration(const QString &certificateFile,
                              const QString &keyFilePath) const {
    if (!QSslSocket::supportsSsl()) {
        return {ConfigurationError::BackendUnavailable,
                {},
                QStringLiteral("TLS backend is unavailable")};
    }
    QFile certificate(certificateFile);
    QFile keyFile(keyFilePath);
    if (!certificate.open(QIODevice::ReadOnly) ||
        !keyFile.open(QIODevice::ReadOnly) ||
        certificate.size() > MaxCertSize || keyFile.size() > MaxCertSize) {
        return {ConfigurationError::FileError,
                {},
                QStringLiteral(
                    "Cannot read service TLS certificate or private key")};
    }
    const auto chain = QSslCertificate::fromData(certificate.readAll());
    const auto keyData = keyFile.readAll();
    QSslKey key;
    for (const auto algorithm : {QSsl::Rsa, QSsl::Ec, QSsl::Dsa}) {
        key = QSslKey(keyData, algorithm);
        if (!key.isNull()) {
            break;
        }
    }
    if (chain.isEmpty() || !isValidCert(chain.first()) || key.isNull() ||
        !matchingKey(chain.first(), keyData)) {
        return {ConfigurationError::InvalidCredentials,
                {},
                QStringLiteral("Invalid, expired or mismatched service TLS "
                               "certificate and private key")};
    }
    auto configuration = QSslConfiguration::defaultConfiguration();
    configuration.setProtocol(QSsl::TlsV1_2OrLater);
    configuration.setLocalCertificateChain(chain);
    configuration.setPrivateKey(key);
    configuration.setCaCertificates(trustedCertificates());
    configuration.setPeerVerifyMode(QSslSocket::VerifyPeer);
    return {ConfigurationError::None, configuration, {}};
}

WingCert::SignResult WingCert::sign(QByteArrayView content,
                                    const QString &privateKey,
                                    const QByteArray &fingerprint) {
    QFile file(privateKey);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxCertSize) {
        return {SignError::Read,
                {},
                QStringLiteral("Cannot read signing private key")};
    }
    const auto pem = file.readAll();
    BIO *bio = BIO_new_mem_buf(pem.constData(), int(pem.size()));
    EVP_PKEY *key =
        bio ? PEM_read_bio_PrivateKey(bio, nullptr, rejectPassphrase, nullptr)
            : nullptr;
    BIO_free(bio);
    if (!key || EVP_PKEY_base_id(key) != EVP_PKEY_ED25519) {
        EVP_PKEY_free(key);
        return {SignError::Key,
                {},
                QStringLiteral(
                    "An unencrypted Ed25519 PEM private key is required")};
    }
    auto releaseKey = qScopeGuard([key] { EVP_PKEY_free(key); });
    auto &certificates = instance();
    QSslCertificate certificate;
    const auto known = certificates.certificates();
    for (auto it = known.cbegin(); it != known.cend(); ++it) {
        if (fingerPrint(it.key()) == QByteArray::fromHex(fingerprint)) {
            certificate = it.key();
            break;
        }
    }
    if (!isValidCert(certificate) || !matchingKey(certificate, pem)) {
        return {SignError::Certificate,
                {},
                QStringLiteral(
                    "Signing key does not match a valid project certificate")};
    }
    EVP_MD_CTX *context = EVP_MD_CTX_new();
    auto releaseContext = qScopeGuard([context] { EVP_MD_CTX_free(context); });
    size_t size = ExpectedSigSize;
    QByteArray signature(ExpectedSigSize, Qt::Uninitialized);
    if (!context ||
        EVP_DigestSignInit(context, nullptr, nullptr, nullptr, key) != 1 ||
        EVP_DigestSign(
            context, reinterpret_cast<unsigned char *>(signature.data()), &size,
            reinterpret_cast<const unsigned char *>(content.data()),
            size_t(content.size())) != 1 ||
        size != ExpectedSigSize) {
        return {SignError::Sign, {}, QStringLiteral("Ed25519 signing failed")};
    }
    QByteArray result(content.data(), content.size());
    result.append(Magic, MagicSize);
    result.append(signature);
    return {SignError::None, result, {}};
}

bool WingCert::skipsVerification() {
    return Environment::flag("WINGHEX_CERT_SKIP");
}

bool WingCert::requiresCertificate(const QFileInfo &file) {
    return !skipsVerification() &&
           (Environment::flag("WINGHEX_CERT_FORCE_ALL") ||
            FileAccessCheck::canStandardUserWriteFile(file) !=
                FileAccessCheck::Status::Deny);
}
