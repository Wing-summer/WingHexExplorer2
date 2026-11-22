#ifndef LOCALIZEDMETADATA_H
#define LOCALIZEDMETADATA_H

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

class LocalizedMetadata {
public:
    // Missing optional metadata, a string, or a locale-to-string object.
    static inline bool isString(const QJsonValue &value) {
        if (value.isUndefined() || value.isString()) {
            return true;
        }
        if (!value.isObject()) {
            return false;
        }
        const auto object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (!it.value().isString()) {
                return false;
            }
        }
        return true;
    }

    // Script metadata may contain a direct string or an object keyed by locale.
    static inline QString string(const QJsonValue &value,
                                 const QString &language) {
        if (value.isString()) {
            return value.toString();
        }
        if (value.isObject()) {
            const auto object = value.toObject();
            for (const auto &locale : {language, QStringLiteral("en_US")}) {
                const auto text = object.value(locale);
                if (text.isString() && !text.toString().trimmed().isEmpty()) {
                    return text.toString();
                }
            }
        }
        return {};
    }
};

#endif // LOCALIZEDMETADATA_H
