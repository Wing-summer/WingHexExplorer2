/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
**
** Permission is hereby granted, free of charge, to any person obtaining a copy
** of this software and associated documentation files (the "Software"), to deal
** in the Software without restriction, including without limitation the rights
** to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
** copies of the Software, and to permit persons to whom the Software is
** furnished to do so.
**
** THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
** IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
** FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
** AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
** LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
** OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
** THE SOFTWARE.
** =============================================================================
*/

#include "testplugin.h"

#include <ctime>
#include <limits>
#include <type_traits>
#include <utility>

#include <QApplication>
#include <QDateTime>
#include <QMenu>
#include <QPainter>
#include <QTimeZone>
#include <QtEndian>

#include "WingPlugin/binding/exception.h"

#include "testform.h"
#include "testsettingpage.h"
#include "testwingeditorviewwidget.h"

// 注意：所有提供的脚本接口函数都不是线程安全的，只是测试

static QString formatTime(const QByteArray &bytes, bool littleEndian) {
    if (bytes.size() < qsizetype(sizeof(std::time_t))) {
        return {};
    }
    using Time = std::conditional_t<sizeof(std::time_t) == 8, qint64, qint32>;
    const auto seconds = littleEndian
                             ? qFromLittleEndian<Time>(bytes.constData())
                             : qFromBigEndian<Time>(bytes.constData());
    if (seconds < std::numeric_limits<qint64>::min() / 1000 ||
        seconds > std::numeric_limits<qint64>::max() / 1000) {
        return {};
    }
    return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC)
        .toString(Qt::ISODate);
}

TestPlugin::TestPlugin() : WingHex::IWingPlugin() {
    // 在构造函数中，所有的 API 都无法调用。插件的翻译文件也不会自动加载。
    // 在构造函数中，仅适合做一些为初始化准备的操作。

    // 插件的语言文件会在初始化前自动加载，如果初始化失败则会被卸载
    // 初始化会传递一个配置类，插件系统会统一管理放到统一的地方，使用 INI 保存
    // 你可以自行管理，但不建议，统一管理方便使用者备份和转移插件配置
}

TestPlugin::~TestPlugin() { destoryTestShareMem(); }

bool TestPlugin::init(const std::unique_ptr<QSettings> &set) {
    auto v = set->value("Test", 0).toInt();
    // 如果你之前启动过且正常推出，这个值一定是 5
    qDebug() << v;

    return true;
}

static void requireRegistration(bool accepted, const QString &operation) {
    if (!accepted) {
        throw WingScriptBind::ScriptException(
            WingScriptBind::Exception::RegistrationFailed, operation);
    }
}

void TestPlugin::onRegisterHostService(HostServiceRegistrar &services) {
    requireRegistration(
        services.subscribe(packupEvent(RegisteredEvent::AppReady,
                                       RegisteredEvent::HexEditorViewPaint)),
        QStringLiteral("subscribe"));
    if (!services.uiAvailable()) {
        return;
    }

    requireRegistration(
        services.addNumberTableItem(QStringLiteral("time_t"), formatTime),
        QStringLiteral("addNumberTableItem"));

    m_tform = createDialog(new TestForm(this));
    if (m_tform == nullptr) {
        throw tr("Could not create the test dialog.");
    }

    m_tform->setMaximumHeight(500);

    using TBInfo = WingHex::WingRibbonToolBoxInfo;
    auto tb = new QToolButton;

    // 这里有一个约定，对于含有图片的，前缀应为：/images/插件的 PUID
    // 其他资源，前缀应为：/res/插件的 PUID 或 /resources/插件的 PUID
    // 如果想省劲，可以统一为 /插件的 PUID，但别一个 / 完事。
    // 这很容易发生资源文件冲突！！！
    tb->setIcon(standardIcon(WingHex::StandardIcon::Plugin));
    tb->setText(tr("Test"));
    connect(tb, &QToolButton::clicked, this, [=] {
        if (m_tform) {
            m_tform->show();
            m_tform->raise();
        }
    });

    const QIcon btnIcon = standardIcon(WingHex::StandardIcon::Settings);

    requireRegistration(services.addRibbonToolBox(createRibbonToolBox(
                            WingHex::WingRibbonCatagories::PLUGIN,
                            WingHex::createToolBox(tr("TestPlugin"), tb))),
                        QStringLiteral("addRibbonToolBox"));

    auto rtb = WingHex::createRibbonToolBox(QStringLiteral("TestPlugin"),
                                            tr("TestPlugin"));
    for (int i = 0; i < 3; ++i) {
        TBInfo::Toolbox tbtb;
        tbtb.name = tr("TestPlugin") + QStringLiteral("(%1)").arg(i);
        for (int y = 0; y < 5; ++y) {
            tbtb.tools << createToolButton(
                btnIcon,
                tr("Button - ") + QStringLiteral("(%1, %2)").arg(i).arg(y),
                this, [this] {
                    auto tb = qobject_cast<QToolButton *>(sender());
                    msgInformation(nullptr, tr("Click"), tb->text());
                });
        }
        rtb.toolboxs.append(tbtb);
    }
    requireRegistration(services.addRibbonToolBox(rtb),
                        QStringLiteral("addRibbonToolBox"));

    m_setpages = {new TestSettingPage(QStringLiteral("Test1"),
                                      QStringLiteral("This is a Test1"), true),
                  new TestSettingPage(QStringLiteral("Test2"),
                                      QStringLiteral("This is a Test2"),
                                      false)};

    for (auto *page : std::as_const(m_setpages)) {
        requireRegistration(services.addSettingPage(page),
                            QStringLiteral("addSettingPage"));
    }

    // DockWidget test
    auto lbl = new QLabel(QStringLiteral("DockTest1"));
    lbl->setAlignment(Qt::AlignCenter);
    m_dockLabel = lbl;
    requireRegistration(
        services.addDockWidget(WingHex::createWingDockWidget(
            QStringLiteral("DockTest1"), lbl, Qt::LeftDockWidgetArea)),
        QStringLiteral("addDockWidget"));

    auto ev = QSharedPointer<TestWingEditorViewWidget::Creator>::create();
    requireRegistration(services.addEditorViewWidget(ev),
                        QStringLiteral("addEditorViewWidget"));

    auto *menu = new QMenu(QStringLiteral("TestPlugin"));
    auto micon = QIcon(QStringLiteral(":/images/TestPlugin/images/device.svg"));
    menu->setIcon(micon);
    menu->addAction(QStringLiteral("Raise Plugin View"), this, [this]() {
        if (m_curContext) {
            auto ws = m_curContext->currentPluginEditorWidgets();
            if (!ws.isEmpty()) {
                auto w = ws.first();
                w->raiseView();
            }
        }
    });
    menu->addSeparator();
    for (int i = 0; i < 5; ++i) {
        auto a = new QAction(
            micon, QStringLiteral("Test - ") + QString::number(i), menu);
        connect(a, &QAction::triggered, this, [this, a]() {
            msgInformation(nullptr, QStringLiteral("Test"), a->text());
        });
        menu->addAction(a);
    }

    requireRegistration(services.setHexContextMenu(menu),
                        QStringLiteral("setHexContextMenu"));
}

void TestPlugin::unload(std::unique_ptr<QSettings> &set) {
    // 设个数字，那就是 5 测试一下配置是否正常工作
    set->setValue("Test", 5);

    for (auto &p : m_setpages) {
        p->deleteLater();
    }

    if (m_dockLabel) {
        m_dockLabel->deleteLater();
    }

    if (m_tform) {
        m_tform->close();
        m_tform->deleteLater();
    }
}

const QString TestPlugin::pluginName() const { return tr("TestPlugin"); }

const QString TestPlugin::pluginComment() const {
    return tr("A Test Plugin for WingHexExplorer2.");
}

QString TestPlugin::retranslate(const QString &str) {
    return QApplication::tr(str.toLatin1());
}

QVector<QColor> TestPlugin::colorTable() {
    return {Qt::red, Qt::green, Qt::blue};
}

void TestPlugin::test_a() { logDebug(__FUNCTION__); }

void TestPlugin::test_b(const QString &b) {
    logWarn(__FUNCTION__ + QStringLiteral(" : ") % b);
}

void TestPlugin::test_c(const QVector<int> &c) {
    auto content = __FUNCTION__ + QStringLiteral(" : { ");
    if (!c.isEmpty()) {
        content += QString::number(c.first());

        for (QVector<int>::size_type i = 1; i < c.size(); ++i) {
            content += (QStringLiteral(", ") + QString::number(c.at(i)));
        }
    }

    content += QStringLiteral(" }");

    logWarn(content);
}

void TestPlugin::test_d(const QVariantHash &d) {
    auto content = __FUNCTION__ + QStringLiteral(" : { ");
    if (!d.isEmpty()) {
        QStringList hash;
        for (auto p = d.constKeyValueBegin(); p != d.constKeyValueEnd(); p++) {
            hash.append(QStringLiteral("{ ") + p->first + QStringLiteral(", ") +
                        p->second.toString() + QStringLiteral(" }"));
        }

        content += hash.join(", ");
    }
    content += QStringLiteral(" }");
    logWarn(content);
}

bool TestPlugin::test_e() {
    logWarn(__FUNCTION__);
    return true;
}

QByteArray TestPlugin::test_f() {
    logWarn(__FUNCTION__);
    return "wingsummer";
}

QString TestPlugin::test_g() {
    logWarn(__FUNCTION__);
    return "wingsummer";
}

QVariantHash TestPlugin::test_h() {
    QVariantHash hash;
    constexpr auto str = "wingsummer";
    auto t = qstrlen(str);
    for (int i = 0; i < t; ++i) {
        hash.insert(QChar(str[i]), i);
    }
    return hash;
}

void TestPlugin::test_a(const WingHex::SenderInfo &sender) {
    Q_UNUSED(sender);
    test_a();
}

void TestPlugin::test_b(const WingHex::SenderInfo &sender, const QString &b) {
    Q_UNUSED(sender);
    test_b(b);
}

QString TestPlugin::test_g(const WingHex::SenderInfo &sender) {
    Q_UNUSED(sender);
    return test_g();
}

QString TestPlugin::test_i(const WingHex::SenderInfo &sender,
                           const QString &i) {
    Q_UNUSED(sender);
    logWarn(__FUNCTION__);
    logWarn(i);
    return i;
}

QString TestPlugin::test_j(const WingHex::SenderInfo &sender, int a, int b) {
    return QString::number(a + b);
}

bool TestPlugin::createTestShareMem(const QString &nameID) {
    if (m_tsharemem) {
        return false;
    }

    if (nameID.isEmpty()) {
        return false;
    }

    m_tsharemem = new QSharedMemory(nameID, this);

    if (!m_tsharemem->create(20)) {
        return false;
    }
    auto buffer = m_tsharemem->data();
    std::memset(buffer, 0, 20);
    const char data[] = "WingSummer";
    std::memcpy(buffer, data, sizeof(data));
    return true;
}

bool TestPlugin::destoryTestShareMem() {
    if (m_tsharemem) {
        // don't try to destory the share memory
        // if it's opened, it will cause freeze
        // but it's ok with `shmem`
        bool used = true;
        auto ret = invokeService(QStringLiteral("shmem"), "isShareMemUsed",
                                 qReturnArg(used));
        if (!ret || ret && !used) {
            m_tsharemem->detach();
            delete m_tsharemem;
            m_tsharemem = nullptr;
            return true;
        }
    }
    return false;
}

void TestPlugin::printLogTestSharedMemData() {
    logWarn(QByteArray(reinterpret_cast<const char *>(m_tsharemem->data()), 20)
                .toHex(' '));
}

void TestPlugin::setPluginMetaTestEnabled(bool b) {
    if (b != m_enableMeta) {
        m_enableMeta = b;
        for (auto &i : TestWingEditorViewWidget::instances()) {
            i->setEnableMeta(b);
        }
    }
}

bool TestPlugin::pluginMetaTestEnabled() { return m_enableMeta; }

void TestPlugin::testCrash() {
    // if you want to reproduce nullptr deferenced,
    // you can use this example. 'volatile' is important in release mode
    // volatile int *a = nullptr;
    // (*a)++;

    abort();
}

void TestPlugin::eventReady() {
    bool ret;
    invokeService(QStringLiteral("WingAngelAPI"), "execCode",
                  Qt::AutoConnection, qReturnArg(ret),
                  QStringLiteral(R"(println("Hello, this is TestPlugin!");)"));
}

void TestPlugin::onRegisterScriptService(WingScriptBind::ScopeBuilder scope) {
    scope.addFunction("test_a", [this] { test_a(); });
    scope.addFunction("test_b",
                      [this](const QString &value) { test_b(value); });
    scope.addFunction("test_c",
                      [this](const QVector<int> &value) { test_c(value); });
    scope.addFunction("test_d",
                      [this](const QVariantHash &value) { test_d(value); });
    scope.addFunction("test_e", [this] { return test_e(); });
    scope.addFunction("test_f", [this] { return test_f(); });
    scope.addFunction("test_g", [this] { return test_g(); });
    scope.addFunction("test_h", [this] { return test_h(); });
    scope.addFunction("createTestShareMem", [this](const QString &name) {
        return createTestShareMem(name);
    });
    scope.addFunction("destoryTestShareMem",
                      [this] { return destoryTestShareMem(); });
    scope.addFunction("printLogTestSharedMemData",
                      [this] { printLogTestSharedMemData(); });
    scope.addFunction("colorTable", [this] { return colorTable(); });
    scope.addFunction("colorTableNew", [this] { return colorTable(); });
    scope.addFunction("setPluginMetaTestEnabled", [this](bool enabled) {
        setPluginMetaTestEnabled(enabled);
    });
    scope.addFunction("pluginMetaTestEnabled",
                      [this] { return pluginMetaTestEnabled(); });
    scope.addFunction("testCrash", [this] { testCrash(); });
    scope.addFunction("testAdd",
                      [](int left, int right) { return left + right; });
    scope.addFunction(
        "definition_echo", [](int value) { return value; },
        [](const QString &value) { return value; });
    scope.addFunction("raiseScriptException", [] {
        throw WingScriptBind::ScriptException(
            WingScriptBind::Exception::RuntimeError,
            QStringLiteral("raiseScriptException"));
    });

    struct TestObj {
        TestObj() = default;

        explicit TestObj(int value) : m_v(value) {}

        int getV() const { return m_v; }

        int m_v = 0;
    };

    scope.beginClass<TestObj>("TestObj")
        .addConstructor<void (*)(), void (*)(int)>()
        .addFunction("getV", &TestObj::getV)
        .addData("value", &TestObj::m_v);

    scope.finalizeDefinitionFile();
}

void TestPlugin::onPaintHexEditorView(QPainter *painter, QWidget *w,
                                      WingHex::HexEditorContext *context) {
    Q_UNUSED(context);
    painter->save();
    auto font = painter->font();
    auto metric = QFontMetrics(font);
    auto str = QStringLiteral("TestPlugin");
    auto len = metric.horizontalAdvance(str);
    auto height = metric.height();
    auto pen = painter->pen();
    auto color = pen.color();
    color.setAlpha(180);
    pen.setColor(color);
    painter->setPen(pen);
    constexpr auto padding = 2;
    auto rect = w->rect();
    painter->drawText(rect.right() - len - padding, height + padding, str);
    painter->restore();
}

void TestPlugin::prepareCallEditorContext(WingHex::HexEditorContext *context) {
    m_curContext = context;
}

void TestPlugin::finishCallEditorContext(WingHex::HexEditorContext *) {
    m_curContext = nullptr;
}
