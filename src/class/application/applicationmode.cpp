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

#include "applicationmode.h"

#include <QCommandLineParser>
#include <QHostAddress>

StartupOptions ApplicationMode::m_options;
bool ApplicationMode::m_initialized = false;

void StartupOptions::configureParser(QCommandLineParser &parser) {
    parser.setApplicationDescription(tr("Binary editor and Luau tools"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({"headless", tr("Run one script without a window")});
    parser.addOption({"live", tr("Keep the headless script service running")});
    parser.addOption(
        {"address", tr("Live service listen address"), "address", "127.0.0.1"});
    parser.addOption({"port", tr("Live service listen port"), "port", "18888"});
    parser.addOption({"cert", tr("Live service TLS certificate"), "file"});
    parser.addOption({"key", tr("Live service TLS private key"), "file"});
    parser.addOption({"diff", tr("Open only the comparison window")});
    parser.addOption({"script", tr("Open only the script editor")});
    parser.addOption(
        {"bytecode", tr("Compile executable bundle modules to bytecode")});
    parser.addOption(
        {"sign-key", tr("Ed25519 private key for bundle signing"), "file"});
    parser.addOption({"compile", tr("Compile a Luau source file or project")});
    parser.addOption({"package", tr("Package a Luau source file or project")});
    parser.addOption(
        {{"o", "output"}, tr("Build output file or directory"), "path"});
    parser.addOption(
        {"optimization", tr("Optimization level (0-2)"), "level", "1"});
    parser.addOption(
        {"debug-level", tr("Debug information level (0-2)"), "level", "1"});
    parser.addPositionalArgument(
        "files", tr("Files to open or script to execute"), "[files...]");
}

void StartupOptions::configureBootstrapParser(QCommandLineParser &parser) {
    configureParser(parser);
    // QApplication consumes these before the authoritative parse. Recognizing
    // them here prevents a valid Qt option from selecting the error backend.
    parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);
    const QStringList valueOptions = {"platform",
                                      "platformpluginpath",
                                      "platformtheme",
                                      "plugin",
                                      "style",
                                      "stylesheet",
                                      "session",
                                      "display",
                                      "geometry",
                                      "font",
                                      "name",
                                      "title",
                                      "visual",
                                      "ncols",
                                      "im",
                                      "inputstyle",
                                      "qwindowgeometry",
                                      "qwindowicon",
                                      "qwindowtitle",
                                      "qmljsdebugger"};
    for (const auto &name : valueOptions) {
        parser.addOption({name, QString(), "value"});
    }
    for (const auto &name :
         {QStringLiteral("reverse"), QStringLiteral("widgetcount"),
          QStringLiteral("testability"), QStringLiteral("nograb"),
          QStringLiteral("dograb"), QStringLiteral("cmap")}) {
        parser.addOption({name, QString()});
    }
}

StartupOptions StartupOptions::parse(QCommandLineParser &parser,
                                     const QStringList &arguments) {
    StartupOptions result;
    const bool valid = parser.parse(arguments);
    const bool headless = parser.isSet(QStringLiteral("headless"));
    const bool diff = parser.isSet(QStringLiteral("diff"));
    const bool script = parser.isSet(QStringLiteral("script"));
    const bool compile = parser.isSet(QStringLiteral("compile"));
    const bool package = parser.isSet(QStringLiteral("package"));
    if (compile) {
        result.m_mode = StartupMode::Compile;
    } else if (package) {
        result.m_mode = StartupMode::Package;
    } else if (headless) {
        result.m_mode = StartupMode::Headless;
    } else if (diff) {
        result.m_mode = StartupMode::Diff;
    } else if (script) {
        result.m_mode = StartupMode::Script;
    }
    result.m_bytecode = parser.isSet(QStringLiteral("bytecode"));
    result.m_signKey = parser.value(QStringLiteral("sign-key"));
    result.m_optimizationSpecified =
        parser.isSet(QStringLiteral("optimization"));
    result.m_debugSpecified = parser.isSet(QStringLiteral("debug-level"));
    result.m_output = parser.value(QStringLiteral("output"));
    bool optimizationOk = false;
    bool debugOk = false;
    result.m_optimizationLevel =
        parser.value(QStringLiteral("optimization")).toInt(&optimizationOk);
    result.m_debugLevel =
        parser.value(QStringLiteral("debug-level")).toInt(&debugOk);
    const bool buildOptions = parser.isSet(QStringLiteral("output")) ||
                              parser.isSet(QStringLiteral("optimization")) ||
                              parser.isSet(QStringLiteral("debug-level"));
    result.m_live = parser.isSet(QStringLiteral("live"));
    result.m_informationRequested = parser.isSet(QStringLiteral("help")) ||
                                    parser.isSet(QStringLiteral("version"));
    result.m_files = parser.positionalArguments();
    result.m_address = parser.value(QStringLiteral("address"));
    result.m_certificate = parser.value(QStringLiteral("cert"));
    result.m_privateKey = parser.value(QStringLiteral("key"));
    bool portOk = false;
    const auto port = parser.value(QStringLiteral("port")).toUInt(&portOk);
    result.m_port = quint16(port);
    const QHostAddress address(result.m_address);
    const bool serviceOptions = parser.isSet(QStringLiteral("address")) ||
                                parser.isSet(QStringLiteral("port")) ||
                                parser.isSet(QStringLiteral("cert")) ||
                                parser.isSet(QStringLiteral("key"));
    if ((result.m_bytecode || !result.m_signKey.isEmpty()) && !package) {
        result.m_error = tr("--bytecode and --sign-key require --package");
    } else if (!valid) {
        result.m_error = parser.errorText();
    } else if (int(headless) + int(diff) + int(script) + int(compile) +
                   int(package) >
               1) {
        result.m_error = tr("--headless, --diff, --script, --compile and "
                            "--package are mutually exclusive");
    } else if (result.m_live && !headless) {
        result.m_error = tr("--live requires --headless");
    } else if (!result.informationRequested()) {
        if (buildOptions && !result.buildRequested()) {
            result.m_error = tr("--output, --optimization and --debug-level "
                                "require --compile or --package");
        } else if (result.buildRequested() &&
                   (result.m_files.size() != 1 || result.m_output.isEmpty() ||
                    !optimizationOk || !debugOk ||
                    result.m_optimizationLevel < 0 ||
                    result.m_optimizationLevel > 2 || result.m_debugLevel < 0 ||
                    result.m_debugLevel > 2)) {
            result.m_error = tr("Build modes require one input, --output, and "
                                "compiler levels between 0 and 2");
        } else if (serviceOptions && !result.m_live) {
            result.m_error = tr("--address, --port, --cert and --key require "
                                "--headless --live");
        } else if (result.m_live && !result.m_files.isEmpty()) {
            result.m_error =
                tr("--headless --live does not accept script arguments");
        } else if (result.m_live &&
                   (!portOk || port > 65535 || address.isNull())) {
            result.m_error = tr("Invalid live service address or port");
        } else if (result.m_live && (result.m_certificate.isEmpty() !=
                                     result.m_privateKey.isEmpty())) {
            result.m_error = tr("--cert and --key must be provided together");
        } else if (result.m_live && !address.isLoopback() &&
                   result.m_certificate.isEmpty()) {
            result.m_error =
                tr("Non-loopback service addresses require --cert and --key");
        } else if (headless && !result.m_live && result.m_files.size() != 1) {
            result.m_error = tr("--headless requires exactly one script");
        } else if (diff && result.m_files.size() > 2) {
            result.m_error = tr("--diff accepts at most two files");
        }
    }
    return result;
}

void ApplicationMode::initialize(const StartupOptions &options) {
    Q_ASSERT(!m_initialized);
    m_options = options;
    m_initialized = true;
}

bool ApplicationMode::headless() {
    return m_options.mode() == StartupMode::Headless;
}

bool ApplicationMode::live() { return m_options.live(); }

bool ApplicationMode::hasMainWindow() {
    return m_options.mode() == StartupMode::Full;
}
