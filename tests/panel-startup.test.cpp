#include "../components/Backend.h"
#include "../components/SoundBackend.h"
#include "../components/ScreenshotBackend.h"
#include <QtTest>
#include <QFile>
#include <QTemporaryDir>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QDBusVirtualObject>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QScopeGuard>

namespace {
// Repeater delegates are only in the visual tree, so walk childItems.
QQuickItem *findVisualItem(QQuickItem *parent, const QString &name) {
    for (QQuickItem *child : parent->childItems()) {
        if (child->objectName() == name) return child;
        if (QQuickItem *found = findVisualItem(child, name)) return found;
    }
    return nullptr;
}
}

class MprisStub : public QDBusVirtualObject {
public:
    bool playing = false;
    QString lastCommand;
    QVariantList lastArguments;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        if (message.interface() == QLatin1String("org.freedesktop.DBus.Properties")) {
            const QVariantMap metadata{{QStringLiteral("xesam:title"), QStringLiteral("Bus song")},
                {QStringLiteral("xesam:artist"), QStringList{QStringLiteral("Bus artist")}},
                {QStringLiteral("mpris:length"), qlonglong(180000000)},
                {QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath("/track/1"))}};
            const QVariantMap properties{{QStringLiteral("Metadata"), metadata},
                {QStringLiteral("Position"), qlonglong(4000000)},
                {QStringLiteral("PlaybackStatus"), playing ? QStringLiteral("Playing") : QStringLiteral("Paused")}};
            connection.send(message.createReply(QVariantList{properties}));
        } else {
            lastCommand = message.member();
            lastArguments = message.arguments();
            connection.send(message.createReply());
        }
        return true;
    }
};

class PanelStartupTest : public QObject {
    Q_OBJECT
    QTemporaryDir directory;
    QByteArray originalPath;
    QByteArray originalConfig;
    QString logPath;

    QByteArray calls() {
        QFile file(logPath);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    void clearCalls() { QFile file(logPath); QVERIFY(file.open(QIODevice::WriteOnly)); }
private slots:
    void initTestCase() {
        QVERIFY(directory.isValid());
        QQuickWindow::setSceneGraphBackend("software");
        originalPath = qgetenv("PATH");
        originalConfig = qgetenv("XDG_CONFIG_HOME");
        qputenv("PATH", directory.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", directory.path().toUtf8());
        logPath = directory.filePath("calls");
        qputenv("PANEL_TEST_CALLS", logPath.toUtf8());
        const QByteArray script = R"shell(#!/bin/sh
echo "$0 $*" >> "$PANEL_TEST_CALLS"
if [ -n "$PANEL_TEST_DELAY" ]; then /bin/sleep "$PANEL_TEST_DELAY"; fi
if [ "$PANEL_TEST_FAIL" = yes ]; then exit 1; fi
case "$0" in
*/nmcli)
 case "$*" in
 '-t radio wifi') echo enabled ;;
 *TYPE,STATE,CONNECTION*) echo 'wifi:connected:Office' ;;
 *ACTIVE,SSID,SIGNAL,SECURITY*) echo 'yes:Office:80:WPA2' ;;
 *NAME,TYPE*) echo 'Office:802-11-wireless' ;;
 esac ;;
*/bluetoothctl)
 case "$1" in
 show) printf 'Powered: yes\n' ;;
 devices) echo 'Device 11:22:33:44:55:66 Headphones' ;;
 info) printf 'Name: Headphones\nPaired: yes\nTrusted: yes\nConnected: yes\n' ;;
 esac ;;
*/playerctl)
 case "$*" in
 '-l') echo sample ;;
 *metadata*) printf 'Song\037Artist\037120000000\n' ;;
 *position*) echo 12.5 ;;
 *status*) echo Playing ;;
 esac ;;
*/cava) exec /bin/sleep 30 ;;
*/gjs) echo '{"type":"ready"}'; exec /bin/sleep 30 ;;
esac
)shell";
        for (const QString &name : {QStringLiteral("nmcli"), QStringLiteral("bluetoothctl"),
                 QStringLiteral("playerctl"), QStringLiteral("cava"), QStringLiteral("gjs")}) {
            QFile file(directory.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(script);
            file.close();
            QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        }
    }
    void init() {
        clearCalls();
        qunsetenv("PANEL_TEST_DELAY");
        qunsetenv("PANEL_TEST_FAIL");
    }
    void cleanupTestCase() {
        qputenv("PATH", originalPath);
        if (originalConfig.isEmpty()) qunsetenv("XDG_CONFIG_HOME");
        else qputenv("XDG_CONFIG_HOME", originalConfig);
        qunsetenv("PANEL_TEST_CALLS");
        qunsetenv("PANEL_TEST_DELAY");
        qunsetenv("PANEL_TEST_FAIL");
    }
    void localPanelsDoNotStartUnrelatedHelpers_data() {
        QTest::addColumn<QString>("name");
        for (const char *name : {"calendar", "todo", "settings", "key-visualizer", "sound", "clock"})
            QTest::newRow(name) << QString::fromLatin1(name);
    }
    void localPanelsDoNotStartUnrelatedHelpers() {
        QFETCH(QString, name);
        Backend backend(nullptr, name);
        backend.setPanelActive(true);
        QTest::qWait(100);
        QVERIFY(calls().isEmpty());
    }
    void slowWifiQueriesDoNotBlockUiOrDiscardCachedData() {
        qputenv("PANEL_TEST_DELAY", "0.15");
        Backend backend(nullptr, QStringLiteral("wifi"));
        backend.setPanelActive(true);
        bool heartbeat = false;
        QTimer::singleShot(20, this, [&heartbeat]() { heartbeat = true; });
        QTRY_VERIFY_WITH_TIMEOUT(heartbeat, 100);
        QVERIFY(backend.wifiNetworks().isEmpty());
        QTRY_VERIFY(backend.wifiConnected());
        QTRY_VERIFY(!backend.wifiNetworks().isEmpty());
        QCOMPARE(backend.wifiSsid(), QStringLiteral("Office"));
        QVERIFY(!calls().contains("bluetoothctl"));
        QVERIFY(!calls().contains("playerctl"));
        QVERIFY(!calls().contains("cava"));
        backend.setPanelActive(false);
        qputenv("PANEL_TEST_FAIL", "yes");
        backend.setPanelActive(true);
        QTest::qWait(400);
        QVERIFY(backend.wifiConnected());
        QCOMPARE(backend.wifiSsid(), QStringLiteral("Office"));
        QVERIFY(!backend.wifiNetworks().isEmpty());
    }
    void bluetoothQueriesAreAsyncAndLimitedToBluetooth() {
        qputenv("PANEL_TEST_DELAY", "0.15");
        Backend backend(nullptr, QStringLiteral("bluetooth"));
        backend.setPanelActive(true);
        bool heartbeat = false;
        QTimer::singleShot(20, this, [&heartbeat]() { heartbeat = true; });
        QTRY_VERIFY_WITH_TIMEOUT(heartbeat, 100);
        QVERIFY(backend.bluetoothDevices().isEmpty());
        QTRY_VERIFY(backend.bluetoothConnected());
        QCOMPARE(backend.bluetoothDeviceName(), QStringLiteral("Headphones"));
        QVERIFY(!calls().contains("nmcli"));
        QVERIFY(!calls().contains("playerctl"));
    }
    void musicQueriesAreAsyncAndPauseWhenHidden() {
        qputenv("PANEL_TEST_DELAY", "0.1");
        Backend backend(nullptr, QStringLiteral("music"));
        backend.setPanelActive(true);
        bool heartbeat = false;
        QTimer::singleShot(20, this, [&heartbeat]() { heartbeat = true; });
        QTRY_VERIFY_WITH_TIMEOUT(heartbeat, 100);
        QVERIFY(!backend.hasPlayer());
        QTRY_COMPARE(backend.songTitle(), QStringLiteral("Song"));
        QCOMPARE(backend.artist(), QStringLiteral("Artist"));
        QCOMPARE(backend.durationMs(), qint64(120000));
        QCOMPARE(backend.positionMs(), qint64(12500));
        QVERIFY(backend.playing());
        QVERIFY(!calls().contains("nmcli"));
        QVERIFY(!calls().contains("bluetoothctl"));
        backend.setPanelActive(false);
        QTest::qWait(50);
        const auto stopped = calls();
        QTest::qWait(2100);
        QCOMPARE(calls(), stopped);
        backend.setPanelActive(true);
        QTRY_VERIFY(calls().size() > stopped.size());
    }
    void spectrumSurvivesImmediateHideAndRestore() {
        Backend backend(nullptr, QStringLiteral("audio-spectrum"));
        backend.setPanelActive(true);
        QTRY_VERIFY(calls().contains("cava"));
        backend.setPanelActive(false);
        backend.setPanelActive(true);
        QTRY_VERIFY(calls().count("/cava ") >= 2);
        QVERIFY(!calls().contains("nmcli"));
        QVERIFY(!calls().contains("bluetoothctl"));
        QVERIFY(!calls().contains("playerctl"));
    }
    void spectrumsShareLightCavaSmoothing() {
        QFile config(QFINDTESTDATA("../components/cava.conf"));
        QVERIFY(config.open(QIODevice::ReadOnly));
        QVERIFY(config.readAll().contains("noise_reduction = 30"));
        clearCalls();
        Backend edge(nullptr, QStringLiteral("edge-spectrum"));
        QTRY_VERIFY(calls().contains("components/cava.conf"));
    }
    void mprisFallbackSelectsPlayingPlayerAndControlsItAsynchronously() {
        const QString playerctl = directory.filePath("playerctl");
        QVERIFY(QFile::rename(playerctl, playerctl + ".disabled"));
        auto cleanup = qScopeGuard([playerctl]() {
            QFile::rename(playerctl + ".disabled", playerctl);
            QDBusConnection::disconnectFromBus(QStringLiteral("test-paused-player"));
            QDBusConnection::disconnectFromBus(QStringLiteral("test-playing-player"));
        });
        auto pausedBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("test-paused-player"));
        auto playingBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("test-playing-player"));
        MprisStub paused, playing;
        playing.playing = true;
        QVERIFY(pausedBus.registerService(QStringLiteral("org.mpris.MediaPlayer2.aaa_startup_test")));
        QVERIFY(playingBus.registerService(QStringLiteral("org.mpris.MediaPlayer2.zzz_startup_test")));
        QVERIFY(pausedBus.registerVirtualObject(QStringLiteral("/org/mpris/MediaPlayer2"), &paused));
        QVERIFY(playingBus.registerVirtualObject(QStringLiteral("/org/mpris/MediaPlayer2"), &playing));
        Backend backend(nullptr, QStringLiteral("music"));
        backend.setPanelActive(true);
        QTRY_COMPARE(backend.songTitle(), QStringLiteral("Bus song"));
        QVERIFY(backend.playing());
        QCOMPARE(backend.artist(), QStringLiteral("Bus artist"));
        QCOMPARE(backend.durationMs(), qint64(180000));
        QCOMPARE(backend.positionMs(), qint64(4000));
        backend.togglePlayback();
        QTRY_COMPARE(playing.lastCommand, QStringLiteral("PlayPause"));
        QVERIFY(paused.lastCommand.isEmpty());
        backend.seek(42);
        QTRY_COMPARE(playing.lastCommand, QStringLiteral("SetPosition"));
        QCOMPARE(playing.lastArguments.at(0).value<QDBusObjectPath>().path(), QStringLiteral("/track/1"));
        QCOMPARE(playing.lastArguments.at(1).toLongLong(), qlonglong(42000000));
    }
    void focusedHostsLoadOnlyTheirOwnComponent_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("type");
        QTest::newRow("clock") << QStringLiteral("clock") << QStringLiteral("Clock");
        QTest::newRow("weather") << QStringLiteral("weather") << QStringLiteral("Weather");
        QTest::newRow("clock-weather") << QStringLiteral("clock-weather") << QStringLiteral("ClockWeather");
        QTest::newRow("calendar") << QStringLiteral("calendar") << QStringLiteral("Calendar");
        QTest::newRow("settings") << QStringLiteral("settings") << QStringLiteral("SettingsPanel");
        QTest::newRow("tasks") << QStringLiteral("tasks") << QStringLiteral("Todo");
        QTest::newRow("wifi") << QStringLiteral("wifi") << QStringLiteral("WifiPanel");
        QTest::newRow("bluetooth") << QStringLiteral("bluetooth") << QStringLiteral("BluetoothPanel");
        QTest::newRow("music") << QStringLiteral("music") << QStringLiteral("MusicPlayer");
        QTest::newRow("sound") << QStringLiteral("sound") << QStringLiteral("SoundPanel");
        QTest::newRow("radial") << QStringLiteral("radial-spectrum") << QStringLiteral("RadialSpectrum");
        QTest::newRow("spectrum") << QStringLiteral("audio-spectrum") << QStringLiteral("AudioSpectrumBubble");
        QTest::newRow("keys") << QStringLiteral("key-visualizer") << QStringLiteral("KeyVisualizer");
    }
    void focusedHostsLoadOnlyTheirOwnComponent() {
        QFETCH(QString, name);
        QFETCH(QString, type);
        Backend backend(nullptr, name);
        SoundBackend sound;
        ScreenshotBackend screenshots(directory.filePath("images"));
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        engine.rootContext()->setContextProperty(QStringLiteral("sound"), &sound);
        engine.rootContext()->setContextProperty(QStringLiteral("screenshots"), &screenshots);
        engine.setInitialProperties({{QStringLiteral("requestedPanel"), name}});
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        engine.load(QUrl::fromLocalFile(QFINDTESTDATA("../PanelHost.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        QObject *loader = window->findChild<QObject *>(QStringLiteral("panel-loader"));
        QVERIFY(loader);
        QObject *item = loader->property("item").value<QObject *>();
        QVERIFY(item);
        QVERIFY(QString::fromLatin1(item->metaObject()->className()).startsWith(type));
        if (name == QLatin1String("wifi") || name == QLatin1String("bluetooth")) {
            QTRY_VERIFY(item->property("opened").toBool());
            QTRY_COMPARE(item->property("opacity").toReal(), 1.0);
            const QImage frame = window->grabWindow();
            QVERIFY(!frame.isNull());
            QVERIFY2(frame.pixelColor(100, 100).alpha() > 240,
                "The radio card must render inside the window, not leave only its border");
        }
        // Other component roots must not exist anywhere in the host's object tree.
        for (QObject *object : window->findChildren<QObject *>()) {
            const QString className = QString::fromLatin1(object->metaObject()->className());
            for (const QString &other : {QStringLiteral("Calendar"), QStringLiteral("SettingsPanel"),
                     QStringLiteral("WifiPanel"), QStringLiteral("BluetoothPanel"), QStringLiteral("MusicPlayer"),
                     QStringLiteral("Clock"), QStringLiteral("Weather")})
                if (other != type && name != QLatin1String("clock-weather")) QVERIFY2(!className.startsWith(other + QLatin1Char('_')), qPrintable(className));
        }
        if (name == QLatin1String("clock") || name == QLatin1String("weather")) {
            QCOMPARE(window->width(), name == QLatin1String("clock") ? 352 : 256);
            QCOMPARE(window->height(), 172);
            QTRY_COMPARE(item->property("opacity").toReal(), 1.0);
            const QImage frame = window->grabWindow();
            QVERIFY(!frame.isNull());
            QVERIFY(frame.pixelColor(window->width() / 2, 20).alpha() > 240);
            QVERIFY(frame.pixelColor(0, 0).alpha() < 10);
            const QString preview = qEnvironmentVariable("ZHYPRBOLA_CARD_PREVIEW_DIR");
            if (!preview.isEmpty()) QVERIFY(frame.save(preview + QLatin1Char('/') + name + ".png"));

            // Every edge and corner resizes to any shape; the content scales evenly
            // to fit, and the size is remembered.
            const bool clock = name == QLatin1String("clock");
            const int designWidth = clock ? 352 : 256;
            for (const char *handle : {"left", "right", "top", "bottom",
                     "top-left", "top-right", "bottom-left", "bottom-right"}) {
                QQuickItem *found = nullptr;
                for (QQuickItem *child : window->contentItem()->childItems())
                    if (child->objectName() == QStringLiteral("panel-resize-") + QLatin1String(handle))
                        found = child;
                QVERIFY2(found && found->isVisible(), handle);
            }
            QCOMPARE(window->minimumSize(), clock ? QSize(246, 120) : QSize(179, 120));
            QVERIFY(window->maximumWidth() > 2000 && window->maximumHeight() > 2000);
            QCOMPARE(item->property("contentScale").toReal(), 1.0);
            window->resize(designWidth * 2, 344);
            QTRY_COMPARE(item->property("contentScale").toReal(), 2.0);
            QCOMPARE(item->property("radius").toReal(), 52.0);
            if (!preview.isEmpty())
                QVERIFY(window->grabWindow().save(preview + QLatin1Char('/') + name + "-2x.png"));
            const QString key = clock ? QStringLiteral("clock") : QStringLiteral("weather");
            QTRY_COMPARE(clock ? backend.clockWidth() : backend.weatherWidth(), designWidth * 2);
            QCOMPARE(clock ? Backend().clockHeight() : Backend().weatherHeight(), 344);
            // A wide card keeps the content at the height's scale.
            window->resize(designWidth * 3, 172);
            QTRY_COMPARE(item->property("contentScale").toReal(), 1.0);
            if (!preview.isEmpty())
                QVERIFY(window->grabWindow().save(preview + QLatin1Char('/') + name + "-wide.png"));
            QTRY_COMPARE(clock ? backend.clockWidth() : backend.weatherWidth(), designWidth * 3);
            backend.setCardSize(key, designWidth, 172);
        }
        if (name == QLatin1String("tasks")) {
            window->resize(500, 500);
            QTRY_COMPARE(qobject_cast<QQuickItem *>(item)->width(), 500.0);
            QCOMPARE(window->minimumSize(), QSize(384, 360));
            QVERIFY(window->maximumWidth() > 640 && window->maximumHeight() > 720);
            // Every edge and corner resizes through invisible strips; no grip is drawn.
            for (const char *handle : {"left", "right", "top", "bottom",
                     "top-left", "top-right", "bottom-left", "bottom-right"}) {
                QQuickItem *found = nullptr;
                for (QQuickItem *child : window->contentItem()->childItems())
                    if (child->objectName() == QStringLiteral("panel-resize-") + QLatin1String(handle))
                        found = child;
                QVERIFY2(found && found->isVisible(), handle);
            }
            window->resize(1000, 900);
            QTRY_COMPARE(qobject_cast<QQuickItem *>(item)->width(), 1000.0);
            QTRY_COMPARE(qobject_cast<QQuickItem *>(item)->height(), 900.0);
        }
        if (name == QLatin1String("audio-spectrum")) {
            QTRY_VERIFY(calls().contains("cava"));
            QCOMPARE(window->size(), QSize(440, 172));
            QCOMPARE(window->minimumSize(), QSize(330, 129));
            QVERIFY(window->maximumWidth() > 2000 && window->maximumHeight() > 2000);
            // Every edge and corner resizes, each with its own cursor.
            const QMap<QString, Qt::CursorShape> handles = {
                {QStringLiteral("left"), Qt::SizeHorCursor}, {QStringLiteral("right"), Qt::SizeHorCursor},
                {QStringLiteral("top"), Qt::SizeVerCursor}, {QStringLiteral("bottom"), Qt::SizeVerCursor},
                {QStringLiteral("top-left"), Qt::SizeFDiagCursor}, {QStringLiteral("bottom-right"), Qt::SizeFDiagCursor},
                {QStringLiteral("top-right"), Qt::SizeBDiagCursor}, {QStringLiteral("bottom-left"), Qt::SizeBDiagCursor}};
            for (auto handle = handles.begin(); handle != handles.end(); ++handle) {
                QQuickItem *found = nullptr;
                for (QQuickItem *child : window->contentItem()->childItems())
                    if (child->objectName() == QStringLiteral("panel-resize-") + handle.key()) found = child;
                QVERIFY2(found, qPrintable(handle.key()));
                QCOMPARE(found->property("cursorShape").toInt(), int(handle.value()));
            }
            // Any shape stays as dragged. While the size keeps changing the card is a
            // draft; once it settles the bars are laid out again at the same width.
            auto *bars = item->findChild<QQuickItem *>(QStringLiteral("audio-spectrum-bars"));
            auto *card = item->findChild<QQuickItem *>(QStringLiteral("audio-spectrum-card"));
            auto *draft = item->findChild<QQuickItem *>(QStringLiteral("audio-spectrum-draft"));
            QVERIFY(bars && card && draft);
            QCOMPARE(bars->property("inwardBarCount").toInt(), 48);
            const qreal designBar = bars->property("inwardBarWidth").toReal();
            QVERIFY(qAbs(designBar - 25 / 6.0) < 0.001);
            QVERIFY(!draft->isVisible() && bars->isVisible());
            window->resize(700, 250);
            window->resize(1000, 300);
            QTRY_VERIFY(draft->isVisible());
            QVERIFY(!bars->isVisible());
            QCOMPARE(bars->property("inwardBarCount").toInt(), 48);
            QCOMPARE(draft->property("text").toString(), QString::fromUtf8("1000 \u00d7 300"));
            QTRY_VERIFY(bars->isVisible());
            QVERIFY(!draft->isVisible());
            QCOMPARE(window->size(), QSize(1000, 300));
            QCOMPARE(bars->width(), 1000 - 52.0);
            QCOMPARE(bars->height(), 300 - 48.0);
            QCOMPARE(card->property("radius").toReal(), 26.0);
            QCOMPARE(bars->property("gap").toInt(), 4);
            QVERIFY(bars->property("flatBaseline").toBool());
            // ceil((948 + 4) / (25/6 + 4)) = 117, rounded up to even.
            QCOMPARE(bars->property("inwardBarCount").toInt(), 118);
            const qreal wideBar = bars->property("inwardBarWidth").toReal();
            QVERIFY(wideBar <= designBar && wideBar > designBar - 0.1);
            QTRY_COMPARE(backend.audioSpectrumWidth(), 1000);
            QCOMPARE(backend.audioSpectrumHeight(), 300);
            QCOMPARE(Backend().audioSpectrumWidth(), 1000);
            QCOMPARE(Backend().audioSpectrumHeight(), 300);
            window->resize(400, 600);
            QTRY_VERIFY(draft->isVisible());
            QTRY_VERIFY(bars->isVisible());
            QCOMPARE(window->size(), QSize(400, 600));
            QCOMPARE(bars->height(), 600 - 48.0);
            QVERIFY(bars->property("inwardBarWidth").toReal() <= designBar);
            QTRY_COMPARE(backend.audioSpectrumHeight(), 600);

            // Right-click menu stays usable at the smallest size.
            window->resize(330, 129);
            QTRY_VERIFY(draft->isVisible());
            QTRY_COMPARE(window->size(), QSize(330, 129));
            QTRY_VERIFY(bars->isVisible());
            QVERIFY(bars->property("inwardBarWidth").toReal() <= designBar);
            auto *menu = item->findChild<QObject *>(QStringLiteral("audio-spectrum-border-menu"));
            QVERIFY(menu);
            QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, QPoint(200, 80));
            QTRY_VERIFY(menu->property("opened").toBool());
            auto *border = item->findChild<QQuickItem *>(QStringLiteral("audio-spectrum-border-toggle"));
            auto *slider = item->findChild<QQuickItem *>(QStringLiteral("audio-spectrum-opacity-slider"));
            QVERIFY(border && slider);
            QTest::qWait(30);
            const QRectF inside(0, 0, 330, 129);
            QVERIFY(inside.contains(border->mapRectToScene(border->boundingRect())));
            QVERIFY(inside.contains(slider->mapRectToScene(slider->boundingRect())));
            // Width: 1 2 3 4 5, 1 by default; N draws each bar N times the default width.
            auto *widthRow = item->findChild<QQuickItem *>(QStringLiteral("audio-spectrum-width-choice"));
            QVERIFY(widthRow);
            auto *widthOne = findVisualItem(widthRow, QStringLiteral("audio-spectrum-width-1"));
            auto *widthThree = findVisualItem(widthRow, QStringLiteral("audio-spectrum-width-3"));
            QVERIFY(widthRow && widthOne && widthThree);
            QVERIFY(inside.contains(widthRow->mapRectToScene(widthRow->boundingRect())));
            QCOMPARE(backend.audioSpectrumBarWidth(), 1);
            QCOMPARE(widthOne->opacity(), 1.0);
            QVERIFY(widthThree->opacity() < 1);
            const int thinCount = bars->property("inwardBarCount").toInt();
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                widthThree->mapToScene(QPointF(widthThree->width() / 2,
                    widthThree->height() / 2)).toPoint());
            QTRY_COMPARE(backend.audioSpectrumBarWidth(), 3);
            QCOMPARE(Backend().audioSpectrumBarWidth(), 3);
            QCOMPARE(widthThree->opacity(), 1.0);
            QVERIFY(widthOne->opacity() < 1);
            // ceil((278 + 4) / (3 * 25/6 + 4)) = 18, already even.
            QTRY_COMPARE(bars->property("inwardBarCount").toInt(), 18);
            QVERIFY(bars->property("inwardBarCount").toInt() < thinCount);
            const qreal thickBar = bars->property("inwardBarWidth").toReal();
            QVERIFY(thickBar <= 3 * designBar && thickBar > 2 * designBar);
            backend.setAudioSpectrumBarWidth(9);
            QCOMPARE(backend.audioSpectrumBarWidth(), 3);
            backend.setAudioSpectrumBarWidth(1);
            QTRY_COMPARE(bars->property("inwardBarCount").toInt(), thinCount);
            QMetaObject::invokeMethod(menu, "close");
        }
        if (name == QLatin1String("radial-spectrum")) {
            QTRY_VERIFY(calls().contains("cava"));
            QCOMPARE(window->size(), QSize(280, 280));
            QCOMPARE(window->minimumSize(), QSize(220, 220));
            // Every corner resizes, and any size becomes the largest square inside it.
            for (const QString &corner : {QStringLiteral("top-left"), QStringLiteral("top-right"),
                     QStringLiteral("bottom-left"), QStringLiteral("bottom-right")}) {
                QQuickItem *handle = nullptr;
                for (QQuickItem *child : window->contentItem()->childItems())
                    if (child->objectName() == QStringLiteral("panel-resize-") + corner) handle = child;
                QVERIFY2(handle, qPrintable(corner));
                const bool left = corner.endsWith(QLatin1String("left"));
                QCOMPARE(handle->x(), left ? 0.0 : window->width() - handle->width());
                QCOMPARE(handle->property("cursorShape").toInt(),
                    int(left == corner.startsWith(QLatin1String("top"))
                        ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor));
            }
            auto *rays = item->findChild<QQuickItem *>(QStringLiteral("radial-spectrum-rays"));
            auto *draft = item->findChild<QQuickItem *>(QStringLiteral("radial-spectrum-draft"));
            QVERIFY(rays && draft);
            QCOMPARE(rays->property("radialCount").toInt(), 40);
            QCOMPARE(rays->property("radialRayWidth").toReal(), 6.4);
            QVERIFY(!draft->isVisible() && rays->isVisible());
            // While the size keeps changing the card is a draft; once it settles
            // the rays are laid out again: same px width, more of them.
            window->resize(500, 360);
            QTRY_VERIFY(draft->isVisible());
            QVERIFY(!rays->isVisible());
            QCOMPARE(rays->property("radialCount").toInt(), 40);
            QTRY_COMPARE(window->size(), QSize(360, 360));
            QTRY_VERIFY(rays->isVisible());
            QVERIFY(!draft->isVisible());
            QCOMPARE(rays->width(), 360 * 0.88);
            QCOMPARE(rays->property("radialRayWidth").toReal(), 6.4);
            // 2 pi * 0.29 * 316.8 / (6.4 + 4.8) = 51.5, rounded to even.
            QCOMPARE(rays->property("radialCount").toInt(), 52);
            QTRY_COMPARE(backend.radialSpectrumSize(), 360);
            QCOMPARE(Backend().radialSpectrumSize(), 360);
            // Few rays, mirrored left to right and meeting at the top and bottom.
            QVariantList levels;
            for (int index = 0; index < 128; ++index)
                levels.append(index % 9 == 0 ? 0.9 : 0.1);
            rays->setProperty("levels", levels);
            for (int frame = 0; frame < 20; ++frame)
                QVERIFY(QMetaObject::invokeMethod(rays, "updateRadial"));
            const QVariantList lengths = rays->property("radialLevels").toList();
            QCOMPARE(lengths.size(), 52);
            for (int ray = 0; ray < 26; ++ray)
                QVERIFY(qAbs(lengths[ray].toReal() - lengths[51 - ray].toReal()) < 0.001);
            const auto [low, high] = std::minmax_element(lengths.begin(), lengths.end(),
                [](const QVariant &a, const QVariant &b) { return a.toReal() < b.toReal(); });
            QVERIFY(low->toReal() < 0.2 && high->toReal() > 0.5);

            // Right-click menu: border and opacity, usable even at the smallest size.
            window->resize(220, 220);
            QTRY_VERIFY(draft->isVisible());
            QTRY_COMPARE(window->size(), QSize(220, 220));
            QTRY_VERIFY(rays->isVisible());
            QCOMPARE(rays->property("radialCount").toInt(), 32);
            auto *card = item->findChild<QObject *>(QStringLiteral("radial-spectrum-card"));
            auto *menu = item->findChild<QObject *>(QStringLiteral("radial-spectrum-border-menu"));
            QVERIFY(card && menu);
            QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier, QPoint(150, 150));
            QTRY_VERIFY(menu->property("opened").toBool());
            auto *border = item->findChild<QQuickItem *>(QStringLiteral("radial-spectrum-border-toggle"));
            auto *slider = item->findChild<QQuickItem *>(QStringLiteral("radial-spectrum-opacity-slider"));
            QVERIFY(border && slider);
            QTest::qWait(30);
            const QRectF inside(0, 0, 220, 220);
            QVERIFY(inside.contains(border->mapRectToScene(border->boundingRect())));
            QVERIFY(inside.contains(slider->mapRectToScene(slider->boundingRect())));
            const auto borderWidth = [card]() {
                return qvariant_cast<QObject *>(card->property("border"))->property("width").toInt();
            };
            const int before = borderWidth();
            const QPoint toggle = border->mapToScene(border->boundingRect().center()).toPoint();
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, toggle);
            QTRY_COMPARE(borderWidth(), 1 - before);
            QVERIFY(Backend().cardBorderModes().contains(name));
            const QPoint start = slider->mapToScene(QPointF(2, slider->height() / 2)).toPoint();
            const QPoint half = slider->mapToScene(slider->boundingRect().center()).toPoint();
            QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, start);
            QTest::mouseMove(window, half);
            QTest::mouseMove(window, half + QPoint(1, 0));
            QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, half + QPoint(1, 0));
            QTRY_VERIFY(backend.cardOpacities().contains(name));
            const int opacity = backend.cardOpacities().value(name).toInt();
            QVERIFY(opacity > 20 && opacity < 80);
            QCOMPARE(qRound(card->property("color").value<QColor>().alphaF() * 100), opacity);
            QCOMPARE(Backend().cardOpacities().value(name).toInt(), opacity);
            QVERIFY(menu->property("visible").toBool());
            // Width: 1 2 3 4 5. Wider rays keep their gap at the ring, so there
            // are fewer of them, still an even, mirrored count.
            auto *widthRow = item->findChild<QQuickItem *>(QStringLiteral("radial-spectrum-width-choice"));
            QVERIFY(widthRow);
            QVERIFY(inside.contains(widthRow->mapRectToScene(widthRow->boundingRect())));
            auto *widthThree = findVisualItem(widthRow, QStringLiteral("radial-spectrum-width-3"));
            QVERIFY(widthThree);
            QCOMPARE(backend.radialSpectrumRayWidth(), 1);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                widthThree->mapToScene(QPointF(widthThree->width() / 2,
                    widthThree->height() / 2)).toPoint());
            QTRY_COMPARE(backend.radialSpectrumRayWidth(), 3);
            QCOMPARE(Backend().radialSpectrumRayWidth(), 3);
            QCOMPARE(rays->property("radialRayWidth").toReal(), 3 * 6.4);
            QCOMPARE(rays->property("radialCount").toInt(), 14);
            for (int frame = 0; frame < 20; ++frame)
                QVERIFY(QMetaObject::invokeMethod(rays, "updateRadial"));
            const QVariantList wide = rays->property("radialLevels").toList();
            QCOMPARE(wide.size(), 14);
            for (int ray = 0; ray < 7; ++ray)
                QVERIFY(qAbs(wide[ray].toReal() - wide[13 - ray].toReal()) < 0.001);
            // At 220 px: a ring of 2 pi * 0.29 * 193.6 px shared by ray + 4.8 px gap.
            const QList<int> counts = {32, 20, 14, 12, 10};
            for (int width = 1; width <= 5; ++width) {
                backend.setRadialSpectrumRayWidth(width);
                QCOMPARE(rays->property("radialCount").toInt(), counts[width - 1]);
            }
            backend.setRadialSpectrumRayWidth(0);
            QCOMPARE(backend.radialSpectrumRayWidth(), 5);
            backend.setRadialSpectrumRayWidth(1);
            QMetaObject::invokeMethod(menu, "close");
        }
        if (name == QLatin1String("key-visualizer")) {
            QTRY_VERIFY(backend.keyCaptureAvailable());
            backend.setKeyVisualizerSetting(QStringLiteral("width"), 500);
            QTRY_COMPARE(window->width(), 500);
            QCOMPARE(window->minimumWidth(), 200);
            QVERIFY(window->maximumWidth() > 1000);
            QCOMPARE(window->minimumHeight(), window->maximumHeight());
            // Repeater delegates are visual children only, so search the item tree.
            const auto findStrip = [window](const QString &name) -> QQuickItem * {
                for (QQuickItem *child : window->contentItem()->childItems())
                    if (child->objectName() == name) return child;
                return nullptr;
            };
            for (const QString &edge : {QStringLiteral("panel-resize-left"),
                     QStringLiteral("panel-resize-right")}) {
                auto *strip = findStrip(edge);
                QVERIFY2(strip, qPrintable(edge));
                QCOMPARE(strip->property("cursorShape").toInt(), int(Qt::SizeHorCursor));
                QCOMPARE(strip->height(), qreal(window->height()));
            }
            QTRY_COMPARE(findStrip(QStringLiteral("panel-resize-right"))->x(),
                qreal(500 - 8));
            // A compositor-driven edge drag changes the window size; the width is saved.
            window->resize(720, window->height());
            QTRY_COMPARE(backend.keyVisualizerSettings().value(QStringLiteral("width")).toInt(), 720);
            QCOMPARE(window->width(), 720);
        }
        window->hide();
        if (name == QLatin1String("key-visualizer")) QVERIFY(!backend.keyCaptureAvailable());
        window->show();
        if (name == QLatin1String("wifi") || name == QLatin1String("bluetooth")) {
            QTRY_VERIFY(item->property("opened").toBool());
            QTRY_COMPARE(item->property("opacity").toReal(), 1.0);
            const QImage restored = window->grabWindow();
            QVERIFY(!restored.isNull());
            QVERIFY(restored.pixelColor(100, 100).alpha() > 240);
        }
        if (name == QLatin1String("key-visualizer")) QTRY_VERIFY(backend.keyCaptureAvailable());
        QCOMPARE(loader->property("item").value<QObject *>(), item);
        QCOMPARE(warnings.size(), 0);
    }
};
QTEST_MAIN(PanelStartupTest)
#include "panel-startup.test.moc"
