#include <QApplication>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include "class/application/logger.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"

// Only appearance and logging are substituted. Persistence, validation and
// reset execute the production SettingManager implementation.
ThemeManager::ThemeManager() = default;
ThemeManager::~ThemeManager() = default;

ThemeManager &ThemeManager::instance() {
    static ThemeManager manager;
    return manager;
}

void ThemeManager::setTheme(Theme) {}

Logger::Level Logger::defaultLevel() { return Logger::q3INFO; }

namespace {
void configure(const QString &path) {
    QCoreApplication::setOrganizationName(QStringLiteral(APP_ORG));
    QCoreApplication::setApplicationName(QStringLiteral(APP_NAME));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, path);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, path);
}
} // namespace

class PayloadSettingsTests : public QObject {
    Q_OBJECT
private slots:

    void persistedBudget_data() {
        QTest::addColumn<QVariant>("value");
        QTest::addColumn<int>("expected");
        QTest::newRow("missing") << QVariant() << 16;
        QTest::newRow("minimum") << QVariant(1) << 1;
        QTest::newRow("maximum") << QVariant(1024) << 1024;
        QTest::newRow("lower-clamp") << QVariant(-100) << 1;
        QTest::newRow("upper-clamp") << QVariant(qint64(5000000000)) << 1024;
        QTest::newRow("invalid") << QVariant(QStringLiteral("invalid")) << 16;
    }

    void persistedBudget() {
        QFETCH(QVariant, value);
        QFETCH(int, expected);
        QTemporaryDir directory;
        configure(directory.path());
        if (value.isValid()) {
            QSettings settings(QStringLiteral(APP_ORG),
                               QStringLiteral(APP_NAME));
            settings.setValue(QStringLiteral("editor.payloadMemoryMiB"), value);
            settings.sync();
        }
        QProcess probe;
        probe.start(QCoreApplication::applicationFilePath(),
                    {QStringLiteral("--budget-probe"), directory.path(),
                     QString::number(expected)});
        QVERIFY(probe.waitForFinished());
        QCOMPARE(probe.exitCode(), 0);
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 4 && args[1] == QStringLiteral("--budget-probe")) {
        configure(args[2]);
        auto &settings = SettingManager::instance();
        if (settings.editorPayloadMemoryMiB() != args[3].toInt()) {
            return 1;
        }
        settings.setEditorPayloadMemoryMiB(0);
        if (settings.editorPayloadMemoryMiB() != 1) {
            return 2;
        }
        settings.setEditorPayloadMemoryMiB(5000);
        if (settings.editorPayloadMemoryMiB() != 1024) {
            return 3;
        }
        {
            QSettings persisted(QStringLiteral(APP_ORG),
                                QStringLiteral(APP_NAME));
            if (persisted.value(QStringLiteral("editor.payloadMemoryMiB"))
                    .toInt() != 1024) {
                return 4;
            }
        }
        settings.reset(SettingManager::Editor);
        if (settings.editorPayloadMemoryMiB() != 16) {
            return 5;
        }
        QSettings persisted(QStringLiteral(APP_ORG), QStringLiteral(APP_NAME));
        return persisted.value(QStringLiteral("editor.payloadMemoryMiB"))
                           .toInt() == 16
                   ? 0
                   : 6;
    }
    PayloadSettingsTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tst_payloadsettings.moc"
