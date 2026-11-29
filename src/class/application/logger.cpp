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

#include "logger.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QRegularExpression>

#include "applicationmode.h"
#include "class/settings/settingmanager.h"
#include "utilities.h"

Logger::Logger(QObject *parent)
    : QObject(parent),
      m_stream(new QTextStream(ApplicationMode::headless() ? stderr : stdout)) {
    m_stream->device()->setTextModeEnabled(true);

    QString newFileName = QStringLiteral("%1_%2_%3.log")
                              .arg(APP_NAME, WINGHEX_VERSION,
                                   QDateTime::currentDateTime().toString(
                                       QStringLiteral("yyyyMMdd_hhmmsss")));
    QString logPath =
        Utilities::getAppDataPath() + QDir::separator() + QStringLiteral("log");

    QDir logDir;
    logDir.mkpath(logPath);
    logDir.setPath(logPath);

    // clean up log files if too much
    auto logs = logDir.entryInfoList({"*.log"}, QDir::Files, QDir::Time);
    auto total = logs.size();
    for (decltype(total) i = SettingManager::instance().logCount() - 1;
         i < total; ++i) {
        QFile::remove(logs.at(i).absoluteFilePath());
    }

    auto path = logDir.absoluteFilePath(newFileName);
    m_file = QSharedPointer<QFile>(new QFile(path));
    if (m_file->open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_stream->setDevice(m_file.get());
    }

    if (qEnvironmentVariableBool("WINGHEX_DEBUG", false)) {
        setLogLevel(Level::q4DEBUG);
    } else {
#ifdef QT_DEBUG
        setLogLevel(Level::q4DEBUG);
#else
        setLogLevel(Level::q3INFO);
#endif
    }
}

Logger::~Logger() {
    m_stream->flush();
    m_file->close();
}

void Logger::__log(const QString &message) { *m_stream << message << Qt::endl; }

Logger &Logger::instance() {
    static Logger ins;
    return ins;
}

Logger::Level Logger::logLevel() const { return m_level; }

void Logger::logPrint(const QString &message) {
    Q_EMIT instance().sigOnLogMessage(message);
}

void Logger::newLine() { logPrint({}); }

void Logger::trace(const QString &message) {
    auto &ins = instance();
    QString msg = tr("[Trace]") + message;
    ins.__log(msg);
    if (ins.m_level >= q5TRACE) {
        Q_EMIT ins.sigOnLogMessage(msg, q5TRACE);
    }
}

void Logger::warning(const QString &message) {
    auto &ins = instance();
    QString msg = tr("[Warn]") + message;
    ins.__log(msg);
    if (ins.m_level >= q2WARN) {
        Q_EMIT ins.sigOnLogMessage(msg, q2WARN);
    }
}

void Logger::info(const QString &message) {
    auto &ins = instance();
    QString msg = tr("[Info]") + message;
    ins.__log(msg);
    if (ins.m_level >= q3INFO) {
        Q_EMIT ins.sigOnLogMessage(msg, q3INFO);
    }
}

void Logger::debug(const QString &message) {
    auto &ins = instance();
    QString msg = tr("[Debug]") + message;
    ins.__log(msg);
    if (ins.m_level >= q4DEBUG) {
        Q_EMIT ins.sigOnLogMessage(msg, q4DEBUG);
    }
}

void Logger::critical(const QString &message) {
    auto &ins = instance();
    QString msg = tr("[Error]") + message;
    ins.__log(msg);
    if (ins.m_level >= q0FATAL) {
        Q_EMIT ins.sigOnLogMessage(msg, q0FATAL);
    }
}

void Logger::setLogLevel(Level level) { m_level = level; }

QString Logger::getString(Level level) {
    switch (level) {
    case q0FATAL:
        return tr("Critical");
    case q1ERROR:
        return tr("Error");
    case q2WARN:
        return tr("Warning");
    case q3INFO:
        return tr("Information");
    case q4DEBUG:
        return tr("Debug");
    case q5TRACE:
        return tr("Trace");
    default:
        return QString();
    }
}

Logger::Level Logger::defaultLevel() {
#ifdef QT_DEBUG
    return Level::q4DEBUG;
#else
    return Level::q3INFO;
#endif
}
