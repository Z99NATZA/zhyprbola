#include "../components/Backend.h"

#include <QFile>
#include <QGuiApplication>
#include <QJSValue>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include <functional>
#include <utility>

class VisualizerBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap keyVisualizerSettings READ keyVisualizerSettings CONSTANT)
    Q_PROPERTY(QString themeName READ themeName NOTIFY themeChanged)
    Q_PROPERTY(int componentOpacity READ componentOpacity CONSTANT)
    Q_PROPERTY(QStringList opacityEnabledComponents READ opacityEnabledComponents CONSTANT)
    Q_PROPERTY(QStringList opacityDisabledComponents READ opacityDisabledComponents CONSTANT)
    Q_PROPERTY(bool keyCaptureAvailable READ keyCaptureAvailable NOTIFY keyCaptureAvailableChanged)
    Q_PROPERTY(bool keyCaptureGrantPending READ keyCaptureGrantPending CONSTANT)
public:
    QVariantMap keyVisualizerSettings() const {
        return {{QStringLiteral("fontSize"), QStringLiteral("md")},
            {QStringLiteral("width"), 480},
            {QStringLiteral("alignment"), QStringLiteral("center")}};
    }
    QString themeName() const { return m_themeName; }
    int componentOpacity() const { return 100; }
    QStringList opacityEnabledComponents() const { return {}; }
    QStringList opacityDisabledComponents() const { return {}; }
    void setThemeName(const QString &name) {
        m_themeName = name;
        emit themeChanged();
    }
    bool keyCaptureAvailable() const { return m_keyCaptureAvailable; }
    bool keyCaptureGrantPending() const { return false; }
    void setKeyCaptureAvailable(bool available) {
        m_keyCaptureAvailable = available;
        emit keyCaptureAvailableChanged();
    }
signals:
    void keyCaptureAvailableChanged();
    void themeChanged();
    void globalKeyPressed(const QString &name, const QString &text,
        bool shift, bool ctrl, bool alt, bool super);
    void globalKeyReleased(const QString &name);
private:
    bool m_keyCaptureAvailable = false;
    QString m_themeName = QStringLiteral("current");
};

class KeyVisualizerTest : public QObject {
    Q_OBJECT
private slots:
    void offersKeyboardAccessOnlyWhenGlobalCaptureIsUnavailable() {
        VisualizerBackend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *button = object->findChild<QQuickItem *>(
            QStringLiteral("key-capture-access-button"));
        QVERIFY(button);
        QVERIFY(!button->isVisible());
        QTRY_VERIFY(button->isVisible());
        QCOMPARE(object->property("implicitHeight").toReal(), 136.0);
        backend.setKeyCaptureAvailable(true);
        QVERIFY(!button->isVisible());
        QCOMPARE(object->property("implicitHeight").toReal(), 78.0);
    }

    void spacesOnlySpecialKeysAndShortcuts() {
        VisualizerBackend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        const auto check = [&object](const QVariantList &history, const QString &expected) {
            object->setProperty("history", history);
            QCOMPARE(object->property("displayText").toString(), expected);
            QString styled = object->property("styledText").toString();
            styled.remove(QRegularExpression(QStringLiteral("</?font[^>]*>")));
            QCOMPARE(styled, expected);
        };
        check({}, QString());
        check({"h", "e", "l", "l", "o", "1", "!", QString::fromUtf8("ก")},
            QString::fromUtf8("hello1!ก"));
        for (const QString &key : QStringList{QString::fromUtf8("␣"), QString::fromUtf8("⌫"),
                 QString::fromUtf8("↵"), QStringLiteral("Tab"), QStringLiteral("Esc"),
                 QString::fromUtf8("⌦"), QString::fromUtf8("←"), QString::fromUtf8("→"),
                 QString::fromUtf8("↑"), QString::fromUtf8("↓"), QStringLiteral("Home"),
                 QStringLiteral("End"), QStringLiteral("PgUp"), QStringLiteral("PgDn"),
                 QStringLiteral("^a"), QStringLiteral("Alt+x"),
                 QStringLiteral("Super+a"), QStringLiteral("^Alt+a"),
                 QStringLiteral("^A")}) {
            const bool space = key == QString::fromUtf8("␣");
            check({"a", "b", key, "c", "d"}, space
                ? QStringLiteral("ab") + key + "cd"
                : QStringLiteral("ab ") + key + " cd");
            check({key}, key);
            check({key, key}, (key.contains(QLatin1Char('+')) || key.startsWith(QLatin1Char('^')))
                ? key + key.right(1) : space ? key + key : key + " " + key);
        }
        check({"h", "e", "l", "l", "o", QString::fromUtf8("␣"),
                  "w", "o", "r", "l", "d", "^a", QString::fromUtf8("⌫")},
            QString::fromUtf8("hello␣world ^a ⌫"));
        check({"a", "^Shift", "b"}, QStringLiteral("a ^Shift b"));
        check({"^Shift", "^Shift"}, QStringLiteral("^Shift ^Shift"));
        // Plain repeats show three keys, then the total; three or fewer show all.
        check({"x", "x", "x"}, QStringLiteral("xxx"));
        check({"x", "x", "x", "x"}, QStringLiteral("xxx*4"));
        check({"x", "x", "x", "x", "y"}, QStringLiteral("xxx*4 y"));
        check({"Tab", "Tab", "Tab", "Tab"}, QStringLiteral("Tab Tab Tab*4"));
        QVariantList repeatedShortcuts;
        for (int i = 0; i < 13; ++i) repeatedShortcuts.append(QStringLiteral("^k"));
        check(repeatedShortcuts, QStringLiteral("^kkk*13"));
        repeatedShortcuts.append(QStringLiteral("^x"));
        repeatedShortcuts.append(QStringLiteral("^k"));
        check(repeatedShortcuts, QStringLiteral("^kkk*13 ^x ^k"));
        object->setProperty("history", QVariantList{QStringLiteral("^k"),
            QStringLiteral("^k")});
        QCOMPARE(object->property("styledText").toString().count(
            QStringLiteral("^</font>")), 1);
        object->setProperty("history", QVariantList{QStringLiteral("helloworld123")});
        QCOMPARE(object->property("implicitWidth").toReal(), 480.0);
        QVariantList characters;
        for (const QChar letter : QStringLiteral("helloworld123"))
            characters.append(QString(letter));
        object->setProperty("history", characters);
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("helloworld123"));
        QCOMPARE(object->property("implicitWidth").toReal(), 480.0);
    }

    void appliesAndPersistsIndependentPadding() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });
        QVERIFY(QDir().mkpath(config.filePath("zhyprbola")));
        QFile legacy(config.filePath("zhyprbola/key-visualizer"));
        QVERIFY(legacy.open(QIODevice::WriteOnly));
        legacy.write(R"({"padding":"lg"})");
        legacy.close();
        Backend backend;
        QCOMPARE(backend.keyVisualizerSettings().value(QStringLiteral("paddingX")).toString(),
            QStringLiteral("lg"));
        QCOMPARE(backend.keyVisualizerSettings().value(QStringLiteral("paddingY")).toString(),
            QStringLiteral("lg"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *display = object->findChild<QQuickItem *>(QStringLiteral("key-visualizer-display"));
        QVERIFY(display);
        object->setProperty("history", QVariantList{QStringLiteral("Padding test")});
        for (const QString &font : {QStringLiteral("sm"), QStringLiteral("md"),
                 QStringLiteral("lg")}) {
            backend.setKeyVisualizerSetting(QStringLiteral("fontSize"), font);
            backend.setKeyVisualizerSetting(QStringLiteral("paddingX"), QStringLiteral("md"));
            backend.setKeyVisualizerSetting(QStringLiteral("paddingY"), QStringLiteral("md"));
            QCOMPARE(object->property("displayText").toString(), QStringLiteral("hello␣world"));
            const qreal defaultWidth = object->property("implicitWidth").toReal();
            QCOMPARE(defaultWidth, 480.0);
            const qreal defaultHeight = object->property("implicitHeight").toReal();
            QCOMPARE(defaultHeight, font == QStringLiteral("sm") ? 64.0
                : font == QStringLiteral("lg") ? 96.0 : 78.0);
            backend.setKeyVisualizerSetting(QStringLiteral("paddingX"), QStringLiteral("sm"));
            QVERIFY(object->property("previewing").toBool());
            QCOMPARE(object->property("paddingX").toInt(), 4);
            QCOMPARE(object->property("implicitWidth").toReal(), defaultWidth);
            QCOMPARE(object->property("implicitHeight").toReal(), defaultHeight);
            const qreal narrowWidth = object->property("implicitWidth").toReal();
            backend.setKeyVisualizerSetting(QStringLiteral("paddingY"), QStringLiteral("sm"));
            QCOMPARE(object->property("displayText").toString(), QStringLiteral("hello␣world"));
            QCOMPARE(object->property("implicitWidth").toReal(), narrowWidth);
            QVERIFY(object->property("implicitHeight").toReal() < defaultHeight);
            QVERIFY(object->property("implicitHeight").toReal()
                >= qCeil(display->property("implicitHeight").toReal()) + 8.0);
            backend.setKeyVisualizerSetting(QStringLiteral("paddingX"), QStringLiteral("lg"));
            QCOMPARE(object->property("paddingX").toInt(), font == QStringLiteral("lg") ? 36 : 32);
            QCOMPARE(object->property("implicitWidth").toReal(), defaultWidth);
            backend.setKeyVisualizerSetting(QStringLiteral("paddingY"), QStringLiteral("lg"));
            QCOMPARE(object->property("implicitWidth").toReal(), defaultWidth);
            QCOMPARE(object->property("implicitHeight").toReal(), defaultHeight + 24);
        }
        backend.setKeyVisualizerSetting(QStringLiteral("paddingX"), QStringLiteral("sm"));
        Backend reloaded;
        QCOMPARE(reloaded.keyVisualizerSettings().value(QStringLiteral("paddingX")).toString(),
            QStringLiteral("sm"));
        QCOMPARE(reloaded.keyVisualizerSettings().value(QStringLiteral("paddingY")).toString(),
            QStringLiteral("lg"));
        backend.setKeyVisualizerSetting(QStringLiteral("paddingX"), QStringLiteral("invalid"));
        QCOMPARE(backend.keyVisualizerSettings().value(QStringLiteral("paddingX")).toString(),
            QStringLiteral("md"));
        QCOMPARE(backend.keyVisualizerSettings().value(QStringLiteral("paddingY")).toString(),
            QStringLiteral("lg"));
        QVERIFY(QMetaObject::invokeMethod(object.data(), "appendKey",
            Q_ARG(QVariant, QStringLiteral("a"))));
        QVERIFY(!object->property("previewing").toBool());
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("Padding testa"));
        backend.setKeyVisualizerSetting(QStringLiteral("alignment"), QStringLiteral("left"));
        QVERIFY(object->property("previewing").toBool());
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("hello␣world"));
        QVERIFY(QMetaObject::invokeMethod(object.data(), "appendKey",
            Q_ARG(QVariant, QStringLiteral("b"))));
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("Padding testab"));
        backend.setKeyVisualizerSetting(QStringLiteral("paddingY"), QStringLiteral("md"));
        QVERIFY(object->property("previewing").toBool());
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("hello␣world"));
    }

    void keepsTypedKeysAfterPreviewTimeout() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });
        Backend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        for (const QString &key : {QStringLiteral("o"), QStringLiteral("k")})
            QVERIFY(QMetaObject::invokeMethod(object.data(), "appendKey", Q_ARG(QVariant, key)));
        backend.setKeyVisualizerSetting(QStringLiteral("alignment"), QStringLiteral("left"));
        QVERIFY(object->property("previewing").toBool());
        backend.setKeyVisualizerSetting(QStringLiteral("alignment"), QStringLiteral("right"));
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("hello␣world"));
        // Well past the old five-second clear: the preview ends and typed keys remain.
        QTest::qWait(5600);
        QVERIFY(!object->property("previewing").toBool());
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("ok"));
        backend.setKeyVisualizerSetting(QStringLiteral("alignment"), QStringLiteral("left"));
        QVERIFY(object->property("previewing").toBool());
        emit backend.globalKeyPressed(QStringLiteral("Control_L"), QString(),
            false, true, false, false);
        emit backend.globalKeyPressed(QStringLiteral("Shift_L"), QString(),
            true, true, false, false);
        QVERIFY(!object->property("previewing").toBool());
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("ok ^Shift"));
        emit backend.globalKeyReleased(QStringLiteral("Shift_L"));
        emit backend.globalKeyReleased(QStringLiteral("Control_L"));
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("ok ^Shift"));
    }

    void clearsHistoryFromContextMenu_data() {
        QTest::addColumn<bool>("preview");
        QTest::newRow("typed-history") << false;
        QTest::newRow("settings-preview") << true;
    }

    void clearsHistoryFromContextMenu() {
        QFETCH(bool, preview);
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });
        Backend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *visualizer = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(visualizer);
        QQuickWindow window;
        window.resize(480, 78);
        visualizer->setParentItem(window.contentItem());
        visualizer->setSize(QSizeF(480, 78));
        window.show();
        window.requestActivate();
        visualizer->forceActiveFocus();
        QTRY_VERIFY(visualizer->hasActiveFocus());

        // Fill beyond the visible text so Clear must also discard hidden history.
        // Alternate keys so runs do not collapse into "*n" counts.
        for (int i = 0; i < 48; ++i) {
            const QString key = i % 2 ? QStringLiteral("a") : QStringLiteral("b");
            emit backend.globalKeyPressed(key, key, false, false, false, false);
        }
        QCOMPARE(object->property("displayText").toString(),
            QStringLiteral("ba").repeated(24));
        if (preview) {
            backend.setKeyVisualizerSetting(QStringLiteral("alignment"), QStringLiteral("left"));
            QVERIFY(object->property("previewing").toBool());
            QCOMPARE(object->property("displayText").toString(), QStringLiteral("hello␣world"));
        }

        auto *menu = object->findChild<QObject *>(QStringLiteral("key-visualizer-context-menu"));
        auto *clear = object->findChild<QQuickItem *>(QStringLiteral("key-visualizer-clear"));
        auto *display = object->findChild<QQuickItem *>(QStringLiteral("key-visualizer-display"));
        QVERIFY(menu);
        QVERIFY(clear);
        QVERIFY(display);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(240, 39));
        QVERIFY(!menu->property("visible").toBool());
        QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, QPoint(240, 39));
        QTRY_VERIFY(menu->property("opened").toBool());
        QVERIFY(clear->isVisible());
        const QString textBeforeDismiss = object->property("displayText").toString();
        // Clicking the bubble must dismiss the menu without clearing the keys.
        for (Qt::MouseButton button : {Qt::LeftButton, Qt::MiddleButton}) {
            QTest::mouseClick(&window, button, Qt::NoModifier, QPoint(20, 20));
            QTRY_VERIFY(!menu->property("visible").toBool());
            QCOMPARE(object->property("displayText").toString(), textBeforeDismiss);
            QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, QPoint(240, 39));
            QTRY_VERIFY(menu->property("opened").toBool());
        }
        // Also dismiss for clicks outside the bubble and in another window.
        window.resize(640, 160);
        QTRY_COMPARE(window.contentItem()->width(), 640.0);
        QTRY_COMPARE(window.contentItem()->height(), 160.0);
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(600, 120));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, QPoint(240, 39));
        QTRY_VERIFY(menu->property("opened").toBool());
        QQuickWindow otherWindow;
        otherWindow.resize(100, 100);
        otherWindow.show();
        otherWindow.requestActivate();
        QTRY_VERIFY(otherWindow.isActive());
        QTest::mouseClick(&otherWindow, Qt::LeftButton, Qt::NoModifier, QPoint(50, 50));
        QTRY_VERIFY(!menu->property("visible").toBool());
        QCOMPARE(object->property("displayText").toString(), textBeforeDismiss);
        otherWindow.close();
        window.resize(480, 78);
        window.requestActivate();
        QTRY_VERIFY(window.isActive());
        QTest::mouseClick(&window, Qt::RightButton, Qt::NoModifier, QPoint(240, 39));
        QTRY_VERIFY(menu->property("opened").toBool());
        const QPoint click = clear->mapToScene(
            QPointF(clear->width() / 2, clear->height() / 2)).toPoint();
        QTest::mouseClick(clear->window(), Qt::LeftButton, Qt::NoModifier, click);
        QTRY_VERIFY(!menu->property("visible").toBool());
        QTRY_VERIFY(visualizer->hasActiveFocus());
        QVERIFY(!object->property("previewing").toBool());
        QCOMPARE(object->property("history").value<QJSValue>().property("length").toInt(), 0);
        QCOMPARE(object->property("keptHistory").value<QJSValue>().property("length").toInt(), 0);
        QCOMPARE(object->property("displayText").toString(), QString());
        QCOMPARE(display->property("text").toString(), QString());

        // Neither the old preview timeout nor new input may bring old keys back.
        if (preview) QTest::qWait(5200);
        QCOMPARE(object->property("displayText").toString(), QString());
        QTest::keyClick(&window, Qt::Key_N);
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("n"));
        emit backend.globalKeyPressed(QStringLiteral("g"), QStringLiteral("g"),
            false, false, false, false);
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("ng"));
    }

    void keepsCompactHeightStableForThaiAndSymbols() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });
        Backend backend;
        backend.setKeyVisualizerSetting(QStringLiteral("paddingY"), QStringLiteral("sm"));
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        for (const QString &font : {QStringLiteral("sm"), QStringLiteral("md"),
                 QStringLiteral("lg")}) {
            backend.setKeyVisualizerSetting(QStringLiteral("fontSize"), font);
            object->setProperty("history", QVariantList{});
            const qreal empty = object->property("implicitHeight").toReal();
            for (const QString &typed : {QStringLiteral("hello"),
                     QString::fromUtf8("สวัสดีปั้นจั่นกิ๊กๆ ฟ้ญู ฎุฏุ"),
                     QString::fromUtf8("␣ ⌫ ↵ Tab ⌦ ← → ↑ ↓ ^k")}) {
                object->setProperty("history", QVariantList{typed});
                QCOMPARE(object->property("implicitHeight").toReal(), empty);
            }
        }
    }

    void widthComesFromEdgeResizeNotSettings() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });
        QVERIFY(QDir().mkpath(config.filePath("zhyprbola")));
        QFile legacy(config.filePath("zhyprbola/key-visualizer"));
        QVERIFY(legacy.open(QIODevice::WriteOnly));
        legacy.write(R"({"widthMode":"fixed","minWidth":200,"maxWidth":800})");
        legacy.close();
        Backend backend;
        const auto width = [&backend] {
            return backend.keyVisualizerSettings().value(QStringLiteral("width")).toInt();
        };
        QCOMPARE(width(), 800);
        for (const QString &removed : {QStringLiteral("minWidth"), QStringLiteral("maxWidth"),
                 QStringLiteral("widthMode")})
            QVERIFY(!backend.keyVisualizerSettings().contains(removed));
        backend.setKeyVisualizerSetting(QStringLiteral("width"), 1500);
        QCOMPARE(width(), 1500);
        backend.setKeyVisualizerSetting(QStringLiteral("width"), 120);
        QCOMPARE(width(), 200);
        backend.setKeyVisualizerSetting(QStringLiteral("width"), 640);
        Backend reloaded;
        QCOMPARE(reloaded.keyVisualizerSettings().value(QStringLiteral("width")).toInt(), 640);

        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/SettingsPanel.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        for (QObject *child : object->findChildren<QObject *>()) {
            QVERIFY2(!child->objectName().startsWith(QStringLiteral("key-width-")),
                qPrintable(child->objectName()));
            QVERIFY2(!child->objectName().startsWith(QStringLiteral("key-choice-check-widthMode")),
                qPrintable(child->objectName()));
        }
    }

    void colorsSpecialKeysWithTheme() {
        VisualizerBackend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        const QString file = QFINDTESTDATA("../components/KeyVisualizer.qml");
        QVERIFY(!file.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(file));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *display = object->findChild<QQuickItem *>(
            QStringLiteral("key-visualizer-display"));
        QVERIFY(display);

        emit backend.globalKeyPressed(QStringLiteral("a"), QStringLiteral("a"),
            false, true, false, false);
        emit backend.globalKeyPressed(QStringLiteral("space"), QStringLiteral(" "),
            false, false, false, true);
        emit backend.globalKeyPressed(QStringLiteral("less"), QStringLiteral("<"),
            false, false, false, false);
        emit backend.globalKeyPressed(QStringLiteral("ampersand"), QStringLiteral("&"),
            false, false, false, false);
        QCOMPARE(object->property("displayText").toString(),
            QString::fromUtf8("^a Super+␣ <&"));
        const QString styled = object->property("styledText").toString();
        QVERIFY(styled.contains(QStringLiteral("<font color=\"#875a82\">^</font>a")));
        QVERIFY(styled.contains(QString::fromUtf8(
            "<font color=\"#875a82\">Super+</font><font color=\"#875a82\">␣</font>")));
        QVERIFY(styled.endsWith(QStringLiteral("&lt;&amp;")));
        QCOMPARE(display->property("text").toString(), styled);

        backend.setThemeName(QStringLiteral("white"));
        QTRY_VERIFY(object->property("styledText").toString().contains(
            QStringLiteral("<font color=\"#467b9d\">^</font>")));

        auto *visualizer = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(visualizer);
        QQuickWindow window;
        window.resize(480, 78);
        visualizer->setParentItem(window.contentItem());
        visualizer->setSize(QSizeF(480, 78));
        window.show();
        QTRY_VERIFY(window.isExposed());
        const QImage image = window.grabWindow();
        int accentPixels = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor pixel = image.pixelColor(x, y);
                if (qAbs(pixel.red() - 70) < 18 && qAbs(pixel.green() - 123) < 18
                    && qAbs(pixel.blue() - 157) < 18)
                    ++accentPixels;
            }
        }
        QVERIFY(accentPixels > 20);

        // One Half Gray: terminal-gray surface, light text, light-gray accent.
        backend.setThemeName(QStringLiteral("one-half-gray"));
        QTRY_VERIFY(object->property("styledText").toString().contains(
            QStringLiteral("<font color=\"#abb2bf\">^</font>")));
        QCOMPARE(display->property("color").value<QColor>(), QColor("#DCDFE4"));
        const QImage gray = window.grabWindow();
        QCOMPARE(gray.pixelColor(240, 4).name(), QStringLiteral("#282c34"));
        QCOMPARE(gray.pixelColor(240, 0).name(), QStringLiteral("#3e4451"));
        QCOMPARE(image.pixelColor(240, 0).name(), QStringLiteral("#fafcfd"));
    }

    void fitsLauncherIconsInsideSettings() {
        Backend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        const QString file = QFINDTESTDATA("../components/SettingsPanel.qml");
        QVERIFY(!file.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(file));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *settings = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(settings);
        settings->setProperty("section", QStringLiteral("components"));
        QQuickWindow window;
        window.resize(660, 510);
        settings->setParentItem(window.contentItem());
        window.show();
        QTRY_VERIFY(window.isExposed());
        auto *scroll = object->findChild<QQuickItem *>(
            QStringLiteral("dock-components-scroll"));
        QVERIFY(scroll);
        scroll->setProperty("contentY", scroll->property("contentHeight").toReal()
            - scroll->height());
        const QString screenshot = qEnvironmentVariable("ZHYPRBOLA_COMPONENTS_SCREENSHOT");
        if (!screenshot.isEmpty())
            QVERIFY(window.grabWindow().save(screenshot));
        auto *box = object->findChild<QQuickItem *>(
            QStringLiteral("dock-component-launcher-box"));
        QVERIFY(box);
        QTRY_COMPARE(box->property("rowCount").toInt(), 2);
        QCOMPARE(box->height(), 136.0);
        auto *repeater = object->findChild<QQuickItem *>(
            QStringLiteral("dock-component-launcher-repeater"));
        QVERIFY(repeater);
        QCOMPARE(repeater->property("count").toInt(), 15);
        const QString keyName = QStringLiteral("dock-component-launcher-key-visualizer");
        QQuickItem *keys = nullptr;
        QQuickItem *first = nullptr;
        QQuickItem *last = nullptr;
        for (int i = 0; i < repeater->property("count").toInt(); ++i) {
            QQuickItem *tile = nullptr;
            QVERIFY(QMetaObject::invokeMethod(repeater, "itemAt",
                Q_RETURN_ARG(QQuickItem *, tile), Q_ARG(int, i)));
            if (tile && tile->objectName() == keyName) keys = tile;
            if (i == 0) first = tile;
            if (i == 9) last = tile;
        }
        QVERIFY(keys && first && last);
        QCOMPARE(first->mapToItem(box, QPointF(0, 0)), QPointF(12, 45));
        QCOMPARE(last->mapToItem(box, QPointF(0, 0)), QPointF(12, 82));
        const QPointF position = keys->mapToItem(box, QPointF(0, 0));
        QVERIFY(position.x() >= 0 && position.x() + keys->width() <= box->width());
        QVERIFY(position.y() >= 0 && position.y() + keys->height() < box->height());
    }

    void cardOpacityOverridesOnlyOpacityZoneCards() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });

        Backend backend;
        Backend observer;
        QVERIFY(backend.opacityEnabledComponents().contains(QStringLiteral("clock")));
        backend.moveOpacityComponent(QStringLiteral("weather"), QStringLiteral("default"), {});
        QVERIFY(backend.opacityDisabledComponents().contains(QStringLiteral("weather")));

        backend.setCardOpacity(QStringLiteral("clock"), 40);
        backend.setCardOpacity(QStringLiteral("weather"), 55);
        backend.setCardOpacity(QStringLiteral("note"), 130);
        backend.setCardOpacity(QStringLiteral("sound"), 20);
        const QVariantMap expected{{QStringLiteral("clock"), 40},
            {QStringLiteral("weather"), 55}, {QStringLiteral("note"), 100}};
        QCOMPARE(backend.cardOpacities(), expected);
        // Other processes pick the saved file up through the config watcher.
        QTRY_COMPARE(observer.cardOpacities(), expected);

        // Settings opacity wins for cards in the Opacity zone only.
        backend.setComponentOpacity(70);
        // Note is in the Opacity zone by default, like clock.
        QVERIFY(backend.opacityEnabledComponents().contains(QStringLiteral("note")));
        const QVariantMap kept{{QStringLiteral("weather"), 55}};
        QCOMPARE(backend.cardOpacities(), kept);
        QTRY_COMPARE(observer.cardOpacities(), kept);
        QCOMPARE(observer.componentOpacity(), 70);

        // Moving the Settings slider back to the same value still clears new overrides.
        backend.setCardOpacity(QStringLiteral("clock"), 30);
        backend.setComponentOpacity(70);
        QCOMPARE(backend.cardOpacities(), kept);

        Backend reopened;
        QCOMPARE(reopened.cardOpacities(), kept);
    }

    void cardBorderModesShareAcrossProcessesAndMigrate() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });
        // Older builds kept the mode in QSettings; it moves to card-border once.
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, config.path());
        {
            QSettings legacy;
            legacy.setValue(QStringLiteral("clock/borderMode"), QStringLiteral("hide"));
        }

        Backend backend;
        Backend observer;
        QCOMPARE(backend.cardBorderModes().value(QStringLiteral("clock")).toString(),
            QStringLiteral("hide"));
        QVERIFY(QFile::exists(config.filePath(QStringLiteral("zhyprbola/card-border"))));
        QVERIFY(!QSettings().contains(QStringLiteral("clock/borderMode")));

        // A change made in one process (Settings) reaches another (the card).
        backend.setCardBorderMode(QStringLiteral("key-visualizer"), QStringLiteral("hide"));
        backend.setCardBorderMode(QStringLiteral("sound"), QStringLiteral("hide"));
        backend.setCardBorderMode(QStringLiteral("clock"), QStringLiteral("bogus"));
        const QVariantMap expected{{QStringLiteral("clock"), QStringLiteral("hide")},
            {QStringLiteral("key-visualizer"), QStringLiteral("hide")}};
        QCOMPARE(backend.cardBorderModes(), expected);
        QTRY_COMPARE(observer.cardBorderModes(), expected);
    }

    void keysSectionSetsVisualizerOpacityAndBorder() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, config.path());

        Backend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(
            QFINDTESTDATA("../components/SettingsPanel.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        object->setProperty("section", QStringLiteral("keys"));
        auto *settings = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(settings);
        QQuickWindow window;
        window.resize(660, 900);
        settings->setHeight(900);
        settings->setParentItem(window.contentItem());
        window.show();
        QTRY_VERIFY(window.isExposed());

        auto *range = object->findChild<QQuickItem *>(
            QStringLiteral("key-visualizer-opacity-range"));
        QVERIFY(range && range->isVisible());
        QCOMPARE(qRound(range->property("value").toDouble()), 100);
        const QPoint start = range->mapToScene(QPointF(range->width() - 4,
            range->height() / 2)).toPoint();
        const QPoint end = range->mapToScene(QPointF(range->width() * 0.4,
            range->height() / 2)).toPoint();
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(&window, end);
        QTest::mouseMove(&window, end - QPoint(1, 0));
        // Nothing is written while the drag is in progress.
        QTest::qWait(30);
        QVERIFY(backend.cardOpacities().isEmpty());
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, end - QPoint(1, 0));
        QTRY_VERIFY(backend.cardOpacities().contains(QStringLiteral("key-visualizer")));
        const int saved = backend.cardOpacities().value(QStringLiteral("key-visualizer")).toInt();
        QVERIFY(saved > 20 && saved < 60);

        // The default theme draws no border, so "hide" starts selected.
        // Repeater delegates are only reachable through the visual item tree.
        std::function<QQuickItem *(QQuickItem *, const QString &)> findVisual;
        findVisual = [&findVisual](QQuickItem *item, const QString &name) {
            if (item->objectName() == name) return item;
            for (auto *child : item->childItems()) {
                if (auto *found = findVisual(child, name)) return found;
            }
            return static_cast<QQuickItem *>(nullptr);
        };
        auto *show = findVisual(settings, QStringLiteral("key-choice-check-border-show"));
        auto *hide = findVisual(settings, QStringLiteral("key-choice-check-border-hide"));
        QVERIFY(show && hide && !show->isVisible() && hide->isVisible());
        const QPointF showCenter = show->parentItem()->mapToScene(QPointF(
            show->parentItem()->width() / 2, show->parentItem()->height() / 2));
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, showCenter.toPoint());
        QTRY_COMPARE(backend.cardBorderModes().value(QStringLiteral("key-visualizer")).toString(),
            QStringLiteral("show"));
        QTRY_VERIFY(show->isVisible() && !hide->isVisible());
    }

    void persistsComponentOpacityAndShowsRange() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        const auto restoreConfig = qScopeGuard([previous] {
            if (previous.isNull()) qunsetenv("XDG_CONFIG_HOME");
            else qputenv("XDG_CONFIG_HOME", previous);
        });

        Backend backend;
        Backend observer;
        QCOMPARE(backend.componentOpacity(), 100);
        backend.setComponentOpacity(35);
        QCOMPARE(backend.componentOpacity(), 35);
        QTRY_COMPARE(observer.componentOpacity(), 35);

        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine, QUrl::fromLocalFile(
            QFINDTESTDATA("../components/SettingsPanel.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        object->setProperty("section", QStringLiteral("opacity"));
        auto *settings = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(settings);
        QQuickWindow window;
        window.resize(660, 510);
        settings->setParentItem(window.contentItem());
        window.show();
        QTRY_VERIFY(window.isExposed());

        auto *surface = object->findChild<QQuickItem *>(QStringLiteral("settings-surface"));
        auto *box = object->findChild<QQuickItem *>(QStringLiteral("component-opacity-box"));
        auto *range = object->findChild<QQuickItem *>(QStringLiteral("component-opacity-range"));
        auto *supported = object->findChild<QQuickItem *>(
            QStringLiteral("opacity-supported-zone"));
        auto *opaque = object->findChild<QQuickItem *>(QStringLiteral("opacity-opaque-zone"));
        auto *supportedRepeater = object->findChild<QQuickItem *>(
            QStringLiteral("opacity-supported-repeater"));
        auto *opaqueRepeater = object->findChild<QQuickItem *>(
            QStringLiteral("opacity-opaque-repeater"));
        QVERIFY(surface);
        QVERIFY(box);
        QVERIFY(range);
        QVERIFY(supported);
        QVERIFY(opaque);
        QVERIFY(supportedRepeater);
        QVERIFY(opaqueRepeater);
        QCOMPARE(supportedRepeater->property("count").toInt(), 14);
        QCOMPARE(opaqueRepeater->property("count").toInt(), 9);
        QCOMPARE(surface->property("color").value<QColor>().alpha(), 89);
        QVERIFY(!box->property("color").isValid());
        QCOMPARE(supported->property("color").value<QColor>().alpha(), 89);
        QCOMPARE(opaque->property("color").value<QColor>().alpha(), 255);

        QQuickItem *settingsTile = nullptr;
        QQuickItem *screenshotsTile = nullptr;
        for (int index = 0; index < supportedRepeater->property("count").toInt(); ++index) {
            QQuickItem *tile = nullptr;
            QVERIFY(QMetaObject::invokeMethod(supportedRepeater, "itemAt",
                Q_RETURN_ARG(QQuickItem *, tile), Q_ARG(int, index)));
            if (tile && tile->objectName() == QLatin1String("opacity-supported-settings"))
                settingsTile = tile;
            if (tile && tile->objectName() == QLatin1String("opacity-supported-screenshots"))
                screenshotsTile = tile;
        }
        QVERIFY(settingsTile);
        QVERIFY(screenshotsTile);
        QVERIFY(!backend.dockVisibleComponents().contains(QStringLiteral("screenshots")));
        QVERIFY(!backend.dockHiddenComponents().contains(QStringLiteral("screenshots")));
        QVERIFY(!backend.dockQuickComponents().contains(QStringLiteral("screenshots")));
        QQuickItem *screenshotsIcon = nullptr;
        for (auto *child : screenshotsTile->childItems()) {
            if (child->property("source").isValid()) screenshotsIcon = child;
        }
        QVERIFY(screenshotsIcon);
        QTRY_COMPARE(screenshotsIcon->property("status").toInt(), 1);
        const QPoint source = settingsTile->mapToScene(
            QPointF(settingsTile->width() / 2, settingsTile->height() / 2)).toPoint();
        const QPoint destination = opaque->mapToScene(QPointF(30, 70)).toPoint();
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, source);
        QTest::mouseMove(&window, source + QPoint(8, 0), 10);
        QTest::mouseMove(&window, destination, 10);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, destination);
        QVERIFY(!backend.opacityEnabledComponents().contains(QStringLiteral("settings")));
        QVERIFY(backend.opacityDisabledComponents().contains(QStringLiteral("settings")));
        QTRY_COMPARE(surface->property("color").value<QColor>().alpha(), 255);
        QTRY_COMPARE(supportedRepeater->property("count").toInt(), 13);
        QTRY_COMPARE(opaqueRepeater->property("count").toInt(), 10);

        backend.moveOpacityComponent(QStringLiteral("screenshots"), QStringLiteral("default"), {});
        QTRY_VERIFY(observer.opacityDisabledComponents().contains(QStringLiteral("screenshots")));
        Backend reloaded;
        QCOMPARE(reloaded.componentOpacity(), 35);
        QVERIFY(reloaded.opacityDisabledComponents().contains(QStringLiteral("settings")));
        QVERIFY(reloaded.opacityDisabledComponents().contains(QStringLiteral("screenshots")));
        backend.moveOpacityComponent(QStringLiteral("screenshots"), QStringLiteral("opacity"), {});
        QTRY_VERIFY(observer.opacityEnabledComponents().contains(QStringLiteral("screenshots")));
        backend.setComponentOpacity(-20);
        QCOMPARE(backend.componentOpacity(), 0);
        backend.setComponentOpacity(120);
        QCOMPARE(backend.componentOpacity(), 100);
    }

    void opensKeyVisualizerFromSettings() {
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray previous = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        {
            Backend backend;
            QQmlEngine engine;
            engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
            const QString file = QFINDTESTDATA("../components/SettingsPanel.qml");
            QVERIFY(!file.isEmpty());
            QQmlComponent component(&engine, QUrl::fromLocalFile(file));
            QVERIFY2(component.isReady(), qPrintable(component.errorString()));
            QScopedPointer<QObject> object(component.create());
            QVERIFY2(object, qPrintable(component.errorString()));
            auto *settings = qobject_cast<QQuickItem *>(object.data());
            QVERIFY(settings);
            settings->setProperty("section", QStringLiteral("keys"));
            QSignalSpy closeRequests(settings, SIGNAL(closeRequested()));
            QVERIFY(closeRequests.isValid());
            QQuickWindow window;
            window.resize(660, 510);
            settings->setParentItem(window.contentItem());
            window.show();

            QStringList checkNames;
            std::function<QQuickItem *(QQuickItem *, const QString &)> findVisual;
            findVisual = [&findVisual, &checkNames](QQuickItem *item, const QString &name) {
                if (!item->objectName().isEmpty()) checkNames.append(item->objectName());
                if (item->objectName() == name) return item;
                for (auto *child : item->childItems()) {
                    if (auto *found = findVisual(child, name)) return found;
                }
                return static_cast<QQuickItem *>(nullptr);
            };
            const auto check = [&findVisual, settings](const QString &key,
                const QString &value) {
                return findVisual(settings, QStringLiteral("key-choice-check-")
                    + key + QLatin1Char('-') + value);
            };
            for (const auto &selection : {
                     std::pair{QStringLiteral("fontSize"), QStringLiteral("md")},
                     std::pair{QStringLiteral("paddingX"), QStringLiteral("md")},
                     std::pair{QStringLiteral("paddingY"), QStringLiteral("md")},
                     std::pair{QStringLiteral("alignment"), QStringLiteral("center")}}) {
                auto *mark = check(selection.first, selection.second);
                QVERIFY2(mark, qPrintable(checkNames.join(QLatin1Char(','))));
                QVERIFY(mark->isVisible());
            }
            backend.setKeyVisualizerSetting(QStringLiteral("fontSize"), QStringLiteral("lg"));
            backend.setKeyVisualizerSetting(QStringLiteral("paddingX"), QStringLiteral("sm"));
            backend.setKeyVisualizerSetting(QStringLiteral("paddingY"), QStringLiteral("lg"));
            backend.setKeyVisualizerSetting(QStringLiteral("alignment"), QStringLiteral("right"));
            QTRY_VERIFY(check(QStringLiteral("fontSize"), QStringLiteral("lg"))->isVisible());
            QTRY_VERIFY(check(QStringLiteral("paddingX"), QStringLiteral("sm"))->isVisible());
            QTRY_VERIFY(check(QStringLiteral("paddingY"), QStringLiteral("lg"))->isVisible());
            QTRY_VERIFY(check(QStringLiteral("alignment"), QStringLiteral("right"))->isVisible());
            QVERIFY(!check(QStringLiteral("fontSize"), QStringLiteral("md"))->isVisible());
            const QString screenshot = qEnvironmentVariable("ZHYPRBOLA_KEY_CHOICE_SCREENSHOT");
            if (!screenshot.isEmpty())
                QVERIFY(window.grabWindow().save(screenshot));

            auto *button = object->findChild<QQuickItem *>(
                QStringLiteral("open-key-visualizer"));
            QVERIFY(button);
            QVERIFY(button->isVisible());
            auto *scroll = object->findChild<QQuickItem *>(
                QStringLiteral("key-visualizer-scroll"));
            QVERIFY(scroll);
            settings->setHeight(440);
            QCOMPARE(scroll->height(), 352.0);
            QVERIFY(scroll->clip());
            const qreal bottom = scroll->property("contentHeight").toReal() - scroll->height();
            QVERIFY(bottom > 0);
            QVERIFY(QMetaObject::invokeMethod(scroll, "flick",
                Q_ARG(qreal, 0.0), Q_ARG(qreal, -500.0)));
            QTRY_VERIFY(scroll->property("contentY").toReal() > 0);
            QVERIFY(QMetaObject::invokeMethod(scroll, "cancelFlick"));
            scroll->setProperty("contentY", bottom);
            QVERIFY(button->mapToItem(scroll, QPointF(0, 0)).y() >= 0);
            QVERIFY(button->mapToItem(scroll, QPointF(0, button->height())).y()
                <= scroll->height());
            const QPoint click = button->mapToScene(
                QPointF(button->width() / 2, button->height() / 2)).toPoint();
            QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, click);
            QCOMPARE(closeRequests.count(), 0);

            QFile request(config.filePath(QStringLiteral("zhyprbola/panel-request")));
            QVERIFY(request.open(QIODevice::ReadOnly));
            QVERIFY(request.readAll().trimmed().endsWith(":key-visualizer"));
        }
        if (previous.isEmpty()) qunsetenv("XDG_CONFIG_HOME");
        else qputenv("XDG_CONFIG_HOME", previous);
    }

    void rendersTypedKeys() {
        VisualizerBackend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        const QString file = QFINDTESTDATA("../components/KeyVisualizer.qml");
        QVERIFY(!file.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(file));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *visualizer = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(visualizer);
        QQuickWindow window;
        window.resize(480, 78);
        visualizer->setParentItem(window.contentItem());
        visualizer->setSize(QSizeF(480, 78));
        window.show();
        window.requestActivate();
        visualizer->forceActiveFocus();
        QTRY_VERIFY(visualizer->hasActiveFocus());

        QTest::keyClick(&window, Qt::Key_H);
        QTRY_COMPARE(visualizer->property("displayText").toString(), QStringLiteral("h"));
        QTest::keyClick(&window, Qt::Key_A, Qt::ControlModifier);
        QTRY_COMPARE(visualizer->property("displayText").toString(), QStringLiteral("h ^a"));
        QKeyEvent ctrlShift(QEvent::KeyPress, Qt::Key_A,
            Qt::ControlModifier | Qt::ShiftModifier, QString());
        QCoreApplication::sendEvent(&window, &ctrlShift);
        QCOMPARE(visualizer->property("displayText").toString(),
            QStringLiteral("h ^a ^A"));
        QKeyEvent shifted(QEvent::KeyPress, Qt::Key_A, Qt::ShiftModifier,
            QStringLiteral("A"));
        QCoreApplication::sendEvent(&window, &shifted);
        QCOMPARE(visualizer->property("displayText").toString(),
            QStringLiteral("h ^a ^A A"));
        QTest::keyClick(&window, Qt::Key_Shift);
        QCOMPARE(visualizer->property("displayText").toString(),
            QStringLiteral("h ^a ^A A"));

        QKeyEvent thai(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier,
            QString::fromUtf8("ก"));
        QCoreApplication::sendEvent(&window, &thai);
        QTRY_COMPARE(visualizer->property("displayText").toString(),
            QString::fromUtf8("h ^a ^A Aก"));
        QTest::keyClick(&window, Qt::Key_Space);
        QTest::keyClick(&window, Qt::Key_Backspace);
        QTRY_COMPARE(visualizer->property("displayText").toString(),
            QString::fromUtf8("h ^a ^A Aก␣ ⌫"));

        const QImage image = window.grabWindow();
        QVERIFY(!image.isNull());
        int inkPixels = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor pixel = image.pixelColor(x, y);
                if (pixel.red() < 130 && pixel.green() < 130 && pixel.blue() < 130)
                    ++inkPixels;
            }
        }
        QVERIFY(inkPixels > 30);

        object->setProperty("history", QVariantList{});
        QTest::keyClick(&window, Qt::Key_Tab);
        QTest::keyClick(&window, Qt::Key_Backtab, Qt::ShiftModifier);
        QTest::keyClick(&window, Qt::Key_Tab, Qt::ControlModifier);
        QCOMPARE(object->property("displayText").toString(),
            QStringLiteral("Tab Tab ^Tab"));
    }

    void rendersCtrlShiftChords_data() {
        QTest::addColumn<bool>("global");
        QTest::addColumn<bool>("ctrlFirst");
        QTest::addColumn<bool>("rightSide");
        for (bool global : {false, true}) {
            for (bool ctrlFirst : {false, true}) {
                for (bool rightSide : {false, true}) {
                    const QByteArray name = QByteArray(global ? "global-" : "local-")
                        + (ctrlFirst ? "ctrl-first-" : "shift-first-")
                        + (rightSide ? "right" : "left");
                    QTest::newRow(name.constData()) << global << ctrlFirst << rightSide;
                }
            }
        }
    }

    void rendersCtrlShiftChords() {
        QFETCH(bool, global);
        QFETCH(bool, ctrlFirst);
        QFETCH(bool, rightSide);
        VisualizerBackend backend;
        backend.setKeyCaptureAvailable(global);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *visualizer = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(visualizer);
        QQuickWindow window;
        window.resize(480, 78);
        visualizer->setParentItem(window.contentItem());
        visualizer->setSize(QSizeF(480, 78));
        window.show();
        window.requestActivate();
        visualizer->forceActiveFocus();
        QTRY_VERIFY(visualizer->hasActiveFocus());

        const auto send = [&](bool down, int key, Qt::KeyboardModifiers modifiers,
                              const QString &text = QString(), bool repeat = false) {
            if (global) {
                const QString name = key == Qt::Key_Control
                    ? (rightSide ? QStringLiteral("Control_R") : QStringLiteral("Control_L"))
                    : key == Qt::Key_Shift
                        ? (rightSide ? QStringLiteral("Shift_R") : QStringLiteral("Shift_L"))
                        : key == Qt::Key_Alt ? QStringLiteral("Alt_L") : QStringLiteral("a");
                if (down)
                    emit backend.globalKeyPressed(name, text,
                        modifiers.testFlag(Qt::ShiftModifier),
                        modifiers.testFlag(Qt::ControlModifier),
                        modifiers.testFlag(Qt::AltModifier), false);
                else
                    emit backend.globalKeyReleased(name);
            } else {
                QKeyEvent event(down ? QEvent::KeyPress : QEvent::KeyRelease,
                    key, modifiers, text, repeat);
                QCoreApplication::sendEvent(&window, &event);
            }
        };
        const int first = ctrlFirst ? Qt::Key_Control : Qt::Key_Shift;
        const int second = ctrlFirst ? Qt::Key_Shift : Qt::Key_Control;
        const auto firstFlag = ctrlFirst ? Qt::ControlModifier : Qt::ShiftModifier;
        const auto secondFlag = ctrlFirst ? Qt::ShiftModifier : Qt::ControlModifier;
        const auto both = Qt::ControlModifier | Qt::ShiftModifier;
        const auto display = [&] { return object->property("displayText").toString(); };
        const auto historySize = [&] {
            return object->property("history").value<QJSValue>().property("length").toInt();
        };
        const auto clear = [&] {
            return QMetaObject::invokeMethod(object.data(), "clearHistory");
        };
        const auto pressChord = [&] {
            send(true, first, Qt::NoModifier);
            // Some sources report the mask before adding the current modifier.
            send(true, second, firstFlag);
        };
        const auto releaseChord = [&] {
            send(false, first, secondFlag);
            send(false, second, Qt::NoModifier);
        };

        pressChord();
        QCOMPARE(display(), QStringLiteral("^Shift"));
        QCOMPARE(historySize(), 0);
        QVERIFY(object->property("styledText").toString().contains(
            QStringLiteral(">Shift</font>")));
        send(true, second, both, QString(), true);
        QCOMPARE(display(), QStringLiteral("^Shift"));
        releaseChord();
        QCOMPARE(display(), QStringLiteral("^Shift"));
        QCOMPARE(historySize(), 1);

        QVERIFY(clear());
        pressChord();
        send(true, Qt::Key_A, both, QStringLiteral("A"));
        QCOMPARE(display(), QStringLiteral("^A"));
        send(true, Qt::Key_A, both, QStringLiteral("A"), true);
        QCOMPARE(display(), QStringLiteral("^AA"));
        send(false, Qt::Key_A, both);
        releaseChord();
        QCOMPARE(display(), QStringLiteral("^AA"));
        QCOMPARE(historySize(), 2);

        QVERIFY(clear());
        send(true, Qt::Key_Shift, Qt::ShiftModifier);
        QCOMPARE(display(), QString());
        send(true, Qt::Key_A, Qt::ShiftModifier, QStringLiteral("A"));
        send(false, Qt::Key_A, Qt::ShiftModifier);
        send(false, Qt::Key_Shift, Qt::NoModifier);
        QCOMPARE(display(), QStringLiteral("A"));
        send(true, Qt::Key_Control, Qt::ControlModifier);
        send(true, Qt::Key_A, Qt::ControlModifier, QStringLiteral("A"));
        send(false, Qt::Key_A, Qt::ControlModifier);
        send(false, Qt::Key_Control, Qt::NoModifier);
        QCOMPARE(display(), QStringLiteral("A ^a"));

        QVERIFY(clear());
        pressChord();
        QVERIFY(clear());
        releaseChord();
        QCOMPARE(display(), QString());
        QCOMPARE(historySize(), 0);
        pressChord();
        releaseChord();
        QCOMPARE(display(), QStringLiteral("^Shift"));

        QVERIFY(clear());
        pressChord();
        send(true, Qt::Key_Alt, both | Qt::AltModifier);
        send(false, Qt::Key_Alt, both);
        releaseChord();
        QCOMPARE(display(), QString());
        QCOMPARE(historySize(), 0);

        pressChord();
        visualizer->setVisible(false);
        QVERIFY(!object->property("pendingCtrlShift").toBool());
        releaseChord();
        visualizer->setVisible(true);
        QCOMPARE(display(), QString());
        QCOMPARE(historySize(), 0);
    }

    void rendersHeldKeysWithoutRepeatingModifiers() {
        VisualizerBackend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        QQmlComponent component(&engine,
            QUrl::fromLocalFile(QFINDTESTDATA("../components/KeyVisualizer.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *visualizer = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(visualizer);
        QQuickWindow window;
        window.resize(480, 78);
        visualizer->setParentItem(window.contentItem());
        window.show();
        window.requestActivate();
        visualizer->forceActiveFocus();
        QTRY_VERIFY(visualizer->hasActiveFocus());
        const auto press = [&window](int key, Qt::KeyboardModifiers modifiers,
            const QString &text, bool repeat) {
            QKeyEvent event(QEvent::KeyPress, key, modifiers, text, repeat);
            QCoreApplication::sendEvent(&window, &event);
        };
        press(Qt::Key_A, Qt::NoModifier, QStringLiteral("a"), false);
        press(Qt::Key_A, Qt::NoModifier, QStringLiteral("a"), true);
        press(Qt::Key_A, Qt::NoModifier, QStringLiteral("a"), true);
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("aaa"));
        for (int key : {Qt::Key_Control, Qt::Key_Shift, Qt::Key_Alt, Qt::Key_Meta}) {
            press(key, Qt::NoModifier, QString(), false);
            press(key, Qt::NoModifier, QString(), true);
        }
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("aaa"));
        press(Qt::Key_A, Qt::ShiftModifier, QStringLiteral("A"), true);
        press(Qt::Key_A, Qt::ControlModifier, QString(), true);
        press(Qt::Key_Backspace, Qt::NoModifier, QString(), true);
        QCOMPARE(object->property("displayText").toString(),
            QString::fromUtf8("aaaA ^a ⌫"));

        object->setProperty("history", QVariantList{});
        backend.setKeyCaptureAvailable(true);
        for (const QString &name : {QStringLiteral("Control_L"),
                 QStringLiteral("Shift_L"), QStringLiteral("Alt_L"),
                 QStringLiteral("Super_L")}) {
            for (int i = 0; i < 3; ++i)
                emit backend.globalKeyPressed(name, QString(), true, true, true, true);
        }
        QCOMPARE(object->property("displayText").toString(), QString());
        for (int i = 0; i < 3; ++i)
            emit backend.globalKeyPressed(QStringLiteral("A"), QStringLiteral("A"),
                true, false, false, false);
        QCOMPARE(object->property("displayText").toString(), QStringLiteral("AAA"));
        for (int i = 0; i < 2; ++i)
            emit backend.globalKeyPressed(QStringLiteral("a"), QString(),
                false, true, false, false);
        QCOMPARE(object->property("displayText").toString(),
            QStringLiteral("AAA ^aa"));
        emit backend.globalKeyReleased(QStringLiteral("a"));
        emit backend.globalKeyReleased(QStringLiteral("Control_L"));
        emit backend.globalKeyPressed(QStringLiteral("a"), QStringLiteral("a"),
            false, false, false, false);
        QCOMPARE(object->property("displayText").toString(),
            QStringLiteral("AAA ^aa a"));
    }

    void keepsEarlierKeysBeforeLongRuns() {
        VisualizerBackend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        const QString file = QFINDTESTDATA("../components/KeyVisualizer.qml");
        QVERIFY(!file.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(file));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        backend.setKeyCaptureAvailable(true);

        const auto press = [&](const QString &key) {
            emit backend.globalKeyPressed(key, key, false, false, false, false);
        };
        for (const char c : std::string("hello"))
            press(QString(QLatin1Char(c)));
        press(QStringLiteral("space"));
        for (int i = 0; i < 60; ++i) press(QStringLiteral("j"));
        for (int i = 0; i < 60; ++i) press(QStringLiteral("k"));
        // Hundreds of presses in two runs must not push "hello" out of history.
        QCOMPARE(object->property("displayText").toString(),
            QString::fromUtf8("hello␣ jjj*60 kkk*60"));
    }

    void rendersGlobalKeysWithoutWindowFocus() {
        VisualizerBackend backend;
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
        const QString file = QFINDTESTDATA("../components/KeyVisualizer.qml");
        QVERIFY(!file.isEmpty());
        QQmlComponent component(&engine, QUrl::fromLocalFile(file));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QScopedPointer<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *visualizer = qobject_cast<QQuickItem *>(object.data());
        QVERIFY(visualizer);
        backend.setKeyCaptureAvailable(true);

        emit backend.globalKeyPressed(QStringLiteral("h"), QStringLiteral("h"),
            false, false, false, false);
        emit backend.globalKeyPressed(QStringLiteral("a"), QStringLiteral("a"),
            false, true, false, false);
        emit backend.globalKeyPressed(QStringLiteral("A"), QString(),
            true, true, false, false);
        emit backend.globalKeyPressed(QStringLiteral("Shift_L"), QString(),
            true, false, false, false);
        emit backend.globalKeyPressed(QStringLiteral("A"), QStringLiteral("A"),
            true, false, false, false);
        emit backend.globalKeyReleased(QStringLiteral("Shift_L"));
        emit backend.globalKeyPressed(QStringLiteral("Thai_kokai"),
            QString::fromUtf8("ก"), false, false, false, false);
        emit backend.globalKeyPressed(QStringLiteral("space"), QStringLiteral(" "),
            false, false, false, false);
        emit backend.globalKeyPressed(QStringLiteral("BackSpace"), QString(),
            false, false, false, false);
        QCOMPARE(visualizer->property("displayText").toString(),
            QString::fromUtf8("h ^a ^A Aก␣ ⌫"));

        visualizer->setProperty("history", QVariantList{});
        emit backend.globalKeyPressed(QStringLiteral("Shift_L"), QString(),
            true, false, false, false);
        for (const QChar letter : QStringLiteral("HEAD"))
            emit backend.globalKeyPressed(QString(letter), QString(letter),
                true, false, false, false);
        emit backend.globalKeyReleased(QStringLiteral("Shift_L"));
        QCOMPARE(visualizer->property("displayText").toString(), QStringLiteral("HEAD"));
        emit backend.globalKeyPressed(QStringLiteral("a"), QStringLiteral("a"),
            true, false, false, false);
        QCOMPARE(visualizer->property("displayText").toString(), QStringLiteral("HEADa"));

        QQuickWindow window;
        window.resize(480, 78);
        visualizer->setParentItem(window.contentItem());
        window.show();
        window.requestActivate();
        visualizer->forceActiveFocus();
        QTRY_VERIFY(visualizer->hasActiveFocus());
        QTest::keyClick(&window, Qt::Key_X);
        QCOMPARE(visualizer->property("displayText").toString(),
            QStringLiteral("HEADa"));

        visualizer->setProperty("history", QVariantList{});
        emit backend.globalKeyPressed(QStringLiteral("Tab"), QStringLiteral("\t"),
            false, false, false, false);
        emit backend.globalKeyPressed(QStringLiteral("ISO_Left_Tab"), QString(),
            true, false, false, false);
        emit backend.globalKeyPressed(QStringLiteral("Tab"), QStringLiteral("\t"),
            true, true, false, false);
        QCOMPARE(visualizer->property("displayText").toString(),
            QStringLiteral("Tab Tab ^Shift+Tab"));
    }
};

QTEST_MAIN(KeyVisualizerTest)
#include "key-visualizer.test.moc"
