#include "MainWindowTest.h"

#include <QAbstractButton>
#include <QDir>
#include <QMessageBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTest>
#include <QToolButton>

using namespace Qt::StringLiterals;

namespace {

/// The fixture shared by every class.
std::unique_ptr<MainWindowFixture> shared;

} // namespace

void MainWindowTest::createFixture()
{
    shared = std::make_unique<MainWindowFixture>();
}

void MainWindowTest::destroyFixture()
{
    shared.reset();
}

MainWindowTest::MainWindowTest()
    : m_dir(shared->dir)
    , m_theme(shared->theme)
    , m_settings(shared->settings)
    , m_library(shared->library)
    , m_locker(shared->locker)
    , m_protector(shared->protector)
    , m_window(shared->window)
    , m_trust(shared->trust)
    , m_translator(shared->translator)
    , m_prod(shared->prod)
    , m_web1(shared->web1)
    , m_web2(shared->web2)
    , m_serial(shared->serial)
{}

void MainWindowTest::setUpWindow()
{
    QStandardPaths::setTestModeEnabled(true);
    // TERMNIX_TEST_LANGUAGE (such as `ru`) shows the window in a translation.
    if (const QString language = qEnvironmentVariable("TERMNIX_TEST_LANGUAGE");
        !language.isEmpty()) {
        QVERIFY(m_translator.load(u":/i18n/termnix_"_s + language));
        QCoreApplication::installTranslator(&m_translator);
    }
    QFont font = QApplication::font();
    font.setPixelSize(16);
    QApplication::setFont(font);
    m_theme = std::make_unique<ui::Theme>();
    m_theme->setTheme(ui::PaletteId::GitHub, false);
    m_theme->apply();
    m_settings = std::make_unique<Settings>();
    m_settings->setConnectAllSplit(false);
    // The shortcuts start from their defaults, whatever an earlier run changed.
    shared->shortcuts = std::make_unique<app::Shortcuts>(*m_settings);
    shared->shortcuts->resetAll();
    shared->schemes = std::make_unique<app::OwnSchemes>();
    auto library = core::Library::open(m_dir.filePath(u"library.db"_s),
                                       core::crypto::randomBytes(core::crypto::KeySize));
    QVERIFY(library.has_value());
    m_library = std::move(*library);
    m_locker = std::make_unique<app::Locker>(m_library.get(), *m_settings);
    m_protector = std::make_unique<app::Protector>(m_library.get());
    m_window = std::make_unique<app::MainWindow>(m_library.get(), *m_settings, m_locker.get(),
                                                 m_protector.get());
    m_window->resize(1280, 800);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    // Host key questions are answered by trusting, as a person would on the stand.
    connect(&m_trust, &QTimer::timeout, &m_trust, [] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            for (QAbstractButton *b : box->buttons()) {
                if (box->buttonRole(b) == QMessageBox::AcceptRole) {
                    b->click();
                }
            }
        }
    });
    m_trust.start(100);
}

void MainWindowTest::fill()
{
    const QString work =
        *m_library->saveCollection({.name = u"Work"_s, .color = u"blue"_s, .icon = u"Globe"_s});
    m_prod = *m_library->saveCollection(
        {.parentId = work,
         .name = u"Production"_s,
         .description = u"Customer-facing servers. Changes go through the release checklist."_s,
         .color = u"red"_s,
         .icon = u"Rocket"_s});
    QVERIFY(m_library->saveCollection(
        {.parentId = work, .name = u"Staging"_s, .color = u"amber"_s, .icon = u"Tools"_s}));
    const QString home = *m_library->saveCollection(
        {.name = u"Home lab"_s, .color = u"green"_s, .icon = u"Desktop"_s});
    const QString net = *m_library->saveCollection(
        {.parentId = home, .name = u"Network"_s, .color = u"teal"_s, .icon = u"Router"_s});
    const QString stand = qEnvironmentVariable("TERMNIX_TEST_STAND", u"127.0.0.1"_s);
    const auto host = [&](const QString &collection, const QString &name, const QString &icon,
                          core::Protocol protocol, int port) {
        core::Host h;
        h.collectionId = collection;
        h.name = name;
        h.icon = icon;
        h.protocol = protocol;
        h.address = stand;
        h.port = port;
        h.credentials.user = u"termnix"_s;
        h.credentials.password = u"termnix"_s;
        h.credentials.useAgent = false;
        return h;
    };
    core::Host web1 = host(m_prod, u"web-01"_s, u"Server"_s, core::Protocol::Ssh, 2222);
    web1.favorite = true;
    m_web1 = *m_library->saveHost(web1);
    core::Host web2 = host(m_prod, u"web-02"_s, u"Server"_s, core::Protocol::Ssh, 2222);
    web2.description = u"Second application node behind the load balancer."_s;
    m_web2 = *m_library->saveHost(web2);
    core::Host db = host(m_prod, u"db-primary"_s, u"Database"_s, core::Protocol::Ssh, 2222);
    db.color = u"orange"_s;
    QVERIFY(m_library->saveHost(db));
    QVERIFY(m_library->saveHost(
        host(net, u"core-router"_s, u"Router"_s, core::Protocol::Telnet, 2323)));
    QVERIFY(
        m_library->saveHost(host(net, u"opnsense"_s, u"Firewall"_s, core::Protocol::Ssh, 2222)));
    core::Host serial = host(QString(), u"esp32 console"_s, u"Cpu"_s, core::Protocol::Serial, 0);
    serial.serial.device = u"/dev/ttyUSB0"_s;
    m_serial = *m_library->saveHost(serial);
    core::Host vps = host(QString(), u"personal-vps"_s, u"Cloud"_s, core::Protocol::Ssh, 2222);
    vps.color = u"sky"_s;
    QVERIFY(m_library->saveHost(vps));
}

app::TabBar *MainWindowTest::tabs() const
{
    return m_window->findChild<app::TabBar *>();
}

bool MainWindowTest::keychainButtonActive() const
{
    return std::ranges::any_of(sidebar()->findChildren<QToolButton *>(),
                               [](QToolButton *b) { return b->property("active").toBool(); });
}

app::Sidebar *MainWindowTest::sidebar() const
{
    return m_window->findChild<app::Sidebar *>();
}

QWidget *MainWindowTest::currentTab() const
{
    auto *stack = m_window->findChild<QStackedWidget *>(u"tabPages"_s);
    return stack ? stack->currentWidget() : nullptr;
}

void MainWindowTest::snapshot(const QString &name, QWidget *widget)
{
    const QString dir = qEnvironmentVariable("TERMNIX_TEST_SCREENSHOTS");
    if (dir.isEmpty()) {
        return;
    }
    QTest::qWait(150);
    QDir().mkpath(dir);
    (widget ? widget : m_window.get())->grab().save(dir + u'/' + name + u".png"_s);
}

int runMainWindowTests(int argc, char **argv, const QList<int (*)(int, char **)> &classes)
{
    // The tests have no system keyring, so that they never touch the person's own.
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");
    QApplication app(argc, argv);
    QApplication::setAttribute(Qt::AA_Use96Dpi, true);
    QTEST_SET_MAIN_SOURCE_PATH
    MainWindowTest::createFixture();
    int failures = 0;
    for (const auto run : classes) {
        failures += run(argc, argv);
    }
    MainWindowTest::destroyFixture();
    return failures;
}
