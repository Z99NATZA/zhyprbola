#include "Backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QClipboard>
#include <QGuiApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUuid>
#include <QVariantMap>
#include <QUrlQuery>
#include <QtMath>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <algorithm>
#include <memory>

// xdg-desktop-portal FileChooser filter: (name, [(type, pattern)]).
struct NotePortalFilterRule {
    uint type = 0;
    QString pattern;
};
struct NotePortalFilter {
    QString name;
    QList<NotePortalFilterRule> rules;
};
Q_DECLARE_METATYPE(NotePortalFilterRule)
Q_DECLARE_METATYPE(NotePortalFilter)

QDBusArgument &operator<<(QDBusArgument &argument, const NotePortalFilterRule &rule) {
    argument.beginStructure();
    argument << rule.type << rule.pattern;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, NotePortalFilterRule &rule) {
    argument.beginStructure();
    argument >> rule.type >> rule.pattern;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const NotePortalFilter &filter) {
    argument.beginStructure();
    argument << filter.name << filter.rules;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, NotePortalFilter &filter) {
    argument.beginStructure();
    argument >> filter.name >> filter.rules;
    argument.endStructure();
    return argument;
}

namespace {
QString dockConfigPath(const QString &name) {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation))
        .filePath(QStringLiteral("zhyprbola/") + name);
}

constexpr int keyVisualizerMinimumWidth = 200;
constexpr int radialSpectrumMinimumSize = 220;
constexpr int audioSpectrumMinimumWidth = 330;
constexpr int audioSpectrumMinimumHeight = 129;
// Clock and Weather cards shrink to 70% of their default size at most.
const QSize clockMinimumSize(246, 120);
const QSize weatherMinimumSize(179, 120);

QSize clampCardSize(QSize size, QSize minimum) {
    return QSize(std::clamp(size.width(), minimum.width(), 4096),
        std::clamp(size.height(), minimum.height(), 4096));
}

// A WIDTHxHEIGHT file, or an invalid size when it is missing or malformed.
QSize readSizeFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QList<QByteArray> parts = file.readAll().trimmed().split('x');
    const int width = parts.size() == 2 ? parts[0].toInt() : 0;
    const int height = parts.size() == 2 ? parts[1].toInt() : 0;
    return width > 0 && height > 0 ? QSize(width, height) : QSize();
}
constexpr int keyCaptureRetryMs = 2000;
constexpr int keyCaptureWatchdogMs = 8000;

// Spectrum bar/ray width multiple, 1-5; missing or invalid reads as 1.
int readSpectrumWidth(const QString &name) {
    QFile file(dockConfigPath(name));
    if (!file.open(QIODevice::ReadOnly)) return 1;
    const int width = file.readAll().trimmed().toInt();
    return width >= 1 && width <= 5 ? width : 1;
}

QVariantMap defaultKeyVisualizerSettings() {
    return {{QStringLiteral("fontSize"), QStringLiteral("md")},
        {QStringLiteral("paddingX"), QStringLiteral("md")},
        {QStringLiteral("paddingY"), QStringLiteral("md")},
        {QStringLiteral("width"), 480},
        {QStringLiteral("alignment"), QStringLiteral("center")}};
}

QVariantMap validatedKeyVisualizerSettings(const QJsonObject &saved) {
    QVariantMap settings = defaultKeyVisualizerSettings();
    for (const QString &key : {QStringLiteral("fontSize"), QStringLiteral("paddingX"), QStringLiteral("paddingY"),
             QStringLiteral("alignment")}) {
        const QString value = saved.value(key).toString(
            key.startsWith(QLatin1String("padding")) ? saved.value(QStringLiteral("padding")).toString() : QString());
        const QStringList allowed = (key == QLatin1String("fontSize")
            || key.startsWith(QLatin1String("padding")))
            ? QStringList{QStringLiteral("sm"), QStringLiteral("md"), QStringLiteral("lg")}
            : QStringList{QStringLiteral("left"), QStringLiteral("center"), QStringLiteral("right")};
        if (allowed.contains(value)) settings.insert(key, value);
    }
    // The bubble width is set by dragging its edges; older configs migrate from maxWidth.
    const int width = saved.value(QStringLiteral("width")).toInt(
        saved.value(QStringLiteral("maxWidth")).toInt(-1));
    if (width > 0)
        settings.insert(QStringLiteral("width"), std::clamp(width, keyVisualizerMinimumWidth, 16384));
    return settings;
}

QStringList dateFormats() {
    return {QStringLiteral("yyyy-MM-dd"), QStringLiteral("dd-MM-yyyy"),
        QStringLiteral("yyyy/MM/dd"), QStringLiteral("dd/MM/yyyy"),
        QStringLiteral("yyyyMMdd"), QStringLiteral("ddMMyyyy"),
        QStringLiteral("d MMM yyyy"), QStringLiteral("ddd, d MMM yyyy")};
}

QVariantMap validatedDateTimeSettings(const QJsonObject &saved) {
    QVariantMap settings = {{QStringLiteral("dateFormat"), QStringLiteral("yyyy-MM-dd")},
        {QStringLiteral("dateLocale"), QStringLiteral("global")},
        {QStringLiteral("timeFormat"), QStringLiteral("24-colon")},
        {QStringLiteral("timeLocale"), QStringLiteral("global")},
        {QStringLiteral("showSeconds"), false}};
    const QString dateFormat = saved.value(QStringLiteral("dateFormat")).toString();
    if (dateFormats().contains(dateFormat))
        settings.insert(QStringLiteral("dateFormat"), dateFormat);
    for (const QString &key : {QStringLiteral("dateLocale"), QStringLiteral("timeLocale")}) {
        const QString value = saved.value(key).toString();
        if (value == QLatin1String("global") || value == QLatin1String("thai"))
            settings.insert(key, value);
    }
    const QString timeFormat = saved.value(QStringLiteral("timeFormat")).toString();
    if (QStringList{QStringLiteral("24-colon"), QStringLiteral("12-colon"),
            QStringLiteral("24-dot"), QStringLiteral("12-dot")}.contains(timeFormat))
        settings.insert(QStringLiteral("timeFormat"), timeFormat);
    if (saved.value(QStringLiteral("showSeconds")).isBool())
        settings.insert(QStringLiteral("showSeconds"), saved.value(QStringLiteral("showSeconds")).toBool());
    return settings;
}

QVariantMap validatedShowDesktopEdgeSettings(const QJsonObject &saved,
    const QString &fallbackPosition, const QString &fallbackAlignment) {
    QVariantMap settings{{QStringLiteral("position"), fallbackPosition},
        {QStringLiteral("width"), QStringLiteral("sm")},
        {QStringLiteral("height"), QStringLiteral("sm")},
        {QStringLiteral("alignment"), fallbackAlignment},
        {QStringLiteral("order"), QStringLiteral("screenshots-first")}};
    const QString position = saved.value(QStringLiteral("position")).toString();
    if (QStringList{QStringLiteral("left"), QStringLiteral("right"),
            QStringLiteral("top"), QStringLiteral("bottom")}.contains(position))
        settings.insert(QStringLiteral("position"), position);
    for (const QString &key : {QStringLiteral("width"), QStringLiteral("height")}) {
        const QString value = saved.value(key).toString();
        if (QStringList{QStringLiteral("sm"), QStringLiteral("md"),
                QStringLiteral("lg")}.contains(value))
            settings.insert(key, value);
    }
    QString alignment = saved.value(QStringLiteral("alignment")).toString();
    if (alignment == QLatin1String("top")) alignment = QStringLiteral("1");
    else if (alignment == QLatin1String("center")) alignment = QStringLiteral("3");
    else if (alignment == QLatin1String("bottom")) alignment = QStringLiteral("5");
    if (QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
            QStringLiteral("4"), QStringLiteral("5")}.contains(alignment))
        settings.insert(QStringLiteral("alignment"), alignment);
    const QString order = saved.value(QStringLiteral("order")).toString();
    if (order == QLatin1String("screenshots-first")
        || order == QLatin1String("show-desktop-first"))
        settings.insert(QStringLiteral("order"), order);
    return settings;
}

QString latinDigits(QString text) {
    for (int index = 0; index < text.size(); ++index) {
        const QChar character = text.at(index);
        if (character.unicode() >= 0x0e50 && character.unicode() <= 0x0e59)
            text[index] = QChar('0' + character.unicode() - 0x0e50);
    }
    return text;
}

QString formattedDate(const QDateTime &dateTime, const QString &format,
    const QString &localeName) {
    const bool thai = localeName == QLatin1String("thai");
    const QLocale locale(thai ? QLocale::Thai : QLocale::English,
        thai ? QLocale::Thailand : QLocale::UnitedStates);
    if (!thai) return locale.toString(dateTime, format);
    const int yearPosition = format.indexOf(QStringLiteral("yyyy"));
    if (yearPosition < 0) return latinDigits(locale.toString(dateTime, format));
    const QString before = format.left(yearPosition);
    const QString after = format.mid(yearPosition + 4);
    return latinDigits((before.isEmpty() ? QString() : locale.toString(dateTime, before))
        + QString::number(dateTime.date().year() + 543)
        + (after.isEmpty() ? QString() : locale.toString(dateTime, after)));
}

QString formattedTime(const QDateTime &dateTime, const QString &format,
    const QString &localeName, bool showSeconds) {
    const bool thai = localeName == QLatin1String("thai");
    const bool twelveHour = format.startsWith(QLatin1String("12"));
    const QString separator = format.endsWith(QLatin1String("dot"))
        ? QStringLiteral(".") : QStringLiteral(":");
    const QString pattern = (twelveHour ? QStringLiteral("hh") : QStringLiteral("HH"))
        + separator + QStringLiteral("mm")
        + (showSeconds ? separator + QStringLiteral("ss") : QString())
        + (twelveHour ? QStringLiteral(" AP") : QString());
    const QLocale locale(thai ? QLocale::Thai : QLocale::English,
        thai ? QLocale::Thailand : QLocale::UnitedStates);
    return latinDigits(locale.toString(dateTime, pattern));
}

bool writeDockConfig(const QString &name, const QString &value) {
    const QString path = dockConfigPath(name);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    if (file.write((value + QLatin1Char('\n')).toUtf8()) < 0) return false;
    return file.commit();
}

QString timestamp() {
    return QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
}

QString formatGiB(quint64 bytes) {
    return QString::number(double(bytes) / 1073741824.0, 'f', 1);
}

QString weatherDescription(int code) {
    if (code == 0) return QStringLiteral("Clear sky");
    if (code <= 3) return QStringLiteral("Partly cloudy");
    if (code == 45 || code == 48) return QStringLiteral("Foggy");
    if (code >= 51 && code <= 57) return QStringLiteral("Drizzle");
    if (code >= 61 && code <= 67) return QStringLiteral("Rainy");
    if (code >= 71 && code <= 77) return QStringLiteral("Snowy");
    if (code >= 80 && code <= 82) return QStringLiteral("Rain showers");
    if (code >= 85 && code <= 86) return QStringLiteral("Snow showers");
    if (code >= 95) return QStringLiteral("Thunderstorm");
    return QStringLiteral("Cloudy");
}

QStringList commandForApp(const QString &name) {
    if (name == QLatin1String("Code")) return {QStringLiteral("code")};
    if (name == QLatin1String("Browser")) {
        for (const auto &program : {"firefox", "google-chrome", "chromium"})
            if (!QStandardPaths::findExecutable(QString::fromLatin1(program)).isEmpty())
                return {QString::fromLatin1(program)};
    }
    if (name == QLatin1String("Terminal")) {
        for (const auto &program : {"x-terminal-emulator", "gnome-terminal", "konsole"})
            if (!QStandardPaths::findExecutable(QString::fromLatin1(program)).isEmpty())
                return {QString::fromLatin1(program)};
    }
    if (name == QLatin1String("Files")) return {QStringLiteral("xdg-open"), QDir::homePath()};
    if (name == QLatin1String("Docker")) return {QStringLiteral("docker-desktop")};
    if (name == QLatin1String("Git")) {
        for (const auto &program : {"git-gui", "gitk"})
            if (!QStandardPaths::findExecutable(QString::fromLatin1(program)).isEmpty())
                return {QString::fromLatin1(program)};
    }
    if (name == QLatin1String("Music")) {
        for (const auto &program : {"spotify", "rhythmbox", "amarok"})
            if (!QStandardPaths::findExecutable(QString::fromLatin1(program)).isEmpty())
                return {QString::fromLatin1(program)};
    }
    if (name == QLatin1String("Settings")) return {QStringLiteral("gnome-control-center")};
    return {};
}

bool panelProcessRunning(const QString &panelName) {
    const QString appPath = QCoreApplication::applicationFilePath();
    const QDir proc(QStringLiteral("/proc"));
    for (const QString &entry : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool validPid = false;
        entry.toInt(&validPid);
        if (!validPid) continue;

        QFile cmdline(proc.filePath(entry + QStringLiteral("/cmdline")));
        if (!cmdline.open(QIODevice::ReadOnly)) continue;

        const QList<QByteArray> args = cmdline.readAll().split('\0');
        bool hasApp = false;
        bool hasPanelOption = false;
        bool hasPanelName = false;
        for (const QByteArray &arg : args) {
            const QString text = QString::fromLocal8Bit(arg);
            hasApp = hasApp || text == appPath || QFileInfo(text).fileName()
                == QFileInfo(appPath).fileName();
            hasPanelOption = hasPanelOption || text == QLatin1String("--panel");
            hasPanelName = hasPanelName || text == panelName;
        }
        if (hasApp && hasPanelOption && hasPanelName)
            return true;
    }
    return false;
}

int wifiSignalFromProc() {
    QFile wireless(QStringLiteral("/proc/net/wireless"));
    if (!wireless.open(QIODevice::ReadOnly)) return 0;

    for (const QByteArray &line : wireless.readAll().split('\n')) {
        const int colon = line.indexOf(':');
        if (colon < 0) continue;

        const QList<QByteArray> fields = line.mid(colon + 1).simplified().split(' ');
        if (fields.size() < 2) continue;

        bool valid = false;
        const double linkQuality = fields.at(1).toDouble(&valid);
        if (valid) return qBound(0, qRound(linkQuality * 100.0 / 70.0), 100);
    }
    return 0;
}

QStringList componentKeys() {
    return {
        QStringLiteral("clock"),
        QStringLiteral("weather"),
        QStringLiteral("music"),
        QStringLiteral("apps"),
        QStringLiteral("system"),
        QStringLiteral("todo"),
        QStringLiteral("calendar"),
        QStringLiteral("spectrum")
    };
}

bool validComponentKey(const QString &key) {
    return componentKeys().contains(key);
}

QVariantList splitClockWeather(const QVariantList &items) {
    QVariantList result;
    for (const QVariant &item : items) {
        if (item.toString() == QLatin1String("clock-weather"))
            result << QStringLiteral("clock") << QStringLiteral("weather");
        else
            result.append(item);
    }
    return result;
}

QJsonArray splitClockWeather(const QJsonValue &items) {
    return QJsonArray::fromVariantList(splitClockWeather(items.toArray().toVariantList()));
}

QStringList dockComponentKeys() {
    return {QStringLiteral("workspaces"), QStringLiteral("search"),
        QStringLiteral("date-display"), QStringLiteral("time-display"),
        QStringLiteral("key-count"),
        QStringLiteral("settings"), QStringLiteral("bluetooth"),
        QStringLiteral("wifi"), QStringLiteral("clock"), QStringLiteral("weather"),
        QStringLiteral("system-status"), QStringLiteral("audio-spectrum"),
        QStringLiteral("music"), QStringLiteral("sound"), QStringLiteral("brightness"),
        QStringLiteral("battery"),
        QStringLiteral("todo"), QStringLiteral("note"),
        QStringLiteral("calendar"), QStringLiteral("input-source"),
        QStringLiteral("power"), QStringLiteral("components"),
        QStringLiteral("key-visualizer"), QStringLiteral("radial-spectrum")};
}

bool dockQuickAllowed(const QString &key) {
    return key != QLatin1String("apps") && key != QLatin1String("running")
        && key != QLatin1String("settings") && key != QLatin1String("components")
        && key != QLatin1String("workspaces") && key != QLatin1String("date-display")
        && key != QLatin1String("time-display") && key != QLatin1String("key-count");
}

QVariantMap normalizedDockLayout(const QVariantMap &saved, const QVariantMap &fallback) {
    const QVariantList input = saved.value("regions").toList();
    if (input.size() != 3) return fallback;
    QStringList known = dockComponentKeys();
    known << QStringLiteral("apps") << QStringLiteral("running");
    QSet<QString> seen;
    QVariantList regions;
    const auto take = [&seen, &known](const QVariant &value, const QString &zone) {
        QStringList result;
        for (const QVariant &entry : splitClockWeather(value.toList())) {
            const QString key = entry.toString();
            if (!known.contains(key) || seen.contains(key)
                || (zone != QLatin1String("region") && key == QLatin1String("settings"))
                || (zone == QLatin1String("quick") && !dockQuickAllowed(key))) continue;
            seen.insert(key);
            result.append(key);
        }
        return result;
    };
    for (const QVariant &region : input) regions.append(take(region, QStringLiteral("region")));
    QStringList hidden = take(saved.value("hidden"), QStringLiteral("hidden"));
    QStringList quick = take(saved.value("quick"), QStringLiteral("quick"));
    const QVariantList defaults = fallback.value("regions").toList();
    for (int index = 0; index < 3; ++index) {
        QStringList items = regions[index].toStringList();
        items.append(take(defaults[index], QStringLiteral("region")));
        regions[index] = items;
    }
    hidden.append(take(fallback.value("hidden"), QStringLiteral("hidden")));
    quick.append(take(fallback.value("quick"), QStringLiteral("quick")));
    return {{"version", 1}, {"regions", regions}, {"hidden", hidden}, {"quick", quick}};
}

QStringList defaultOpacityEnabledComponents() {
    return {QStringLiteral("settings"), QStringLiteral("bluetooth"),
        QStringLiteral("wifi"), QStringLiteral("clock"), QStringLiteral("weather"),
        QStringLiteral("key-visualizer"), QStringLiteral("system-status"),
        QStringLiteral("audio-spectrum"), QStringLiteral("radial-spectrum"),
        QStringLiteral("music"), QStringLiteral("todo"), QStringLiteral("note"),
        QStringLiteral("calendar"), QStringLiteral("screenshots")};
}

QStringList opacityComponentKeys() {
    QStringList keys = dockComponentKeys();
    keys.removeAll(QStringLiteral("workspaces"));
    keys.removeAll(QStringLiteral("search"));
    keys.append(QStringLiteral("screenshots"));
    return keys;
}

QPair<QStringList, QStringList> validatedOpacityComponents(const QJsonObject &saved) {
    const QStringList names = opacityComponentKeys();
    const QStringList defaults = defaultOpacityEnabledComponents();
    QStringList enabled;
    QStringList disabled;
    const auto append = [&names, &enabled, &disabled](const QJsonValue &value,
                            QStringList &target) {
        if (!value.isArray()) return;
        for (const QJsonValue &entry : splitClockWeather(value)) {
            const QString name = entry.toString();
            if (names.contains(name) && !enabled.contains(name) && !disabled.contains(name))
                target.append(name);
        }
    };
    append(saved.value(QStringLiteral("opacity")), enabled);
    append(saved.value(QStringLiteral("default")), disabled);
    for (const QString &name : names) {
        if (enabled.contains(name) || disabled.contains(name)) continue;
        (defaults.contains(name) ? enabled : disabled).append(name);
    }
    return {enabled, disabled};
}

QList<QByteArray> splitNetworkRow(const QByteArray &row) {
    QList<QByteArray> fields = row.split(':');
    if (fields.size() <= 4) return fields;

    QList<QByteArray> normalized;
    normalized.append(fields.takeFirst());
    const QByteArray security = fields.takeLast();
    const QByteArray signal = fields.takeLast();
    normalized.append(fields.join(":"));
    normalized.append(signal);
    normalized.append(security);
    return normalized;
}

QString bluetoothInfoValue(const QString &info, const QString &key) {
    const QString prefix = key + QStringLiteral(":");
    for (const QString &line : info.split('\n')) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(prefix)) return trimmed.mid(prefix.size()).trimmed();
    }
    return {};
}
}

Backend::Backend(QObject *parent, const QString &panelName) : QObject(parent) {
    // The old desktop clock toggle controlled both cards.
    QSettings componentSettings;
    if (!componentSettings.contains(QStringLiteral("components/weather")))
        componentSettings.setValue(QStringLiteral("components/weather"),
            componentSettings.value(QStringLiteral("components/clock"), true));
    const bool desktop = panelName.isEmpty();
    m_pollSystem = desktop || panelName == QLatin1String("system-status");
    m_pollWifi = desktop || panelName == QLatin1String("wifi");
    m_pollBluetooth = desktop || panelName == QLatin1String("bluetooth");
    m_pollWeather = desktop || panelName == QLatin1String("weather")
        || panelName == QLatin1String("clock-weather");
    m_pollMusic = desktop || panelName == QLatin1String("music");
    m_pollSpectrum = m_pollMusic || panelName == QLatin1String("audio-spectrum")
        || panelName == QLatin1String("radial-spectrum")
        || panelName == QLatin1String("edge-spectrum");
    connect(&m_themeWatcher, &QFileSystemWatcher::directoryChanged,
        this, &Backend::refreshTheme);
    connect(&m_themeWatcher, &QFileSystemWatcher::fileChanged,
        this, &Backend::refreshTheme);
    refreshTheme();
    connect(&m_keyVisualizerWatcher, &QFileSystemWatcher::directoryChanged,
        this, &Backend::refreshKeyVisualizerSettings);
    connect(&m_keyVisualizerWatcher, &QFileSystemWatcher::fileChanged,
        this, &Backend::refreshKeyVisualizerSettings);
    refreshKeyVisualizerSettings();
    connect(&m_dateTimeWatcher, &QFileSystemWatcher::directoryChanged,
        this, &Backend::refreshDateTimeSettings);
    connect(&m_dateTimeWatcher, &QFileSystemWatcher::fileChanged,
        this, &Backend::refreshDateTimeSettings);
    refreshDateTimeSettings();
    connect(&m_edgeSpectrumWatcher, &QFileSystemWatcher::directoryChanged,
        this, &Backend::refreshEdgeSpectrumLook);
    connect(&m_edgeSpectrumWatcher, &QFileSystemWatcher::fileChanged,
        this, &Backend::refreshEdgeSpectrumLook);
    refreshEdgeSpectrumLook();
    connect(&m_showDesktopEdgeWatcher, &QFileSystemWatcher::directoryChanged,
        this, &Backend::refreshShowDesktopEdgeSettings);
    connect(&m_showDesktopEdgeWatcher, &QFileSystemWatcher::fileChanged,
        this, &Backend::refreshShowDesktopEdgeSettings);
    refreshShowDesktopEdgeSettings();
    connect(&m_settingsSectionRequestWatcher, &QFileSystemWatcher::directoryChanged,
        this, &Backend::refreshSettingsSectionRequest);
    connect(&m_settingsSectionRequestWatcher, &QFileSystemWatcher::fileChanged,
        this, &Backend::refreshSettingsSectionRequest);
    refreshSettingsSectionRequest();
    m_keyCaptureRetry.setSingleShot(true);
    m_keyCaptureRetry.setInterval(keyCaptureRetryMs);
    connect(&m_keyCaptureRetry, &QTimer::timeout, this,
        [this]() { startKeyCaptureHelper(false); });
    m_keyCaptureWatchdog.setSingleShot(true);
    m_keyCaptureWatchdog.setInterval(keyCaptureWatchdogMs);
    connect(&m_keyCaptureWatchdog, &QTimer::timeout, &m_keyCapture, &QProcess::kill);
    connect(&m_keyCapture, &QProcess::readyReadStandardOutput,
        this, &Backend::readKeyCapture);
    connect(&m_keyCapture, &QProcess::finished, this,
        &Backend::keyCaptureHelperStopped);
    connect(&m_keyCapture, &QProcess::errorOccurred, this,
        [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) keyCaptureHelperStopped();
        });
    connect(&m_keyCaptureGrant, &QProcess::finished, this,
        [this](int exitCode, QProcess::ExitStatus status) {
            m_keyCaptureGrantPending = false;
            emit keyCaptureGrantPendingChanged();
            if (status == QProcess::NormalExit && exitCode == 0
                && m_keyCaptureRequested && !m_keyCaptureAvailable) {
                stopKeyCapture();
                startKeyCapture();
            }
        });
    connect(&m_keyCaptureGrant, &QProcess::errorOccurred, this,
        [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            m_keyCaptureGrantPending = false;
            emit keyCaptureGrantPendingChanged();
        });
    QFile dockPositionFile(dockConfigPath(QStringLiteral("dock-position")));
    if (dockPositionFile.open(QIODevice::ReadOnly)) {
        const QString position = QString::fromUtf8(dockPositionFile.readAll()).trimmed();
        if (position == QLatin1String("right") || position == QLatin1String("top")
            || position == QLatin1String("bottom"))
            m_dockPosition = position;
    }
    QFile dockBgOpacityFile(dockConfigPath(QStringLiteral("dock-bg-opacity")));
    if (dockBgOpacityFile.open(QIODevice::ReadOnly)) {
        bool valid = false;
        const int opacity = dockBgOpacityFile.readAll().trimmed().toInt(&valid);
        if (valid && opacity >= 0 && opacity <= 100)
            m_dockBgOpacity = opacity;
    }
    QFile dockUngroupWindowsFile(dockConfigPath(QStringLiteral("dock-ungroup-windows")));
    if (dockUngroupWindowsFile.open(QIODevice::ReadOnly))
        m_dockUngroupWindows = dockUngroupWindowsFile.readAll().trimmed() == "true";
    QFile dockAutohideFile(dockConfigPath(QStringLiteral("dock-autohide")));
    if (dockAutohideFile.open(QIODevice::ReadOnly))
        m_dockAutohide = dockAutohideFile.readAll().trimmed() == "true";
    QFile dockGroupsFile(dockConfigPath(QStringLiteral("dock-groups")));
    if (dockGroupsFile.open(QIODevice::ReadOnly)) {
        static const QStringList names = {QStringLiteral("apps"), QStringLiteral("running"),
            QStringLiteral("zhyprbola")};
        m_dockGroups.clear();
        const QString contents = QString::fromUtf8(dockGroupsFile.readAll());
        for (const QString &name : contents.split(QRegularExpression(QStringLiteral("[\\s,]+")),
                 Qt::SkipEmptyParts)) {
            if (names.contains(name) && !m_dockGroups.contains(name))
                m_dockGroups.append(name);
        }
        if (!m_dockGroups.contains(QStringLiteral("zhyprbola")))
            m_dockGroups.append(QStringLiteral("zhyprbola"));
    }
    QFile dockGroupOrderFile(dockConfigPath(QStringLiteral("dock-group-order")));
    if (dockGroupOrderFile.open(QIODevice::ReadOnly)) {
        const QStringList names = m_dockGroupOrder;
        QStringList order;
        const QString contents = QString::fromUtf8(dockGroupOrderFile.readAll());
        for (const QString &name : contents.split(QRegularExpression(QStringLiteral("[\\s,]+")),
                 Qt::SkipEmptyParts)) {
            if (names.contains(name) && !order.contains(name)) order.append(name);
        }
        for (const QString &name : names)
            if (!order.contains(name)) order.append(name);
        m_dockGroupOrder = order;
    }
    const QStringList componentNames = dockComponentKeys();
    m_dockVisibleComponents = componentNames;
    m_dockVisibleComponents.removeAll(QStringLiteral("sound"));
    m_dockVisibleComponents.removeAll(QStringLiteral("brightness"));
    m_dockVisibleComponents.removeAll(QStringLiteral("battery"));
    m_dockVisibleComponents.removeAll(QStringLiteral("key-visualizer"));
    m_dockVisibleComponents.removeAll(QStringLiteral("radial-spectrum"));
    m_dockQuickComponents = {QStringLiteral("sound"), QStringLiteral("brightness"),
        QStringLiteral("battery"), QStringLiteral("key-visualizer"),
        QStringLiteral("radial-spectrum")};
    QFile dockComponentsFile(dockConfigPath(QStringLiteral("dock-components")));
    if (dockComponentsFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(dockComponentsFile.readAll());
        const QJsonObject object = document.object();
        if (object.value(QStringLiteral("visible")).isArray()
            && object.value(QStringLiteral("hidden")).isArray()) {
            m_dockVisibleComponents.clear();
            m_dockQuickComponents.clear();
            for (const auto &entry : splitClockWeather(object.value(QStringLiteral("visible")))) {
                const QString name = entry.toString();
                if (componentNames.contains(name) && !m_dockVisibleComponents.contains(name))
                    m_dockVisibleComponents.append(name);
            }
            for (const auto &entry : splitClockWeather(object.value(QStringLiteral("hidden")))) {
                const QString name = entry.toString();
                if (componentNames.contains(name) && !m_dockVisibleComponents.contains(name)
                    && !m_dockHiddenComponents.contains(name))
                    m_dockHiddenComponents.append(name);
            }
            for (const auto &entry : splitClockWeather(object.value(QStringLiteral("quick")))) {
                const QString name = entry.toString();
                if (name != QLatin1String("components")
                    && name != QLatin1String("workspaces")
                    && name != QLatin1String("date-display")
                    && name != QLatin1String("time-display")
                    && name != QLatin1String("key-count")
                    && componentNames.contains(name)
                    && !m_dockVisibleComponents.contains(name)
                    && !m_dockHiddenComponents.contains(name)
                    && !m_dockQuickComponents.contains(name))
                    m_dockQuickComponents.append(name);
            }
            for (const QString &name : componentNames)
                if (name != QLatin1String("workspaces")
                    && name != QLatin1String("date-display")
                    && name != QLatin1String("time-display")
                    && name != QLatin1String("key-count")
                    && !m_dockVisibleComponents.contains(name)
                    && !m_dockHiddenComponents.contains(name)
                    && !m_dockQuickComponents.contains(name))
                    (name == QLatin1String("sound") || name == QLatin1String("brightness")
                        || name == QLatin1String("battery")
                        || name == QLatin1String("key-visualizer")
                        || name == QLatin1String("radial-spectrum")
                        ? m_dockQuickComponents : m_dockVisibleComponents).append(name);
            for (const QString &name : {QStringLiteral("key-count"), QStringLiteral("time-display"),
                     QStringLiteral("date-display"), QStringLiteral("workspaces")}) {
                if (!m_dockVisibleComponents.contains(name)
                    && !m_dockHiddenComponents.contains(name))
                    m_dockVisibleComponents.prepend(name);
            }
        }
    }
    m_dockHiddenComponents.removeAll(QStringLiteral("settings"));
    m_dockQuickComponents.removeAll(QStringLiteral("settings"));
    if (!m_dockVisibleComponents.contains(QStringLiteral("settings")))
        m_dockVisibleComponents.append(QStringLiteral("settings"));
    loadDockLayout();
    QFile wallpaperFile(dockConfigPath(QStringLiteral("use-wallpaper")));
    if (wallpaperFile.open(QIODevice::ReadOnly))
        m_useWallpaper = wallpaperFile.readAll().trimmed() == "true";
    QFile radialSizeFile(dockConfigPath(QStringLiteral("radial-spectrum-size")));
    if (radialSizeFile.open(QIODevice::ReadOnly)) {
        const int size = radialSizeFile.readAll().trimmed().toInt();
        if (size > 0)
            m_radialSpectrumSize = std::clamp(size, radialSpectrumMinimumSize, 4096);
    }
    QFile audioSizeFile(dockConfigPath(QStringLiteral("audio-spectrum-size")));
    if (audioSizeFile.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> parts = audioSizeFile.readAll().trimmed().split('x');
        const int width = parts.size() == 2 ? parts[0].toInt() : 0;
        const int height = parts.size() == 2 ? parts[1].toInt() : 0;
        if (width > 0 && height > 0) {
            m_audioSpectrumWidth = std::clamp(width, audioSpectrumMinimumWidth, 4096);
            m_audioSpectrumHeight = std::clamp(height, audioSpectrumMinimumHeight, 4096);
        }
    }
    const QSize clockSize = readSizeFile(dockConfigPath(QStringLiteral("clock-size")));
    if (clockSize.isValid()) m_clockSize = clampCardSize(clockSize, clockMinimumSize);
    const QSize weatherSize = readSizeFile(dockConfigPath(QStringLiteral("weather-size")));
    if (weatherSize.isValid()) m_weatherSize = clampCardSize(weatherSize, weatherMinimumSize);
    m_audioSpectrumBarWidth = readSpectrumWidth(QStringLiteral("audio-spectrum-bar-width"));
    m_radialSpectrumRayWidth = readSpectrumWidth(QStringLiteral("radial-spectrum-ray-width"));
    QFile edgeEnabledFile(dockConfigPath(QStringLiteral("edge-spectrum-enabled")));
    if (edgeEnabledFile.open(QIODevice::ReadOnly))
        m_edgeSpectrumEnabled = edgeEnabledFile.readAll().trimmed() == "true";
    QFile edgePositionFile(dockConfigPath(QStringLiteral("edge-spectrum-position")));
    if (edgePositionFile.open(QIODevice::ReadOnly)) {
        const QString position = QString::fromUtf8(edgePositionFile.readAll()).trimmed();
        if (position == QLatin1String("left") || position == QLatin1String("right")
            || position == QLatin1String("top") || position == QLatin1String("bottom"))
            m_edgeSpectrumPosition = position;
    }
    loadTasks();
    QFile taskVimFile(dockConfigPath(QStringLiteral("task-vim-enabled")));
    if (taskVimFile.open(QIODevice::ReadOnly))
        m_taskVimEnabled = taskVimFile.readAll().trimmed() == "true";
    QFile noteVimFile(dockConfigPath(QStringLiteral("note-vim-enabled")));
    if (noteVimFile.open(QIODevice::ReadOnly))
        m_noteVimEnabled = noteVimFile.readAll().trimmed() == "true";
    QFile noteFile(dockConfigPath(QStringLiteral("note-last-file")));
    if (noteFile.open(QIODevice::ReadOnly))
        m_noteLastFile = QString::fromUtf8(noteFile.readAll()).trimmed();
    QFile noteOpenFile(dockConfigPath(QStringLiteral("note-open-files")));
    if (noteOpenFile.open(QIODevice::ReadOnly)) {
        for (const QString &line : QString::fromUtf8(noteOpenFile.readAll()).split(QLatin1Char('\n'))) {
            if (!line.trimmed().isEmpty()) m_noteOpenFiles.append(line.trimmed());
        }
    }

    m_location = qEnvironmentVariable("ZHYPRBOLA_LOCATION", "Bangkok");
    m_userName = qEnvironmentVariable("USER", "User");

    QFile cpuInfo(QStringLiteral("/proc/cpuinfo"));
    if (cpuInfo.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : cpuInfo.readAll().split('\n')) {
            if (line.startsWith("model name")) {
                m_cpuDetail = QString::fromUtf8(line.mid(line.indexOf(':') + 1)).trimmed();
                break;
            }
        }
    }
    if (m_cpuDetail.isEmpty()) m_cpuDetail = QStringLiteral("CPU");

    connect(&m_systemTimer, &QTimer::timeout, this, &Backend::refreshSystem);
    m_systemTimer.setInterval(2000);
    connect(&m_weatherTimer, &QTimer::timeout, this, &Backend::refreshWeather);
    m_weatherTimer.setInterval(15 * 60 * 1000);
    connect(&m_musicTimer, &QTimer::timeout, this, &Backend::refreshMusic);
    m_musicTimer.setInterval(2000);
    connect(&m_cava, &QProcess::readyReadStandardOutput, this, &Backend::readSpectrum);
    connect(&m_cava, &QProcess::finished, this, [this]() {
        const bool restart = m_spectrumStopping && m_panelActive;
        m_spectrumStopping = false;
        if (restart) startSpectrum();
    });
    // The desktop/edge hosts do not use PanelHost's visibility lifecycle.
    if (desktop || panelName == QLatin1String("edge-spectrum"))
        QTimer::singleShot(0, this, [this]() { setPanelActive(true); });
}

void Backend::setPanelActive(bool active) {
    if (m_panelActive == active) return;
    m_panelActive = active;
    if (!active) {
        m_systemTimer.stop();
        m_weatherTimer.stop();
        m_musicTimer.stop();
        if (m_cava.state() != QProcess::NotRunning) {
            m_spectrumStopping = true;
            m_cava.kill();
        }
        return;
    }
    if (m_pollSystem || m_pollWifi || m_pollBluetooth) {
        m_systemTimer.start();
        refreshSystem();
        if (m_pollWifi) refreshWifiNetworks();
    }
    if (m_pollWeather) {
        m_weatherTimer.start();
        refreshWeather();
    }
    if (m_pollMusic) {
        m_musicTimer.start();
        refreshMusic();
    }
    if (m_pollSpectrum) startSpectrum();
}

void Backend::startSpectrum() {
    const QString config = QDir(QCoreApplication::applicationDirPath())
        .absoluteFilePath(QStringLiteral("../components/cava.conf"));
    if (m_cava.state() == QProcess::NotRunning && QFileInfo::exists(config)
        && !QStandardPaths::findExecutable(QStringLiteral("cava")).isEmpty()) {
        m_cavaBuffer.clear();
        m_cava.start(QStringLiteral("cava"), {QStringLiteral("-p"), config});
    }
}

void Backend::query(const QString &program, const QStringList &arguments,
    std::function<void(QueryResult)> completed, int timeoutMs) {
    m_queryQueue.enqueue({program, arguments, std::move(completed), timeoutMs});
    startQueries();
}

void Backend::startQueries() {
    // Bound the number of helpers even when BlueZ returns many known devices.
    while (!m_queryQueue.isEmpty() && m_queries.size() < 4) {
        const auto request = m_queryQueue.dequeue();
        auto *process = new QProcess(this);
        m_queries.insert(process);
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
        process->setProcessEnvironment(environment);
        auto *timeout = new QTimer(process);
        timeout->setSingleShot(true);
        connect(timeout, &QTimer::timeout, process, [process]() {
            process->setProperty("timedOut", true);
            process->kill();
        });
        const auto finish = [this, process, timeout, completed = request.completed](bool success) {
            if (process->property("queryFinished").toBool()) return;
            process->setProperty("queryFinished", true);
            timeout->stop();
            m_queries.remove(process);
            const QueryResult result{success && !process->property("timedOut").toBool(),
                process->readAllStandardOutput()};
            process->deleteLater();
            completed(result);
            startQueries();
        };
        connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
            finish(code == 0 && status == QProcess::NormalExit);
        });
        connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) finish(false);
        });
        timeout->start(request.timeoutMs);
        process->start(request.program, request.arguments);
    }
}

void Backend::refreshRadio(const QString &radio, Completion completed) {
    if (radio == QLatin1String("wifi")) {
        refreshWifiStatus([this, completed]() { refreshWifiNetworks(completed); });
    } else {
        refreshBluetoothDevices(completed);
    }
}

// Cards with their own border and opacity: set from a card's right-click menu,
// or from Settings for the key visualizer. Note and Screenshots live in their own
// windows, so they are not componentKeys(). ScreenshotBackend writes its own key.
QStringList cardBorderKeys() {
    return {
        QStringLiteral("clock"),
        QStringLiteral("weather"),
        QStringLiteral("music"),
        QStringLiteral("todo"),
        QStringLiteral("note"),
        QStringLiteral("calendar"),
        QStringLiteral("system-status"),
        QStringLiteral("audio-spectrum"),
        QStringLiteral("radial-spectrum"),
        QStringLiteral("key-visualizer"),
        QStringLiteral("wifi"),
        QStringLiteral("bluetooth"),
        QStringLiteral("screenshots")
    };
}

QVariantMap validatedCardOpacities(const QJsonObject &saved) {
    QVariantMap opacities;
    for (const QString &key : cardBorderKeys()) {
        const QJsonValue value = saved.value(key);
        if (!value.isDouble()) continue;
        const int opacity = value.toInt(-1);
        if (opacity >= 0 && opacity <= 100) opacities.insert(key, opacity);
    }
    return opacities;
}

QVariantMap validatedCardBorderModes(const QJsonObject &saved) {
    QVariantMap modes;
    for (const QString &key : cardBorderKeys()) {
        const QString mode = saved.value(key).toString();
        if (mode == QLatin1String("show") || mode == QLatin1String("hide"))
            modes.insert(key, mode);
    }
    return modes;
}

bool writeCardBorderModes(const QVariantMap &modes) {
    return writeDockConfig(QStringLiteral("card-border"), QString::fromUtf8(
        QJsonDocument(QJsonObject::fromVariantMap(modes)).toJson(QJsonDocument::Compact)));
}

// Border modes used to live in QSettings, which other processes never see
// change. Copy them into the watched card-border file once.
void migrateCardBorderModes(const QString &path) {
    if (QFileInfo::exists(path)) return;
    QSettings settings;
    QVariantMap modes;
    for (const QString &key : cardBorderKeys()) {
        const QString mode = settings.value(QStringLiteral("%1/borderMode").arg(key)).toString();
        if (mode == QLatin1String("show") || mode == QLatin1String("hide"))
            modes.insert(key, mode);
    }
    if (!modes.isEmpty() && writeCardBorderModes(modes)) {
        for (const QString &key : cardBorderKeys())
            settings.remove(QStringLiteral("%1/borderMode").arg(key));
    }
}

bool writeCardOpacities(const QVariantMap &opacities) {
    return writeDockConfig(QStringLiteral("card-opacity"), QString::fromUtf8(
        QJsonDocument(QJsonObject::fromVariantMap(opacities)).toJson(QJsonDocument::Compact)));
}

void Backend::refreshTheme() {
    const QString configRoot = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    QDir().mkpath(configRoot);
    const QString themeDir = QDir(configRoot).filePath(QStringLiteral("zhyprbola"));
    const QString themeFile = QDir(themeDir).filePath(QStringLiteral("theme"));
    const QString opacityFilePath = QDir(themeDir).filePath(
        QStringLiteral("component-opacity"));
    const QString opacityComponentsPath = QDir(themeDir).filePath(
        QStringLiteral("component-opacity-components"));
    const QString cardOpacityPath = QDir(themeDir).filePath(QStringLiteral("card-opacity"));
    const QString cardBorderPath = QDir(themeDir).filePath(QStringLiteral("card-border"));
    migrateCardBorderModes(cardBorderPath);
    for (const QString &path : {configRoot, themeDir, themeFile, opacityFilePath,
             opacityComponentsPath, cardOpacityPath, cardBorderPath}) {
        if (QFileInfo::exists(path) && !m_themeWatcher.files().contains(path)
            && !m_themeWatcher.directories().contains(path))
            m_themeWatcher.addPath(path);
    }

    QFile file(themeFile);
    QString name = QStringLiteral("current");
    if (file.open(QIODevice::ReadOnly)) {
        QString value = QString::fromUtf8(file.readAll()).trimmed();
        if (value == QLatin1String("rose-galaxy")) value = QStringLiteral("mauve");
        if (value == QLatin1String("white") || value == QLatin1String("white-sky")
            || value == QLatin1String("forest") || value == QLatin1String("one-half-gray")
            || value == QLatin1String("red") || value == QLatin1String("mauve")
            || value == QLatin1String("silver-dawn"))
            name = value;
    }
    if (name != m_themeName) {
        m_themeName = name;
        emit themeChanged();
    }

    QFile opacityFile(opacityFilePath);
    int opacity = 100;
    if (opacityFile.open(QIODevice::ReadOnly)) {
        bool valid = false;
        const int saved = opacityFile.readAll().trimmed().toInt(&valid);
        if (valid && saved >= 0 && saved <= 100) opacity = saved;
    }
    if (opacity != m_componentOpacity) {
        m_componentOpacity = opacity;
        emit componentOpacityChanged();
    }

    QFile opacityComponentsFile(opacityComponentsPath);
    QJsonObject savedOpacityComponents;
    if (opacityComponentsFile.open(QIODevice::ReadOnly))
        savedOpacityComponents = QJsonDocument::fromJson(
            opacityComponentsFile.readAll()).object();
    const auto opacityComponents = validatedOpacityComponents(savedOpacityComponents);
    if (opacityComponents.first != m_opacityEnabledComponents
        || opacityComponents.second != m_opacityDisabledComponents) {
        m_opacityEnabledComponents = opacityComponents.first;
        m_opacityDisabledComponents = opacityComponents.second;
        emit componentOpacityChanged();
    }

    QFile cardOpacityFile(cardOpacityPath);
    QJsonObject savedCardOpacities;
    if (cardOpacityFile.open(QIODevice::ReadOnly))
        savedCardOpacities = QJsonDocument::fromJson(cardOpacityFile.readAll()).object();
    const QVariantMap cardOpacities = validatedCardOpacities(savedCardOpacities);
    if (cardOpacities != m_cardOpacities) {
        m_cardOpacities = cardOpacities;
        emit componentOpacityChanged();
    }

    QFile cardBorderFile(cardBorderPath);
    QJsonObject savedCardBorders;
    if (cardBorderFile.open(QIODevice::ReadOnly))
        savedCardBorders = QJsonDocument::fromJson(cardBorderFile.readAll()).object();
    const QVariantMap cardBorderModes = validatedCardBorderModes(savedCardBorders);
    if (cardBorderModes != m_cardBorderModes) {
        m_cardBorderModes = cardBorderModes;
        emit cardBorderModesChanged();
    }
}

void Backend::setThemeName(const QString &name) {
    static const QStringList names = {QStringLiteral("current"), QStringLiteral("white"),
        QStringLiteral("white-sky"), QStringLiteral("forest"),
        QStringLiteral("one-half-gray"), QStringLiteral("red"),
        QStringLiteral("mauve"), QStringLiteral("silver-dawn")};
    if (!names.contains(name) || name == m_themeName) return;
    if (writeDockConfig(QStringLiteral("theme"), name)) refreshTheme();
}

void Backend::setCardBorderMode(const QString &key, const QString &mode) {
    if (!cardBorderKeys().contains(key)) return;
    if (mode != QLatin1String("show") && mode != QLatin1String("hide")) return;
    if (m_cardBorderModes.value(key).toString() == mode) return;

    QVariantMap modes = m_cardBorderModes;
    modes.insert(key, mode);
    if (!writeCardBorderModes(modes)) return;
    m_cardBorderModes = modes;
    emit cardBorderModesChanged();
}

void Backend::setComponentOpacity(int opacity) {
    opacity = qBound(0, opacity, 100);
    // The Settings value overrides a card's own opacity only for cards in the
    // Opacity zone; cards outside it keep what their menu set.
    QVariantMap cardOpacities = m_cardOpacities;
    for (const QString &key : m_opacityEnabledComponents) cardOpacities.remove(key);
    if (cardOpacities != m_cardOpacities && writeCardOpacities(cardOpacities)) {
        m_cardOpacities = cardOpacities;
        emit componentOpacityChanged();
    }

    if (opacity == m_componentOpacity) return;
    if (!writeDockConfig(QStringLiteral("component-opacity"), QString::number(opacity))) return;
    m_componentOpacity = opacity;
    emit componentOpacityChanged();
}

// Called once per finished change (slider release), not while dragging, so other
// processes reload the file only once.
void Backend::setCardOpacity(const QString &key, int opacity) {
    if (!cardBorderKeys().contains(key)) return;
    opacity = qBound(0, opacity, 100);
    if (m_cardOpacities.value(key) == opacity) return;
    QVariantMap cardOpacities = m_cardOpacities;
    cardOpacities.insert(key, opacity);
    if (!writeCardOpacities(cardOpacities)) return;
    m_cardOpacities = cardOpacities;
    emit componentOpacityChanged();
}

void Backend::moveOpacityComponent(const QString &key, const QString &destination,
    const QString &beforeKey) {
    if (!opacityComponentKeys().contains(key) || beforeKey == key
        || (destination != QLatin1String("opacity")
            && destination != QLatin1String("default"))) return;

    QStringList enabled = m_opacityEnabledComponents;
    QStringList disabled = m_opacityDisabledComponents;
    enabled.removeAll(key);
    disabled.removeAll(key);
    QStringList &target = destination == QLatin1String("opacity") ? enabled : disabled;
    const int index = beforeKey.isEmpty() ? target.size() : target.indexOf(beforeKey);
    if (index < 0) return;
    target.insert(index, key);
    if (enabled == m_opacityEnabledComponents && disabled == m_opacityDisabledComponents)
        return;

    const QJsonObject object{
        {QStringLiteral("opacity"), QJsonArray::fromStringList(enabled)},
        {QStringLiteral("default"), QJsonArray::fromStringList(disabled)}};
    if (!writeDockConfig(QStringLiteral("component-opacity-components"),
            QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)))) return;
    m_opacityEnabledComponents = enabled;
    m_opacityDisabledComponents = disabled;
    emit componentOpacityChanged();
}

void Backend::setDockPosition(const QString &position) {
    static const QStringList positions = {QStringLiteral("left"), QStringLiteral("right"),
        QStringLiteral("top"), QStringLiteral("bottom")};
    if (!positions.contains(position) || position == m_dockPosition) return;
    if (!writeDockConfig(QStringLiteral("dock-position"), position)) return;
    m_dockPosition = position;
    emit dockSettingsChanged();
}

void Backend::setDockBgOpacity(int opacity) {
    opacity = qBound(0, opacity, 100);
    if (opacity == m_dockBgOpacity) return;
    if (!writeDockConfig(QStringLiteral("dock-bg-opacity"), QString::number(opacity))) return;
    m_dockBgOpacity = opacity;
    emit dockSettingsChanged();
}

void Backend::setDockGroupEnabled(const QString &group, bool enabled) {
    static const QStringList names = {QStringLiteral("apps"), QStringLiteral("running"),
        QStringLiteral("zhyprbola")};
    if (!names.contains(group) || (group == QLatin1String("zhyprbola") && !enabled)
        || m_dockGroups.contains(group) == enabled) return;
    if (QFileInfo::exists(dockConfigPath(QStringLiteral("dock-layout")))) {
        moveDockLayoutItem(group, enabled
            ? QStringLiteral("region-%1").arg(m_dockGroupOrder.indexOf(group) + 1)
            : QStringLiteral("hidden"), {});
        return;
    }

    QStringList next = m_dockGroups;
    if (enabled) next.append(group);
    else next.removeAll(group);
    if (!writeDockConfig(QStringLiteral("dock-groups"), next.join(QLatin1Char(',')))) return;
    m_dockGroups = next;
    loadDockLayout();
    emit dockSettingsChanged();
}

void Backend::moveDockGroup(const QString &source, int targetIndex) {
    const int from = m_dockGroupOrder.indexOf(source);
    if (from < 0 || targetIndex < 0 || targetIndex >= m_dockGroupOrder.size()
        || from == targetIndex) return;
    QStringList next = m_dockGroupOrder;
    next.removeAt(from);
    next.insert(targetIndex, source);
    if (QFileInfo::exists(dockConfigPath(QStringLiteral("dock-layout")))) {
        QVariantMap layout = m_dockLayout;
        QVariantList regions = layout.value("regions").toList();
        regions.move(from, targetIndex);
        layout.insert("regions", regions);
        if (!saveDockLayout(layout)) return;
        if (writeDockConfig(QStringLiteral("dock-group-order"), next.join(QLatin1Char(','))))
            m_dockGroupOrder = next;
        return;
    }
    if (!writeDockConfig(QStringLiteral("dock-group-order"), next.join(QLatin1Char(',')))) return;
    m_dockGroupOrder = next;
    if (!QFileInfo::exists(dockConfigPath(QStringLiteral("dock-layout")))) loadDockLayout();
    emit dockSettingsChanged();
}

void Backend::moveDockComponent(const QString &key, const QString &destination,
    const QString &beforeKey) {
    if (QFileInfo::exists(dockConfigPath(QStringLiteral("dock-layout")))) {
        QString zone = destination;
        if (destination == QLatin1String("visible")) {
            int index = 2;
            const QVariantList regions = m_dockLayout.value("regions").toList();
            for (int i = 0; i < regions.size(); ++i)
                if (regions[i].toStringList().contains(beforeKey.isEmpty() ? key : beforeKey)) index = i;
            zone = QStringLiteral("region-%1").arg(index + 1);
        }
        moveDockLayoutItem(key, zone, beforeKey);
        return;
    }
    if (!dockComponentKeys().contains(key) || beforeKey == key
        || (destination != QLatin1String("visible")
            && destination != QLatin1String("hidden")
            && destination != QLatin1String("quick"))
        || (key == QLatin1String("settings") && destination != QLatin1String("visible"))
        || ((key == QLatin1String("components")
                || key == QLatin1String("workspaces")
                || key == QLatin1String("date-display")
                || key == QLatin1String("time-display")
                || key == QLatin1String("key-count"))
            && destination == QLatin1String("quick"))) return;

    QStringList visible = m_dockVisibleComponents;
    QStringList hidden = m_dockHiddenComponents;
    QStringList quick = m_dockQuickComponents;
    visible.removeAll(key);
    hidden.removeAll(key);
    quick.removeAll(key);
    QStringList &target = destination == QLatin1String("visible") ? visible
        : destination == QLatin1String("hidden") ? hidden : quick;
    int index = beforeKey.isEmpty() ? target.size() : target.indexOf(beforeKey);
    if (index < 0) return;
    target.insert(index, key);
    if (visible == m_dockVisibleComponents && hidden == m_dockHiddenComponents
        && quick == m_dockQuickComponents) return;

    QJsonObject object;
    object.insert(QStringLiteral("visible"), QJsonArray::fromStringList(visible));
    object.insert(QStringLiteral("hidden"), QJsonArray::fromStringList(hidden));
    object.insert(QStringLiteral("quick"), QJsonArray::fromStringList(quick));
    if (!writeDockConfig(QStringLiteral("dock-components"),
            QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)))) return;
    m_dockVisibleComponents = visible;
    m_dockHiddenComponents = hidden;
    m_dockQuickComponents = quick;
    loadDockLayout();
    emit dockSettingsChanged();
}

void Backend::loadDockLayout() {
    QVariantList regions;
    QStringList hidden = m_dockHiddenComponents;
    for (const QString &group : m_dockGroupOrder) {
        QStringList items;
        if (group == QLatin1String("zhyprbola")) items = m_dockVisibleComponents;
        else if (m_dockGroups.contains(group)) items.append(group);
        else hidden.append(group);
        regions.append(items);
    }
    hidden.removeDuplicates();
    const QVariantMap fallback{{"version", 1}, {"regions", regions},
        {"hidden", hidden}, {"quick", m_dockQuickComponents}};
    QFile file(dockConfigPath(QStringLiteral("dock-layout")));
    m_dockLayout = fallback;
    if (file.open(QIODevice::ReadOnly))
        m_dockLayout = normalizedDockLayout(QJsonDocument::fromJson(file.readAll()).toVariant().toMap(), fallback);
    syncDockLayout();
}

void Backend::syncDockLayout() {
    m_dockVisibleComponents.clear();
    m_dockGroups = {QStringLiteral("zhyprbola")};
    for (const QVariant &region : m_dockLayout.value("regions").toList()) {
        for (const QString &key : region.toStringList()) {
            if (key == QLatin1String("apps") || key == QLatin1String("running"))
                m_dockGroups.append(key);
            else m_dockVisibleComponents.append(key);
        }
    }
    m_dockHiddenComponents = m_dockLayout.value("hidden").toStringList();
    m_dockQuickComponents = m_dockLayout.value("quick").toStringList();
}

bool Backend::saveDockLayout(const QVariantMap &layout) {
    if (layout == m_dockLayout) return true;
    if (!writeDockConfig(QStringLiteral("dock-layout"),
        QString::fromUtf8(QJsonDocument::fromVariant(layout).toJson(QJsonDocument::Compact)))) return false;
    m_dockLayout = layout;
    syncDockLayout();
    emit dockSettingsChanged();
    return true;
}

void Backend::moveDockLayoutItem(const QString &key, const QString &destination,
    const QString &beforeKey) {
    QStringList known = dockComponentKeys();
    known << QStringLiteral("apps") << QStringLiteral("running");
    const int region = destination.startsWith(QLatin1String("region-"))
        ? destination.mid(7).toInt() - 1 : -1;
    const bool onDock = region >= 0 && region < 3;
    if (!known.contains(key) || beforeKey == key
        || (!onDock && destination != QLatin1String("hidden") && destination != QLatin1String("quick"))
        || (key == QLatin1String("settings") && !onDock)
        || (destination == QLatin1String("quick") && !dockQuickAllowed(key))) return;
    QVariantMap next = m_dockLayout;
    QVariantList regions = next.value("regions").toList();
    if (regions.size() != 3) return;
    for (QVariant &value : regions) {
        QStringList items = value.toStringList();
        items.removeAll(key);
        value = items;
    }
    QStringList hidden = next.value("hidden").toStringList();
    QStringList quick = next.value("quick").toStringList();
    hidden.removeAll(key);
    quick.removeAll(key);
    QStringList target = onDock ? regions[region].toStringList()
        : destination == QLatin1String("hidden") ? hidden : quick;
    const int index = beforeKey.isEmpty() ? target.size() : target.indexOf(beforeKey);
    if (index < 0) return;
    target.insert(index, key);
    if (onDock) regions[region] = target;
    else if (destination == QLatin1String("hidden")) hidden = target;
    else quick = target;
    next.insert("regions", regions);
    next.insert("hidden", hidden);
    next.insert("quick", quick);
    saveDockLayout(next);
}

void Backend::refreshKeyVisualizerSettings() {
    const QString path = dockConfigPath(QStringLiteral("key-visualizer"));
    const QString directory = QFileInfo(path).absolutePath();
    if (QDir().mkpath(directory) && !m_keyVisualizerWatcher.directories().contains(directory))
        m_keyVisualizerWatcher.addPath(directory);
    if (QFileInfo::exists(path) && !m_keyVisualizerWatcher.files().contains(path))
        m_keyVisualizerWatcher.addPath(path);
    QFile file(path);
    QJsonObject saved;
    if (file.open(QIODevice::ReadOnly))
        saved = QJsonDocument::fromJson(file.readAll()).object();
    const QVariantMap settings = validatedKeyVisualizerSettings(saved);
    if (settings == m_keyVisualizerSettings) return;
    m_keyVisualizerSettings = settings;
    emit keyVisualizerSettingsChanged();
}

void Backend::setKeyVisualizerSetting(const QString &key, const QVariant &value) {
    QJsonObject saved = QJsonObject::fromVariantMap(m_keyVisualizerSettings);
    saved.insert(key, QJsonValue::fromVariant(value));
    const QVariantMap settings = validatedKeyVisualizerSettings(saved);
    if (settings == m_keyVisualizerSettings) return;
    if (!writeDockConfig(QStringLiteral("key-visualizer"),
            QString::fromUtf8(QJsonDocument::fromVariant(settings).toJson(QJsonDocument::Compact))))
        return;
    m_keyVisualizerSettings = settings;
    emit keyVisualizerSettingsChanged();
}

void Backend::refreshDateTimeSettings() {
    const QString path = dockConfigPath(QStringLiteral("date-time"));
    const QString directory = QFileInfo(path).absolutePath();
    if (QDir().mkpath(directory) && !m_dateTimeWatcher.directories().contains(directory))
        m_dateTimeWatcher.addPath(directory);
    if (QFileInfo::exists(path) && !m_dateTimeWatcher.files().contains(path))
        m_dateTimeWatcher.addPath(path);
    QFile file(path);
    QJsonObject saved;
    if (file.open(QIODevice::ReadOnly))
        saved = QJsonDocument::fromJson(file.readAll()).object();
    const QVariantMap settings = validatedDateTimeSettings(saved);
    if (settings == m_dateTimeSettings) return;
    m_dateTimeSettings = settings;
    emit dateTimeSettingsChanged();
}

void Backend::setDateTimeSetting(const QString &key, const QVariant &value) {
    QJsonObject saved = QJsonObject::fromVariantMap(m_dateTimeSettings);
    saved.insert(key, QJsonValue::fromVariant(value));
    const QVariantMap settings = validatedDateTimeSettings(saved);
    if (settings == m_dateTimeSettings) return;
    if (!writeDockConfig(QStringLiteral("date-time"),
            QString::fromUtf8(QJsonDocument::fromVariant(settings).toJson(QJsonDocument::Compact))))
        return;
    m_dateTimeSettings = settings;
    emit dateTimeSettingsChanged();
}

void Backend::refreshShowDesktopEdgeSettings() {
    const QString path = dockConfigPath(QStringLiteral("show-desktop-edge"));
    const QString directory = QFileInfo(path).absolutePath();
    if (QDir().mkpath(directory) && !m_showDesktopEdgeWatcher.directories().contains(directory))
        m_showDesktopEdgeWatcher.addPath(directory);
    if (QFileInfo::exists(path) && !m_showDesktopEdgeWatcher.files().contains(path))
        m_showDesktopEdgeWatcher.addPath(path);

    QString fallbackPosition = QStringLiteral("left");
    QString fallbackAlignment = QStringLiteral("3");
    QFile screenshots(dockConfigPath(QStringLiteral("screenshots-edge")));
    if (screenshots.open(QIODevice::ReadOnly)) {
        const QJsonObject screenshotSettings = QJsonDocument::fromJson(
            screenshots.readAll()).object();
        const QString side = screenshotSettings.value(QStringLiteral("side")).toString();
        if (side == QLatin1String("left") || side == QLatin1String("right")
            || side == QLatin1String("top") || side == QLatin1String("bottom"))
            fallbackPosition = side;
        QString alignment = screenshotSettings.value(
            QStringLiteral("alignment")).toString();
        if (alignment == QLatin1String("top")) alignment = QStringLiteral("1");
        else if (alignment == QLatin1String("center")) alignment = QStringLiteral("3");
        else if (alignment == QLatin1String("bottom")) alignment = QStringLiteral("5");
        if (QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
                QStringLiteral("4"), QStringLiteral("5")}.contains(alignment))
            fallbackAlignment = alignment;
    }
    QFile file(path);
    QJsonObject saved;
    if (file.open(QIODevice::ReadOnly))
        saved = QJsonDocument::fromJson(file.readAll()).object();
    const QVariantMap settings = validatedShowDesktopEdgeSettings(
        saved, fallbackPosition, fallbackAlignment);
    if (settings == m_showDesktopEdgeSettings) return;
    m_showDesktopEdgeSettings = settings;
    emit showDesktopEdgeSettingsChanged();
}

void Backend::setShowDesktopEdgeSetting(const QString &key, const QVariant &value) {
    if (!QStringList{QStringLiteral("position"), QStringLiteral("width"),
            QStringLiteral("height"), QStringLiteral("alignment"),
            QStringLiteral("order")}.contains(key)) return;
    const QString text = value.toString();
    if (key == QLatin1String("position")) {
        if (!QStringList{QStringLiteral("left"), QStringLiteral("right"),
                QStringLiteral("top"), QStringLiteral("bottom")}.contains(text)) return;
    } else if (key == QLatin1String("width") || key == QLatin1String("height")) {
        if (!QStringList{QStringLiteral("sm"), QStringLiteral("md"),
                QStringLiteral("lg")}.contains(text)) return;
    } else if (key == QLatin1String("alignment")) {
        if (!QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
                QStringLiteral("4"), QStringLiteral("5")}.contains(text)) return;
    } else if (text != QLatin1String("screenshots-first")
        && text != QLatin1String("show-desktop-first")) return;
    QJsonObject saved = QJsonObject::fromVariantMap(m_showDesktopEdgeSettings);
    saved.insert(key, text);
    const QVariantMap settings = validatedShowDesktopEdgeSettings(saved,
        m_showDesktopEdgeSettings.value(QStringLiteral("position"),
            QStringLiteral("left")).toString(),
        m_showDesktopEdgeSettings.value(QStringLiteral("alignment"),
            QStringLiteral("center")).toString());
    if (settings == m_showDesktopEdgeSettings) return;
    if (!writeDockConfig(QStringLiteral("show-desktop-edge"),
            QString::fromUtf8(QJsonDocument::fromVariant(settings).toJson(QJsonDocument::Compact))))
        return;
    m_showDesktopEdgeSettings = settings;
    emit showDesktopEdgeSettingsChanged();
}

void Backend::moveEdgeHandle(const QString &key, const QString &alignment,
    const QString &beforeKey) {
    if ((key != QLatin1String("screenshots") && key != QLatin1String("show-desktop"))
        || !QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
            QStringLiteral("4"), QStringLiteral("5")}.contains(alignment)) return;

    const QString screenshotPath = dockConfigPath(QStringLiteral("screenshots-edge"));
    QFile screenshotFile(screenshotPath);
    QJsonObject screenshotSettings;
    if (screenshotFile.open(QIODevice::ReadOnly))
        screenshotSettings = QJsonDocument::fromJson(screenshotFile.readAll()).object();
    QString screenshotSide = screenshotSettings.value(QStringLiteral("side")).toString();
    if (!QStringList{QStringLiteral("left"), QStringLiteral("right"),
            QStringLiteral("top"), QStringLiteral("bottom")}.contains(screenshotSide))
        screenshotSide = QStringLiteral("left");
    QString screenshotAlignment = screenshotSettings.value(
        QStringLiteral("alignment")).toString();
    if (screenshotAlignment == QLatin1String("top")) screenshotAlignment = QStringLiteral("1");
    else if (screenshotAlignment == QLatin1String("center")) screenshotAlignment = QStringLiteral("3");
    else if (screenshotAlignment == QLatin1String("bottom")) screenshotAlignment = QStringLiteral("5");
    if (!QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
            QStringLiteral("4"), QStringLiteral("5")}.contains(screenshotAlignment))
        screenshotAlignment = QStringLiteral("3");

    QVariantMap settings = m_showDesktopEdgeSettings;
    if (key == QLatin1String("screenshots")) {
        screenshotAlignment = alignment;
        screenshotSettings.insert(QStringLiteral("side"), screenshotSide);
        screenshotSettings.insert(QStringLiteral("alignment"), screenshotAlignment);
        if (!writeDockConfig(QStringLiteral("screenshots-edge"), QString::fromUtf8(
                QJsonDocument(screenshotSettings).toJson(QJsonDocument::Compact))))
            return;
    } else {
        settings.insert(QStringLiteral("alignment"), alignment);
    }

    const QString showSide = settings.value(QStringLiteral("position")).toString();
    const QString showAlignment = settings.value(QStringLiteral("alignment")).toString();
    if (showSide == screenshotSide && showAlignment == screenshotAlignment) {
        const QString other = key == QLatin1String("screenshots")
            ? QStringLiteral("show-desktop") : QStringLiteral("screenshots");
        settings.insert(QStringLiteral("order"), beforeKey == other
            ? (key == QLatin1String("screenshots") ? QStringLiteral("screenshots-first")
                : QStringLiteral("show-desktop-first"))
            : (key == QLatin1String("screenshots") ? QStringLiteral("show-desktop-first")
                : QStringLiteral("screenshots-first")));
    }
    const QVariantMap validated = validatedShowDesktopEdgeSettings(QJsonObject::fromVariantMap(
        settings), showSide, showAlignment);
    if (!writeDockConfig(QStringLiteral("show-desktop-edge"), QString::fromUtf8(
            QJsonDocument::fromVariant(validated).toJson(QJsonDocument::Compact))))
        return;
    if (validated == m_showDesktopEdgeSettings) return;
    m_showDesktopEdgeSettings = validated;
    emit showDesktopEdgeSettingsChanged();
}

void Backend::refreshSettingsSectionRequest() {
    const QString path = dockConfigPath(QStringLiteral("settings-section-request"));
    const QString directory = QFileInfo(path).absolutePath();
    if (QDir().mkpath(directory)
        && !m_settingsSectionRequestWatcher.directories().contains(directory))
        m_settingsSectionRequestWatcher.addPath(directory);
    const QFileInfo info(path);
    if (info.exists() && !m_settingsSectionRequestWatcher.files().contains(path))
        m_settingsSectionRequestWatcher.addPath(path);

    QString request;
    const qint64 age = info.lastModified().msecsTo(QDateTime::currentDateTime());
    if (info.exists() && age >= 0 && age < 10000) {
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
            request = QString::fromUtf8(file.readAll()).trimmed();
    }
    if (request == m_settingsSectionRequest) return;
    m_settingsSectionRequest = request;
    emit settingsSectionRequestChanged();
}

QString Backend::formatDate(const QDateTime &dateTime) const {
    return formattedDate(dateTime, m_dateTimeSettings.value(QStringLiteral("dateFormat")).toString(),
        m_dateTimeSettings.value(QStringLiteral("dateLocale")).toString());
}

QString Backend::formatTime(const QDateTime &dateTime) const {
    return formattedTime(dateTime, m_dateTimeSettings.value(QStringLiteral("timeFormat")).toString(),
        m_dateTimeSettings.value(QStringLiteral("timeLocale")).toString(),
        m_dateTimeSettings.value(QStringLiteral("showSeconds")).toBool());
}

QString Backend::previewDate(const QString &format, const QString &locale) const {
    return formattedDate(QDateTime(QDate(2026, 10, 7), QTime(14, 5)), format, locale);
}

QString Backend::previewTime(const QString &format, const QString &locale,
    bool showSeconds) const {
    return formattedTime(QDateTime(QDate(2026, 10, 7), QTime(14, 5, 9)), format,
        locale, showSeconds);
}

void Backend::startKeyCapture() {
    if (m_keyCapture.state() != QProcess::NotRunning || m_keyCaptureRequested) return;
    m_keyCaptureRequested = true;
    startKeyCaptureHelper(false);
}

void Backend::startKeyCaptureHelper(bool useEvdev) {
    if (!m_keyCaptureRequested || m_keyCapture.state() != QProcess::NotRunning) return;
    const QDir bin(QCoreApplication::applicationDirPath());
    const QString script = bin.absoluteFilePath(QStringLiteral("../scripts/key-capture.js"));
    useEvdev = useEvdev || !QFileInfo::exists(script);
    QString program = QStringLiteral("gjs");
    QStringList arguments{QStringLiteral("-m"), script};
    if (useEvdev) {
        program = bin.absoluteFilePath(QStringLiteral("key-capture-evdev"));
        arguments.clear();
        if (!QFileInfo(program).isExecutable()) {
            m_keyCaptureRetry.start();
            return;
        }
    }
    m_keyCaptureUsingEvdev = useEvdev;
    m_keyCaptureBuffer.clear();
    m_keyCaptureWatchdog.start();
    m_keyCapture.start(program, arguments);
}

void Backend::keyCaptureHelperStopped() {
    m_keyCaptureWatchdog.stop();
    setKeyCaptureAvailable(false);
    if (!m_keyCaptureRequested) return;
    if (m_keyCaptureUsingEvdev)
        m_keyCaptureRetry.start();
    else
        startKeyCaptureHelper(true);
}

void Backend::setKeyCaptureAvailable(bool available) {
    if (m_keyCaptureAvailable == available) return;
    m_keyCaptureAvailable = available;
    emit keyCaptureAvailableChanged();
}

void Backend::stopKeyCapture() {
    m_keyCaptureRequested = false;
    m_keyCaptureRetry.stop();
    m_keyCaptureWatchdog.stop();
    setKeyCaptureAvailable(false);
    if (m_keyCapture.state() == QProcess::NotRunning) return;
    m_keyCapture.terminate();
    if (!m_keyCapture.waitForFinished(500)) {
        m_keyCapture.kill();
        m_keyCapture.waitForFinished(500);
    }
    m_keyCaptureBuffer.clear();
}

void Backend::grantKeyCaptureAccess() {
    if (m_keyCaptureAvailable || m_keyCaptureGrantPending) return;
    const QString script = QDir(QCoreApplication::applicationDirPath())
        .absoluteFilePath(QStringLiteral("../scripts/grant-key-capture"));
    if (!QFileInfo(script).isExecutable()) return;
    m_keyCaptureGrantPending = true;
    emit keyCaptureGrantPendingChanged();
    m_keyCaptureGrant.start(QStringLiteral("pkexec"), {script});
}

void Backend::readKeyCapture() {
    const QByteArray output = m_keyCapture.readAllStandardOutput();
    if (!m_keyCaptureRequested) return;
    m_keyCaptureBuffer.append(output);
    if (m_keyCaptureBuffer.size() > 65536) m_keyCaptureBuffer.clear();
    int end = m_keyCaptureBuffer.indexOf('\n');
    while (end >= 0) {
        const QJsonObject event = QJsonDocument::fromJson(
            m_keyCaptureBuffer.left(end)).object();
        m_keyCaptureBuffer.remove(0, end + 1);
        const QString type = event.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("ready")) {
            // Older helpers only send a readiness message.
            if (event.value(QStringLiteral("heartbeat")).toBool())
                m_keyCaptureWatchdog.start();
            else
                m_keyCaptureWatchdog.stop();
            setKeyCaptureAvailable(true);
        } else if (type == QLatin1String("heartbeat")) {
            if (m_keyCaptureAvailable && m_keyCaptureWatchdog.isActive())
                m_keyCaptureWatchdog.start();
        } else if (type == QLatin1String("press")) {
            emit globalKeyPressed(event.value(QStringLiteral("name")).toString(),
                event.value(QStringLiteral("text")).toString(),
                event.value(QStringLiteral("shift")).toBool(),
                event.value(QStringLiteral("ctrl")).toBool(),
                event.value(QStringLiteral("alt")).toBool(),
                event.value(QStringLiteral("super")).toBool());
        } else if (type == QLatin1String("release")) {
            emit globalKeyReleased(event.value(QStringLiteral("name")).toString());
        }
        end = m_keyCaptureBuffer.indexOf('\n');
    }
}

void Backend::openDockComponent(const QString &key) {
    static const QStringList panelNames = {
        QStringLiteral("bluetooth"),
        QStringLiteral("wifi"),
        QStringLiteral("clock"),
        QStringLiteral("weather"),
        QStringLiteral("system-status"),
        QStringLiteral("audio-spectrum"),
        QStringLiteral("radial-spectrum"),
        QStringLiteral("music"),
        QStringLiteral("sound"),
        QStringLiteral("brightness"),
        QStringLiteral("battery"),
        QStringLiteral("todo"),
        QStringLiteral("note"),
        QStringLiteral("calendar"),
        QStringLiteral("key-visualizer"),
    };
    if (!panelNames.contains(key)) return;

    const QString request = QUuid::createUuid().toString(QUuid::WithoutBraces)
        + QLatin1Char(':') + key;
    const bool requested = writeDockConfig(QStringLiteral("panel-request"), request);
    // Shell popups must not spawn a fallback panel window.
    if (key == QLatin1String("sound") || key == QLatin1String("brightness")
        || key == QLatin1String("battery")) return;
    QTimer::singleShot(requested ? 700 : 0, this, [key]() {
        if (!panelProcessRunning(key))
            QProcess::startDetached(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--panel"), key});
    });
}

void Backend::setDockUngroupWindows(bool enabled) {
    if (enabled == m_dockUngroupWindows) return;
    if (!writeDockConfig(QStringLiteral("dock-ungroup-windows"),
            enabled ? QStringLiteral("true") : QStringLiteral("false"))) return;
    m_dockUngroupWindows = enabled;
    emit dockSettingsChanged();
}

void Backend::setDockAutohide(bool enabled) {
    if (enabled == m_dockAutohide) return;
    if (!writeDockConfig(QStringLiteral("dock-autohide"),
            enabled ? QStringLiteral("true") : QStringLiteral("false"))) return;
    m_dockAutohide = enabled;
    emit dockSettingsChanged();
}

void Backend::setUseWallpaper(bool enabled) {
    if (enabled == m_useWallpaper) return;
    if (!writeDockConfig(QStringLiteral("use-wallpaper"), enabled ? QStringLiteral("true")
        : QStringLiteral("false"))) return;
    m_useWallpaper = enabled;
    emit dockSettingsChanged();
}

void Backend::setRadialSpectrumSize(int size) {
    size = std::clamp(size, radialSpectrumMinimumSize, 4096);
    if (size == m_radialSpectrumSize) return;
    if (!writeDockConfig(QStringLiteral("radial-spectrum-size"), QString::number(size))) return;
    m_radialSpectrumSize = size;
    emit radialSpectrumSizeChanged();
}

void Backend::setAudioSpectrumSize(int width, int height) {
    width = std::clamp(width, audioSpectrumMinimumWidth, 4096);
    height = std::clamp(height, audioSpectrumMinimumHeight, 4096);
    if (width == m_audioSpectrumWidth && height == m_audioSpectrumHeight) return;
    if (!writeDockConfig(QStringLiteral("audio-spectrum-size"),
            QStringLiteral("%1x%2").arg(width).arg(height))) return;
    m_audioSpectrumWidth = width;
    m_audioSpectrumHeight = height;
    emit audioSpectrumSizeChanged();
}

void Backend::setCardSize(const QString &key, int width, int height) {
    const bool clock = key == QLatin1String("clock");
    if (!clock && key != QLatin1String("weather")) return;
    QSize &current = clock ? m_clockSize : m_weatherSize;
    const QSize size = clampCardSize(QSize(width, height),
        clock ? clockMinimumSize : weatherMinimumSize);
    if (size == current) return;
    if (!writeDockConfig(key + QStringLiteral("-size"),
            QStringLiteral("%1x%2").arg(size.width()).arg(size.height()))) return;
    current = size;
    emit cardSizeChanged();
}

void Backend::setAudioSpectrumBarWidth(int width) {
    if (width < 1 || width > 5 || width == m_audioSpectrumBarWidth) return;
    if (!writeDockConfig(QStringLiteral("audio-spectrum-bar-width"), QString::number(width)))
        return;
    m_audioSpectrumBarWidth = width;
    emit audioSpectrumBarWidthChanged();
}

void Backend::setRadialSpectrumRayWidth(int width) {
    if (width < 1 || width > 5 || width == m_radialSpectrumRayWidth) return;
    if (!writeDockConfig(QStringLiteral("radial-spectrum-ray-width"), QString::number(width)))
        return;
    m_radialSpectrumRayWidth = width;
    emit radialSpectrumRayWidthChanged();
}

void Backend::setEdgeSpectrumEnabled(bool enabled) {
    if (enabled == m_edgeSpectrumEnabled) return;
    if (!writeDockConfig(QStringLiteral("edge-spectrum-enabled"),
        enabled ? QStringLiteral("true") : QStringLiteral("false"))) return;
    m_edgeSpectrumEnabled = enabled;
    emit edgeSpectrumSettingsChanged();
}

void Backend::setEdgeSpectrumPosition(const QString &position) {
    static const QStringList positions = {QStringLiteral("left"), QStringLiteral("right"),
        QStringLiteral("top"), QStringLiteral("bottom")};
    if (!positions.contains(position) || position == m_edgeSpectrumPosition) return;
    if (!writeDockConfig(QStringLiteral("edge-spectrum-position"), position)) return;
    m_edgeSpectrumPosition = position;
    emit edgeSpectrumSettingsChanged();
}

namespace {
const QStringList edgeSpectrumSizes = {QStringLiteral("sm"), QStringLiteral("md"),
    QStringLiteral("lg")};
const QStringList edgeSpectrumStyles = {QStringLiteral("bars"), QStringLiteral("wave"),
    QStringLiteral("blocks"), QStringLiteral("line"), QStringLiteral("fill"),
    QStringLiteral("dots")};
}

// Size, style and the switch are watched files so a running edge strip follows
// Settings live, and Settings follows the strip's window menu.
void Backend::refreshEdgeSpectrumLook() {
    const auto read = [this](const QString &name, const QStringList &allowed,
        const QString &fallback) {
        const QString path = dockConfigPath(name);
        const QString directory = QFileInfo(path).absolutePath();
        if (QDir().mkpath(directory) && !m_edgeSpectrumWatcher.directories().contains(directory))
            m_edgeSpectrumWatcher.addPath(directory);
        if (QFileInfo::exists(path) && !m_edgeSpectrumWatcher.files().contains(path))
            m_edgeSpectrumWatcher.addPath(path);
        QFile file(path);
        if (file.open(QIODevice::ReadOnly)) {
            const QString saved = QString::fromUtf8(file.readAll()).trimmed();
            if (allowed.contains(saved)) return saved;
        }
        return fallback;
    };
    const QString size = read(QStringLiteral("edge-spectrum-size"), edgeSpectrumSizes,
        QStringLiteral("lg"));
    const QString style = read(QStringLiteral("edge-spectrum-style"), edgeSpectrumStyles,
        QStringLiteral("bars"));
    // The dock turns the strip off when its window menu hides or closes it.
    const bool enabled = read(QStringLiteral("edge-spectrum-enabled"),
        {QStringLiteral("true"), QStringLiteral("false")}, QStringLiteral("false"))
        == QLatin1String("true");
    if (size == m_edgeSpectrumSize && style == m_edgeSpectrumStyle
        && enabled == m_edgeSpectrumEnabled) return;
    m_edgeSpectrumEnabled = enabled;
    m_edgeSpectrumSize = size;
    m_edgeSpectrumStyle = style;
    emit edgeSpectrumSettingsChanged();
}

void Backend::setEdgeSpectrumSize(const QString &size) {
    if (!edgeSpectrumSizes.contains(size) || size == m_edgeSpectrumSize) return;
    if (!writeDockConfig(QStringLiteral("edge-spectrum-size"), size)) return;
    m_edgeSpectrumSize = size;
    emit edgeSpectrumSettingsChanged();
}

void Backend::setEdgeSpectrumStyle(const QString &style) {
    if (!edgeSpectrumStyles.contains(style) || style == m_edgeSpectrumStyle) return;
    if (!writeDockConfig(QStringLiteral("edge-spectrum-style"), style)) return;
    m_edgeSpectrumStyle = style;
    emit edgeSpectrumSettingsChanged();
}

void Backend::loadTasks() {
    QFile file(dockConfigPath(QStringLiteral("tasks.json")));
    if (!file.open(QIODevice::ReadOnly))
        return;

    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isArray())
        return;

    QVariantList tasks;
    for (const QJsonValue &value : document.array()) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(QStringLiteral("id")).toString();
        const QString text = object.value(QStringLiteral("text")).toString().trimmed();
        if (id.isEmpty() || text.isEmpty())
            continue;

        QVariantMap task;
        task.insert(QStringLiteral("id"), id);
        task.insert(QStringLiteral("text"), text);
        task.insert(QStringLiteral("done"), object.value(QStringLiteral("done")).toBool());
        task.insert(QStringLiteral("createdAt"),
            object.value(QStringLiteral("createdAt")).toString());
        task.insert(QStringLiteral("doneAt"),
            object.value(QStringLiteral("doneAt")).toString());
        tasks.append(task);
    }
    m_tasks = tasks;
}

bool Backend::saveTasks() const {
    const QString path = dockConfigPath(QStringLiteral("tasks.json"));
    if (!QDir().mkpath(QFileInfo(path).absolutePath()))
        return false;

    QJsonArray array;
    for (const QVariant &entry : m_tasks) {
        const QVariantMap task = entry.toMap();
        QJsonObject object;
        object.insert(QStringLiteral("id"), task.value(QStringLiteral("id")).toString());
        object.insert(QStringLiteral("text"), task.value(QStringLiteral("text")).toString());
        object.insert(QStringLiteral("done"), task.value(QStringLiteral("done")).toBool());
        object.insert(QStringLiteral("createdAt"),
            task.value(QStringLiteral("createdAt")).toString());
        object.insert(QStringLiteral("doneAt"), task.value(QStringLiteral("doneAt")).toString());
        array.append(object);
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (file.write(QJsonDocument(array).toJson(QJsonDocument::Indented)) < 0)
        return false;
    return file.commit();
}

int Backend::taskIndex(const QString &id) const {
    for (int index = 0; index < m_tasks.size(); ++index) {
        if (m_tasks.at(index).toMap().value(QStringLiteral("id")).toString() == id)
            return index;
    }
    return -1;
}

void Backend::setTaskVimEnabled(bool enabled) {
    if (enabled == m_taskVimEnabled
        || !writeDockConfig(QStringLiteral("task-vim-enabled"),
            enabled ? QStringLiteral("true") : QStringLiteral("false"))) return;
    m_taskVimEnabled = enabled;
    emit taskVimEnabledChanged();
}

void Backend::setNoteVimEnabled(bool enabled) {
    if (enabled == m_noteVimEnabled
        || !writeDockConfig(QStringLiteral("note-vim-enabled"),
            enabled ? QStringLiteral("true") : QStringLiteral("false"))) return;
    m_noteVimEnabled = enabled;
    emit noteVimEnabledChanged();
}

void Backend::setNoteLastFile(const QString &path) {
    const QString local = localFilePath(path);
    if (local == m_noteLastFile
        || !writeDockConfig(QStringLiteral("note-last-file"), local)) return;
    m_noteLastFile = local;
    emit noteLastFileChanged();
}

void Backend::setNoteOpenFiles(const QStringList &paths) {
    QStringList files;
    for (const QString &path : paths) {
        const QString local = localFilePath(path);
        if (!local.isEmpty() && !files.contains(local)) files.append(local);
    }
    if (files == m_noteOpenFiles
        || !writeDockConfig(QStringLiteral("note-open-files"), files.join(QLatin1Char('\n')))) return;
    m_noteOpenFiles = files;
    emit noteOpenFilesChanged();
}

void Backend::copyText(const QString &text) const {
    if (QClipboard *clipboard = QGuiApplication::clipboard()) clipboard->setText(text);
}

QString Backend::clipboardText() const {
    const QClipboard *clipboard = QGuiApplication::clipboard();
    return clipboard ? clipboard->text() : QString();
}

QString Backend::localFilePath(const QString &pathOrUrl) const {
    const QString trimmed = pathOrUrl.trimmed();
    if (trimmed.isEmpty()) return {};
    const QUrl url(trimmed);
    if (url.isLocalFile()) return url.toLocalFile();
    if (trimmed.startsWith(QLatin1String("~/")))
        return QDir::home().absoluteFilePath(trimmed.mid(2));
    return QFileInfo(trimmed).absoluteFilePath();
}

QVariantMap Backend::readTextFile(const QString &path) const {
    const QString local = localFilePath(path);
    QFile file(local);
    if (local.isEmpty() || !file.open(QIODevice::ReadOnly))
        return {{"ok", false}, {"path", local},
            {"error", local.isEmpty() ? QStringLiteral("No file selected") : file.errorString()}};
    // Notes are small text files; refuse anything that would stall the UI.
    if (file.size() > 8 * 1024 * 1024)
        return {{"ok", false}, {"path", local}, {"error", QStringLiteral("File is larger than 8 MB")}};
    return {{"ok", true}, {"path", local}, {"text", QString::fromUtf8(file.readAll())}};
}

QString Backend::writeTextFile(const QString &path, const QString &text) const {
    const QString local = localFilePath(path);
    if (local.isEmpty()) return QStringLiteral("No file selected");
    QSaveFile file(local);
    if (!file.open(QIODevice::WriteOnly)) return file.errorString();
    const QByteArray data = text.toUtf8();
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return file.errorString();
    }
    return file.commit() ? QString() : file.errorString();
}

// Renames a note file within its folder; newName is a bare file name.
QVariantMap Backend::renameTextFile(const QString &path, const QString &newName) const {
    const QString local = localFilePath(path);
    const QString name = newName.trimmed();
    auto fail = [&](const QString &error) {
        return QVariantMap{{"ok", false}, {"path", local}, {"error", error}};
    };
    if (local.isEmpty()) return fail(QStringLiteral("No file selected"));
    if (name.isEmpty()) return fail(QStringLiteral("Name is empty"));
    if (name.contains(QLatin1Char('/')) || name == QStringLiteral(".") || name == QStringLiteral(".."))
        return fail(QStringLiteral("Invalid name"));
    const QFileInfo info(local);
    const QString target = info.dir().filePath(name);
    if (target == local) return {{"ok", true}, {"path", local}};
    if (QFileInfo::exists(target)) return fail(name + QStringLiteral(" already exists"));
    QFile file(local);
    if (!file.rename(target)) return fail(file.errorString());
    return {{"ok", true}, {"path", target}};
}

namespace {
const QString portalService = QStringLiteral("org.freedesktop.portal.Desktop");
const QString portalRequestInterface = QStringLiteral("org.freedesktop.portal.Request");
const char *noteFileResponseSlot = SLOT(handleNoteFileResponse(uint,QVariantMap,QDBusMessage));

NotePortalFilter notePortalFilter(const QString &name, const QStringList &patterns) {
    NotePortalFilter filter{name, {}};
    for (const QString &pattern : patterns) filter.rules.append({0, pattern});
    return filter;
}
}

void Backend::chooseNoteFile(const QString &mode, const QString &currentPath) {
    static const bool registered = [] {
        qDBusRegisterMetaType<NotePortalFilterRule>();
        qDBusRegisterMetaType<QList<NotePortalFilterRule>>();
        qDBusRegisterMetaType<NotePortalFilter>();
        qDBusRegisterMetaType<QList<NotePortalFilter>>();
        return true;
    }();
    Q_UNUSED(registered)

    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit noteFileChosen(mode, QString(), QStringLiteral("No session bus"));
        return;
    }
    const bool save = mode == QLatin1String("save");
    const QString local = localFilePath(currentPath);
    const QString folder = local.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
        : QFileInfo(local).absolutePath();

    const NotePortalFilter markdown = notePortalFilter(QStringLiteral("Markdown"),
        {QStringLiteral("*.md"), QStringLiteral("*.markdown")});
    const NotePortalFilter text = notePortalFilter(QStringLiteral("Text"), {QStringLiteral("*.txt")});
    const NotePortalFilter both = notePortalFilter(QStringLiteral("Text and Markdown"),
        {QStringLiteral("*.txt"), QStringLiteral("*.md"), QStringLiteral("*.markdown")});
    const NotePortalFilter all = notePortalFilter(QStringLiteral("All files"), {QStringLiteral("*")});
    const bool isText = local.endsWith(QLatin1String(".txt"), Qt::CaseInsensitive);

    // Subscribe before calling: the portal may answer before the call returns.
    const QString token = QStringLiteral("zhyprbola_note_")
        + QUuid::createUuid().toString(QUuid::Id128);
    const QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString requestPath = QStringLiteral("/org/freedesktop/portal/desktop/request/")
        + sender + QLatin1Char('/') + token;
    bus.connect(portalService, requestPath, portalRequestInterface, QStringLiteral("Response"),
        this, noteFileResponseSlot);
    m_noteFileRequests.insert(requestPath, mode);

    QVariantMap options{
        {QStringLiteral("handle_token"), token},
        {QStringLiteral("modal"), true},
        {QStringLiteral("current_folder"), QVariant(folder.toUtf8() + '\0')},
    };
    if (save) {
        options.insert(QStringLiteral("filters"), QVariant::fromValue(QList<NotePortalFilter>{markdown, text}));
        options.insert(QStringLiteral("current_filter"), QVariant::fromValue(isText ? text : markdown));
        options.insert(QStringLiteral("current_name"), local.isEmpty()
            ? QStringLiteral("Untitled.md") : QFileInfo(local).fileName());
    } else {
        options.insert(QStringLiteral("filters"), QVariant::fromValue(QList<NotePortalFilter>{both, text, markdown, all}));
        options.insert(QStringLiteral("current_filter"), QVariant::fromValue(both));
    }

    QDBusMessage call = QDBusMessage::createMethodCall(portalService,
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.FileChooser"),
        save ? QStringLiteral("SaveFile") : QStringLiteral("OpenFile"));
    call << QString() << (save ? QStringLiteral("Save note") : QStringLiteral("Open note")) << options;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, mode, requestPath](QDBusPendingCallWatcher *finished) {
            finished->deleteLater();
            auto bus = QDBusConnection::sessionBus();
            const QDBusPendingReply<QDBusObjectPath> reply = *finished;
            if (reply.isError()) {
                bus.disconnect(portalService, requestPath, portalRequestInterface,
                    QStringLiteral("Response"), this, noteFileResponseSlot);
                m_noteFileRequests.remove(requestPath);
                emit noteFileChosen(mode, QString(), reply.error().message());
                return;
            }
            // Old portals ignore handle_token and pick their own request path.
            const QString actual = reply.value().path();
            if (actual != requestPath && m_noteFileRequests.contains(requestPath)) {
                bus.disconnect(portalService, requestPath, portalRequestInterface,
                    QStringLiteral("Response"), this, noteFileResponseSlot);
                m_noteFileRequests.remove(requestPath);
                bus.connect(portalService, actual, portalRequestInterface,
                    QStringLiteral("Response"), this, noteFileResponseSlot);
                m_noteFileRequests.insert(actual, mode);
            }
        });
}

void Backend::handleNoteFileResponse(uint response, const QVariantMap &results,
    const QDBusMessage &message) {
    const QString requestPath = message.path();
    if (!m_noteFileRequests.contains(requestPath)) return;
    const QString mode = m_noteFileRequests.take(requestPath);
    QDBusConnection::sessionBus().disconnect(portalService, requestPath, portalRequestInterface,
        QStringLiteral("Response"), this, noteFileResponseSlot);

    QString path;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (response == 0 && !uris.isEmpty()) path = QUrl(uris.first()).toLocalFile();
    // GNOME's chooser does not add an extension; use the selected filter's.
    if (mode == QLatin1String("save") && !path.isEmpty() && QFileInfo(path).suffix().isEmpty()) {
        NotePortalFilter filter;
        const QVariant current = results.value(QStringLiteral("current_filter"));
        if (current.canConvert<QDBusArgument>()) current.value<QDBusArgument>() >> filter;
        path += filter.name == QLatin1String("Text") ? QStringLiteral(".txt") : QStringLiteral(".md");
    }
    emit noteFileChosen(mode, path, QString());
}

bool Backend::isWordCharacter(const QString &text) const {
    if (text.isEmpty()) return false;
    const char32_t character = text.toUcs4().first();
    return character == U'_' || QChar::isLetterOrNumber(character) || QChar::isMark(character);
}

void Backend::addTask(const QString &text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;

    QVariantMap task;
    task.insert(QStringLiteral("id"), QStringLiteral("%1-%2")
        .arg(QDateTime::currentMSecsSinceEpoch())
        .arg(QUuid::createUuid().toString(QUuid::Id128).left(8)));
    task.insert(QStringLiteral("text"), trimmed);
    task.insert(QStringLiteral("done"), false);
    task.insert(QStringLiteral("createdAt"), timestamp());
    task.insert(QStringLiteral("doneAt"), QString());

    recordTaskChange(task.value(QStringLiteral("id")).toString());
    QVariantList next = m_tasks;
    next.append(task);
    m_tasks = next;
    if (saveTasks())
        emit tasksChanged();
}

void Backend::toggleTask(const QString &id) {
    const int index = taskIndex(id);
    if (index < 0)
        return;

    recordTaskChange(id);
    QVariantMap task = m_tasks.at(index).toMap();
    const bool done = !task.value(QStringLiteral("done")).toBool();
    task.insert(QStringLiteral("done"), done);
    task.insert(QStringLiteral("doneAt"), done ? timestamp() : QString());
    m_tasks[index] = task;
    if (saveTasks())
        emit tasksChanged();
}

void Backend::renameTask(const QString &id, const QString &text) {
    const int index = taskIndex(id);
    const QString trimmed = text.trimmed();
    if (index < 0 || trimmed.isEmpty())
        return;

    QVariantMap task = m_tasks.at(index).toMap();
    if (task.value(QStringLiteral("text")).toString() == trimmed)
        return;
    recordTaskChange(id);
    task.insert(QStringLiteral("text"), trimmed);
    m_tasks[index] = task;
    if (saveTasks())
        emit tasksChanged();
}

void Backend::moveTask(const QString &id, int targetIndex) {
    const int from = taskIndex(id);
    if (from < 0 || m_tasks.size() < 2)
        return;

    targetIndex = qBound(0, targetIndex, m_tasks.size());
    if (from == targetIndex || from + 1 == targetIndex)
        return;

    recordTaskChange(id);
    const QVariant task = m_tasks.takeAt(from);
    if (from < targetIndex)
        --targetIndex;
    m_tasks.insert(targetIndex, task);
    if (saveTasks())
        emit tasksChanged();
}

void Backend::deleteTask(const QString &id) {
    const int index = taskIndex(id);
    if (index < 0)
        return;

    recordTaskChange(id);
    m_tasks.removeAt(index);
    if (saveTasks())
        emit tasksChanged();
}

void Backend::recordTaskChange(const QString &id) {
    m_taskUndo.append({m_tasks, id});
    if (m_taskUndo.size() > 200)
        m_taskUndo.removeFirst();
    m_taskRedo.clear();
}

QString Backend::restoreTaskHistory(bool undo) {
    QList<TaskHistoryStep> &from = undo ? m_taskUndo : m_taskRedo;
    QList<TaskHistoryStep> &to = undo ? m_taskRedo : m_taskUndo;
    if (from.isEmpty())
        return QString();

    const TaskHistoryStep step = from.takeLast();
    to.append({m_tasks, step.taskId});
    m_tasks = step.tasks;
    if (saveTasks())
        emit tasksChanged();
    return step.taskId;
}

QString Backend::undoTask() { return restoreTaskHistory(true); }

QString Backend::redoTask() { return restoreTaskHistory(false); }

Backend::~Backend() {
    m_panelActive = false;
    for (QProcess *process : std::as_const(m_queries)) {
        process->disconnect(this);
        process->kill();
    }
    for (QProcess *process : std::as_const(m_queries)) process->waitForFinished(100);
    stopKeyCapture();
    if (m_keyCaptureGrant.state() != QProcess::NotRunning) {
        m_keyCaptureGrant.terminate();
        if (!m_keyCaptureGrant.waitForFinished(500)) {
            m_keyCaptureGrant.kill();
            m_keyCaptureGrant.waitForFinished(500);
        }
    }
    if (m_cava.state() != QProcess::NotRunning) {
        m_cava.terminate();
        if (!m_cava.waitForFinished(500)) {
            m_cava.kill();
            m_cava.waitForFinished(500);
        }
    }
}

void Backend::readSpectrum() {
    m_cavaBuffer.append(m_cava.readAllStandardOutput());
    if (m_cavaBuffer.size() > 65536) m_cavaBuffer.clear();
    int end = m_cavaBuffer.indexOf('\n');
    while (end >= 0) {
        const QByteArray frame = m_cavaBuffer.left(end).trimmed();
        m_cavaBuffer.remove(0, end + 1);
        QVariantList levels;
        for (const QByteArray &entry : frame.split(';')) {
            if (entry.isEmpty()) continue;
            bool valid = false;
            const double value = entry.toDouble(&valid);
            if (valid) levels.append(qBound(0.0, value / 100.0, 1.0));
        }
        if (!levels.isEmpty()) {
            m_spectrum = levels;
            emit spectrumChanged();
        }
        end = m_cavaBuffer.indexOf('\n');
    }
}

void Backend::refreshSystem() {
    if (m_pollSystem) {
        QFile stat(QStringLiteral("/proc/stat"));
        if (stat.open(QIODevice::ReadOnly)) {
            const QList<QByteArray> fields = stat.readLine().simplified().split(' ');
            if (fields.size() >= 5 && fields.first() == "cpu") {
                quint64 total = 0;
                for (int i = 1; i < fields.size(); ++i) total += fields.at(i).toULongLong();
                const quint64 idle = fields.at(4).toULongLong()
                    + (fields.size() > 5 ? fields.at(5).toULongLong() : 0);
                if (m_previousTotal && total > m_previousTotal) {
                    const double busy = 1.0 - double(idle - m_previousIdle) / double(total - m_previousTotal);
                    m_cpuPercent = qBound(0, qRound(busy * 100), 100);
                }
                m_previousTotal = total;
                m_previousIdle = idle;
            }
        }

        QFile memory(QStringLiteral("/proc/meminfo"));
        if (memory.open(QIODevice::ReadOnly)) {
            quint64 totalKiB = 0;
            quint64 availableKiB = 0;
            for (const QByteArray &line : memory.readAll().split('\n')) {
                if (line.startsWith("MemTotal:")) totalKiB = line.mid(9).trimmed().split(' ').first().toULongLong();
                if (line.startsWith("MemAvailable:")) availableKiB = line.mid(13).trimmed().split(' ').first().toULongLong();
            }
            if (totalKiB) {
                const quint64 used = totalKiB - qMin(totalKiB, availableKiB);
                m_ramPercent = qRound(double(used) * 100 / double(totalKiB));
                m_ramDetail = formatGiB(used * 1024) + QStringLiteral("/")
                    + formatGiB(totalKiB * 1024) + QStringLiteral("GB");
            }
        }

        const QStorageInfo disk = QStorageInfo::root();
        if (disk.isValid() && disk.bytesTotal() > 0) {
            const quint64 total = disk.bytesTotal();
            const quint64 used = total - disk.bytesAvailable();
            m_diskPercent = qRound(double(used) * 100 / double(total));
            m_diskDetail = formatGiB(used) + QStringLiteral("/")
                + formatGiB(total) + QStringLiteral("GB");
        }

        m_batteryAvailable = false;
        const QDir power(QStringLiteral("/sys/class/power_supply"));
        for (const QString &device : power.entryList({QStringLiteral("BAT*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
            QFile capacity(power.filePath(device + QStringLiteral("/capacity")));
            if (capacity.open(QIODevice::ReadOnly)) {
                bool valid = false;
                const int percent = capacity.readAll().trimmed().toInt(&valid);
                if (valid) {
                    m_batteryAvailable = true;
                    m_batteryPercent = qBound(0, percent, 100);
                    break;
                }
            }
        }
    }
    if (m_pollWifi) refreshWifiStatus();
    if (m_pollBluetooth) refreshBluetoothDevices();
    emit systemChanged();
}

void Backend::refreshWifiStatus(Completion completed) {
    if (m_wifiStatusRefreshing) {
        if (completed) QTimer::singleShot(25, this, [this, completed]() { refreshWifiStatus(completed); });
        return;
    }
    m_wifiStatusRefreshing = true;
    query(QStringLiteral("nmcli"), {QStringLiteral("-t"), QStringLiteral("radio"), QStringLiteral("wifi")},
        [this, completed](QueryResult radio) {
        query(QStringLiteral("nmcli"), {QStringLiteral("-t"), QStringLiteral("-f"),
            QStringLiteral("TYPE,STATE,CONNECTION"), QStringLiteral("dev"), QStringLiteral("status")},
            [this, completed, radio](QueryResult devices) {
            // Preserve the last usable snapshot if a daemon temporarily fails.
            if (radio.success) {
                m_wifiEnabled = radio.output.trimmed() == "enabled";
                if (devices.success) {
                    m_wifiConnected = false;
                    m_wifiSignalStrength = 0;
                    m_wifiSsid = m_wifiEnabled ? QStringLiteral("Wi-Fi disconnected") : QStringLiteral("Wi-Fi off");
                    m_wifiStatusText = m_wifiEnabled ? QStringLiteral("Disconnected") : QStringLiteral("Radio disabled");
                    for (const QByteArray &row : devices.output.split('\n')) {
                        const auto fields = row.split(':');
                        if (fields.size() < 3 || fields.first() != "wifi") continue;
                        const QString state = QString::fromUtf8(fields.at(1)).trimmed();
                        const QString connection = QString::fromUtf8(fields.mid(2).join(":")).trimmed();
                        m_wifiConnected = m_wifiEnabled && state.startsWith(QStringLiteral("connected"));
                        if (m_wifiConnected && !connection.isEmpty()) m_wifiSsid = connection;
                        m_wifiSignalStrength = m_wifiConnected ? wifiSignalFromProc() : 0;
                        m_wifiStatusText = m_wifiConnected ? QStringLiteral("%1% signal").arg(m_wifiSignalStrength)
                            : m_wifiEnabled ? state : QStringLiteral("Radio disabled");
                        break;
                    }
                }
                if (!m_wifiEnabled) {
                    m_wifiConnected = false;
                    m_wifiSignalStrength = 0;
                    m_wifiSsid = QStringLiteral("Wi-Fi off");
                    m_wifiStatusText = QStringLiteral("Radio disabled");
                }
                emit systemChanged();
            }
            m_wifiStatusRefreshing = false;
            if (completed) completed();
        }, 500);
    }, 500);
}

void Backend::refreshWeather() {
    if (m_weatherRefreshing || !m_panelActive) return;
    m_weatherRefreshing = true;
    QUrl url(QStringLiteral("https://api.open-meteo.com/v1/forecast"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("latitude"), qEnvironmentVariable("ZHYPRBOLA_LATITUDE", "13.7563"));
    query.addQueryItem(QStringLiteral("longitude"), qEnvironmentVariable("ZHYPRBOLA_LONGITUDE", "100.5018"));
    query.addQueryItem(QStringLiteral("current"), QStringLiteral("temperature_2m,weather_code"));
    query.addQueryItem(QStringLiteral("daily"), QStringLiteral("temperature_2m_max,temperature_2m_min"));
    query.addQueryItem(QStringLiteral("timezone"), QStringLiteral("auto"));
    query.addQueryItem(QStringLiteral("forecast_days"), QStringLiteral("1"));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setTransferTimeout(10000);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        m_weatherRefreshing = false;
        const QJsonDocument json = QJsonDocument::fromJson(reply->readAll());
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError || !json.isObject()) {
            if (!m_weatherAvailable) {
                m_condition = QStringLiteral("Weather unavailable");
                emit weatherChanged();
            }
            return;
        }
        const QJsonObject root = json.object();
        const QJsonObject current = root.value(QStringLiteral("current")).toObject();
        const QJsonObject daily = root.value(QStringLiteral("daily")).toObject();
        const QJsonArray highs = daily.value(QStringLiteral("temperature_2m_max")).toArray();
        const QJsonArray lows = daily.value(QStringLiteral("temperature_2m_min")).toArray();
        if (!current.value(QStringLiteral("temperature_2m")).isDouble() || highs.isEmpty() || lows.isEmpty())
            return;
        m_temperature = qRound(current.value(QStringLiteral("temperature_2m")).toDouble());
        m_high = qRound(highs.first().toDouble());
        m_low = qRound(lows.first().toDouble());
        m_condition = weatherDescription(current.value(QStringLiteral("weather_code")).toInt());
        m_weatherAvailable = true;
        emit weatherChanged();
    });
}

bool Backend::playerctlAvailable() const {
    return !QStandardPaths::findExecutable(QStringLiteral("playerctl")).isEmpty();
}

void Backend::refreshMusic() {
    if (m_musicRefreshing || !m_panelActive) return;
    m_musicRefreshing = true;
    if (!playerctlAvailable()) { refreshMpris(); return; }
    query(QStringLiteral("playerctl"), {QStringLiteral("-l")}, [this](QueryResult result) {
        const QStringList players = QString::fromUtf8(result.output).trimmed().split('\n', Qt::SkipEmptyParts);
        if (!result.success || players.isEmpty()) refreshMpris();
        else refreshPlayerctl(players);
    }, 700);
}

void Backend::refreshPlayerctl(const QStringList &players, int index) {
    if (index >= players.size()) { refreshPlayerctlMetadata(players.first()); return; }
    const QString player = players.at(index);
    query(QStringLiteral("playerctl"), {QStringLiteral("-p"), player, QStringLiteral("status")},
        [this, players, index, player](QueryResult result) {
        if (result.success && result.output.trimmed() == "Playing") refreshPlayerctlMetadata(player);
        else refreshPlayerctl(players, index + 1);
    }, 700);
}

void Backend::refreshPlayerctlMetadata(const QString &player) {
    query(QStringLiteral("playerctl"), {QStringLiteral("-p"), player, QStringLiteral("metadata"),
        QStringLiteral("--format"), QStringLiteral("{{title}}\x1f{{artist}}\x1f{{mpris:length}}")},
        [this, player](QueryResult metadata) {
        if (!metadata.success) { m_musicRefreshing = false; return; }
        query(QStringLiteral("playerctl"), {QStringLiteral("-p"), player, QStringLiteral("position")},
            [this, player, metadata](QueryResult position) {
            query(QStringLiteral("playerctl"), {QStringLiteral("-p"), player, QStringLiteral("status")},
                [this, player, metadata, position](QueryResult status) {
                if (position.success && status.success) {
                    m_player = player;
                    m_playerUsesDbus = false;
                    m_trackId.clear();
                    const auto fields = QString::fromUtf8(metadata.output).trimmed().split(QChar(0x1f));
                    m_songTitle = fields.value(0).isEmpty() ? QStringLiteral("Unknown track") : fields.value(0);
                    m_artist = fields.value(1).isEmpty() ? player.section('.', 0, 0) : fields.value(1);
                    m_durationMs = qMax<qint64>(0, fields.value(2).toLongLong() / 1000);
                    m_positionMs = qMax<qint64>(0, qRound64(QString::fromUtf8(position.output).trimmed().toDouble() * 1000));
                    m_playing = status.output.trimmed() == "Playing";
                    emit musicChanged();
                }
                m_musicRefreshing = false;
            }, 700);
        }, 700);
    }, 700);
}

void Backend::refreshMpris() {
    const auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"), QStringLiteral("org.freedesktop.DBus"), QStringLiteral("ListNames"));
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 1000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this, [this, pending]() {
        const QDBusPendingReply<QStringList> reply = *pending;
        pending->deleteLater();
        if (reply.isError()) { m_musicRefreshing = false; return; }
        QStringList players;
        for (const QString &name : reply.value())
            if (name.startsWith(QLatin1String("org.mpris.MediaPlayer2."))) players.append(name);
        refreshMprisPlayer(players, 0);
    });
}

void Backend::refreshMprisPlayer(const QStringList &players, int index, const QString &fallback,
    const QVariantMap &fallbackProperties) {
    if (index >= players.size()) { applyMpris(fallback, fallbackProperties); return; }
    const QString player = players.at(index);
    auto message = QDBusMessage::createMethodCall(player, QStringLiteral("/org/mpris/MediaPlayer2"),
        QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
    message << QStringLiteral("org.mpris.MediaPlayer2.Player");
    auto *pending = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 1000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
        [this, pending, players, index, player, fallback, fallbackProperties]() {
        const QDBusPendingReply<QVariantMap> reply = *pending;
        pending->deleteLater();
        if (reply.isError()) {
            refreshMprisPlayer(players, index + 1, fallback, fallbackProperties);
        } else if (reply.value().value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing")) {
            applyMpris(player, reply.value());
        } else {
            refreshMprisPlayer(players, index + 1, fallback.isEmpty() ? player : fallback,
                fallback.isEmpty() ? reply.value() : fallbackProperties);
        }
    });
}

void Backend::applyMpris(const QString &player, const QVariantMap &properties) {
    m_player = player;
    m_playerUsesDbus = !player.isEmpty();
    if (player.isEmpty()) {
        m_songTitle = QStringLiteral("No music playing");
        m_artist = QStringLiteral("Open a music app");
        m_trackId.clear();
        m_positionMs = 0;
        m_durationMs = 0;
        m_playing = false;
    } else {
        const QVariantMap metadata = qdbus_cast<QVariantMap>(properties.value(QStringLiteral("Metadata")));
        const QStringList artists = metadata.value(QStringLiteral("xesam:artist")).toStringList();
        m_songTitle = metadata.value(QStringLiteral("xesam:title")).toString();
        if (m_songTitle.isEmpty()) m_songTitle = QStringLiteral("Unknown track");
        m_artist = artists.isEmpty() ? player.section('.', -1) : artists.join(QStringLiteral(", "));
        m_durationMs = qMax<qint64>(0, metadata.value(QStringLiteral("mpris:length")).toLongLong() / 1000);
        m_trackId = metadata.value(QStringLiteral("mpris:trackid")).value<QDBusObjectPath>().path();
        m_positionMs = qMax<qint64>(0, properties.value(QStringLiteral("Position")).toLongLong() / 1000);
        m_playing = properties.value(QStringLiteral("PlaybackStatus")).toString() == QLatin1String("Playing");
    }
    m_musicRefreshing = false;
    emit musicChanged();
}

void Backend::playerCommand(const QStringList &args) {
    if (m_player.isEmpty()) return;
    if (m_playerUsesDbus) {
        const QString command = args.value(0);
        QString method;
        QVariantList arguments;
        if (command == QLatin1String("play-pause")) method = QStringLiteral("PlayPause");
        else if (command == QLatin1String("next")) method = QStringLiteral("Next");
        else if (command == QLatin1String("previous")) method = QStringLiteral("Previous");
        else if (command == QLatin1String("position") && !m_trackId.isEmpty()) {
            method = QStringLiteral("SetPosition");
            arguments << QVariant::fromValue(QDBusObjectPath(m_trackId))
                << QVariant::fromValue(qlonglong(qMax(0, args.value(1).toInt()) * qint64(1000000)));
        } else return;
        auto message = QDBusMessage::createMethodCall(m_player, QStringLiteral("/org/mpris/MediaPlayer2"),
            QStringLiteral("org.mpris.MediaPlayer2.Player"), method);
        message.setArguments(arguments);
        QDBusConnection::sessionBus().asyncCall(message);
        QTimer::singleShot(350, this, &Backend::refreshMusic);
        return;
    }

    QStringList command = {QStringLiteral("-p"), m_player};
    command.append(args);
    QProcess::startDetached(QStringLiteral("playerctl"), command);
    QTimer::singleShot(350, this, &Backend::refreshMusic);
}

void Backend::togglePlayback() { playerCommand({QStringLiteral("play-pause")}); }
void Backend::nextTrack() { playerCommand({QStringLiteral("next")}); }
void Backend::previousTrack() { playerCommand({QStringLiteral("previous")}); }
void Backend::seek(int seconds) { playerCommand({QStringLiteral("position"), QString::number(qMax(0, seconds))}); }

bool Backend::appAvailable(const QString &name) const {
    const QStringList command = commandForApp(name);
    return !command.isEmpty() && !QStandardPaths::findExecutable(command.first()).isEmpty();
}

void Backend::launchApp(const QString &name) {
    const QStringList command = commandForApp(name);
    if (command.isEmpty() || !appAvailable(name)) return;
    QProcess::startDetached(command.first(), command.mid(1));
}

void Backend::setConnectionAction(const QString &radio, const QString &action, bool busy,
    const QString &message, bool success) {
    m_connectionActions.insert(radio, QVariantMap{{QStringLiteral("action"), action},
        {QStringLiteral("busy"), busy}, {QStringLiteral("message"), message},
        {QStringLiteral("success"), success}});
    emit connectionActionsChanged();
}

void Backend::runConnectionCommand(const QString &radio, const QString &action,
    const QString &program, const QStringList &arguments, int expectedPower) {
    if (m_connectionActions.value(radio).toMap().value(QStringLiteral("busy")).toBool()) return;
    const QString pending = action == QLatin1String("scan") ? QStringLiteral("Scanning…")
        : expectedPower == 1 ? QStringLiteral("Turning on…") : QStringLiteral("Turning off…");
    setConnectionAction(radio, action, true, pending);
    auto *process = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    process->setProcessEnvironment(environment);
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process]() {
        process->setProperty("timedOut", true);
        process->kill();
    });
    // bluetoothctl only powers the adapter down. BlueZ AutoEnable powers it
    // up again whenever the adapter reappears: on resume, at boot, or when a
    // USB dongle resets right after power-off. A soft block, as GNOME's own
    // switch uses, keeps it off; rfkill applies it to adapters that reappear
    // and systemd-rfkill restores it at boot.
    const bool blockAfter = radio == QLatin1String("bluetooth") && expectedPower == 0
        && !QStandardPaths::findExecutable(QStringLiteral("rfkill")).isEmpty();
    const auto finish = [this, process, timeout, radio, action, expectedPower, blockAfter](bool success) {
        if (process->property("actionFinished").toBool()) return;
        process->setProperty("actionFinished", true);
        timeout->stop();
        const QString output = QString::fromUtf8(process->readAllStandardError()) +
            QString::fromUtf8(process->readAllStandardOutput());
        const bool timedOut = process->property("timedOut").toBool();
        const bool bluezFailed = radio == QLatin1String("bluetooth") && output.contains(QRegularExpression(
            QStringLiteral("Failed|No default controller|not available|NotReady|NotAuthorized"),
            QRegularExpression::CaseInsensitiveOption));
        success = success && !timedOut && !bluezFailed;
        const auto report = [this, process, radio, action, expectedPower, success, output, timedOut]() {
            // Wake the Shell dock as soon as the power command exits. Its own
            // status query is authoritative and does not need to wait while this
            // panel rebuilds device details.
            if (expectedPower >= 0)
                writeDockConfig(QStringLiteral("connection-refresh"), timestamp());
            refreshRadio(radio, [this, process, radio, action, expectedPower, success, output, timedOut]() mutable {
                if (expectedPower >= 0) {
                    const bool powered = radio == QLatin1String("wifi") ? m_wifiEnabled : m_bluetoothEnabled;
                    // The observed radio state is authoritative. In particular,
                    // rfkill can finish enabling Bluetooth while bluetoothctl briefly
                    // reports Busy as the controller reinitializes.
                    success = powered == (expectedPower == 1);
                }
                if (success && action == QLatin1String("scan")) {
                    process->deleteLater();
                    finishConnectionScan(radio);
                    return;
                }
                QString message;
                if (success) {
                    message = action == QLatin1String("scan")
                        ? QStringLiteral("Scan complete · %1 %2").arg(radio == QLatin1String("wifi")
                            ? m_wifiNetworks.size() : m_bluetoothDevices.size())
                            .arg(radio == QLatin1String("wifi") ? QStringLiteral("networks") : QStringLiteral("devices"))
                        : expectedPower == 1 ? QStringLiteral("Radio is on") : QStringLiteral("Radio is off");
                } else {
                    const auto lines = output.trimmed().split('\n', Qt::SkipEmptyParts);
                    const QString detail = lines.isEmpty() ? QString() : lines.last().trimmed().left(120);
                    message = timedOut ? QStringLiteral("Action timed out. Try again.")
                        : action == QLatin1String("scan") ? QStringLiteral("Could not scan")
                        : expectedPower == 1 ? QStringLiteral("Could not turn on") : QStringLiteral("Could not turn off");
                    if (!timedOut && !detail.isEmpty()) message += QStringLiteral(": ") + detail;
                }
                setConnectionAction(radio, action, false, message, success);
                process->deleteLater();
                // Powering on only enables the adapter. Discover again once it is ready,
                // so the panel does not keep the empty list from when the radio was off.
                if (success && expectedPower == 1) {
                    if (radio == QLatin1String("wifi")) scanWifiNetworks();
                    else scanBluetoothDevices();
                }
            });
        };
        // Only block after a power-off BlueZ accepted, never behind a failure.
        if (success && blockAfter)
            query(QStringLiteral("rfkill"), {QStringLiteral("block"), QStringLiteral("bluetooth")},
                [report](QueryResult) { report(); });
        else
            report();
    };
    connect(process, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(code == 0 && status == QProcess::NormalExit);
    });
    connect(process, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false);
    });
    const auto start = [process, program, arguments, timeout]() {
        timeout->start(20000);
        process->start(program, arguments);
    };
    if (radio == QLatin1String("bluetooth") && expectedPower == 1
        && !QStandardPaths::findExecutable(QStringLiteral("rfkill")).isEmpty()) {
        query(QStringLiteral("rfkill"), {QStringLiteral("unblock"), QStringLiteral("bluetooth")},
            [start](QueryResult) { start(); });
    } else {
        start();
    }
}

void Backend::finishConnectionScan(const QString &radio, int remainingChecks) {
    const QVariantMap operation = m_connectionActions.value(radio).toMap();
    if (!operation.value(QStringLiteral("busy")).toBool()
        || operation.value(QStringLiteral("action")).toString() != QLatin1String("scan")) return;
    const bool wifi = radio == QLatin1String("wifi");
    const int count = wifi ? m_wifiNetworks.size() : m_bluetoothDevices.size();
    const bool powered = wifi ? m_wifiEnabled : m_bluetoothEnabled;
    // Discovery can finish before the daemon publishes its first list after
    // powering on. Keep progress visible and re-read the cache for up to 5s.
    if (powered && count == 0 && remainingChecks > 0) {
        QTimer::singleShot(500, this, [this, radio, remainingChecks]() {
            refreshRadio(radio, [this, radio, remainingChecks]() {
                finishConnectionScan(radio, remainingChecks - 1);
            });
        });
        return;
    }
    setConnectionAction(radio, QStringLiteral("scan"), false,
        QStringLiteral("Scan complete · %1 %2").arg(count)
            .arg(wifi ? QStringLiteral("networks") : QStringLiteral("devices")));
}

void Backend::launchConnectionSettings(const QString &radio, const QStringList &command) {
    if (m_connectionActions.value(radio).toMap().value(QStringLiteral("busy")).toBool()) return;
    setConnectionAction(radio, QStringLiteral("settings"), true, QStringLiteral("Opening settings…"));
    QTimer::singleShot(0, this, [this, radio, command]() {
        const bool success = !command.isEmpty() && QProcess::startDetached(command.first(), command.mid(1));
        setConnectionAction(radio, QStringLiteral("settings"), false,
            success ? QStringLiteral("Settings opened")
                : command.isEmpty() ? QStringLiteral("No settings application is installed")
                : QStringLiteral("Could not open settings"), success);
    });
}

void Backend::openWifiSettings() {
    QStringList command;
    if (!QStandardPaths::findExecutable(QStringLiteral("gnome-control-center")).isEmpty()) {
        command = {QStringLiteral("gnome-control-center"), QStringLiteral("wifi")};
    } else if (!QStandardPaths::findExecutable(QStringLiteral("nm-connection-editor")).isEmpty()) {
        command = {QStringLiteral("nm-connection-editor")};
    }
    launchConnectionSettings(QStringLiteral("wifi"), command);
}

void Backend::refreshStatus() {
    refreshSystem();
    refreshWifiNetworks();
}

void Backend::setWifiEnabled(bool enabled) {
    if (enabled == m_wifiEnabled) return;
    runConnectionCommand(QStringLiteral("wifi"),
        enabled ? QStringLiteral("power-on") : QStringLiteral("power-off"), QStringLiteral("nmcli"),
        {QStringLiteral("radio"), QStringLiteral("wifi"),
         enabled ? QStringLiteral("on") : QStringLiteral("off")}, enabled ? 1 : 0);
}

void Backend::refreshWifiNetworks(Completion completed) {
    if (m_wifiNetworksRefreshing) {
        if (completed) QTimer::singleShot(25, this, [this, completed]() { refreshWifiNetworks(completed); });
        return;
    }
    m_wifiNetworksRefreshing = true;
    query(QStringLiteral("nmcli"), {QStringLiteral("-t"), QStringLiteral("-f"),
        QStringLiteral("ACTIVE,SSID,SIGNAL,SECURITY"), QStringLiteral("dev"), QStringLiteral("wifi"),
        QStringLiteral("list"), QStringLiteral("--rescan"), QStringLiteral("no")},
        [this, completed](QueryResult networksResult) {
        if (!networksResult.success) {
            m_wifiNetworksRefreshing = false;
            if (completed) completed();
            return;
        }
        query(QStringLiteral("nmcli"), {QStringLiteral("-t"), QStringLiteral("--escape"), QStringLiteral("no"),
            QStringLiteral("-f"), QStringLiteral("NAME,TYPE"), QStringLiteral("connection"), QStringLiteral("show")},
            [this, completed, networksResult](QueryResult profiles) {
            QVariantList networks;
            QSet<QString> savedSsids;
            if (profiles.success) {
                for (const QByteArray &line : profiles.output.split('\n')) {
                    const int separator = line.lastIndexOf(':');
                    if (separator < 0) continue;
                    const QByteArray type = line.mid(separator + 1).trimmed();
                    if (type == "wifi" || type == "802-11-wireless")
                        savedSsids.insert(QString::fromUtf8(line.left(separator)));
                }
            }

            QMap<QString, QVariantMap> bySsid;
            for (const QByteArray &row : networksResult.output.split('\n')) {
                if (row.trimmed().isEmpty()) continue;

                const QList<QByteArray> fields = splitNetworkRow(row);
                if (fields.size() < 4) continue;

                const QString ssid = QString::fromUtf8(fields.at(1)).trimmed();
                if (ssid.isEmpty()) continue;

                bool validSignal = false;
                const int signal = QString::fromUtf8(fields.at(2)).trimmed().toInt(&validSignal);
                const bool active = fields.at(0).trimmed() == "yes";
                const QString security = QString::fromUtf8(fields.at(3)).trimmed();
                const bool secure = !security.isEmpty() && security != QLatin1String("--");

                QVariantMap entry = bySsid.value(ssid);
                const int existingSignal = entry.value(QStringLiteral("signal")).toInt();
                if (entry.isEmpty() || active || (validSignal && signal > existingSignal)) {
                    entry.insert(QStringLiteral("ssid"), ssid);
                    entry.insert(QStringLiteral("signal"), validSignal ? qBound(0, signal, 100) : 0);
                    entry.insert(QStringLiteral("secure"), secure);
                    entry.insert(QStringLiteral("saved"), savedSsids.contains(ssid));
                    entry.insert(QStringLiteral("security"), secure ? security : QStringLiteral("Open"));
                    entry.insert(QStringLiteral("active"), active);
                    bySsid.insert(ssid, entry);
                }
            }

            QList<QVariantMap> sorted;
            for (const QVariantMap &entry : bySsid)
                sorted.append(entry);
            std::sort(sorted.begin(), sorted.end(), [](const QVariantMap &a, const QVariantMap &b) {
                if (a.value(QStringLiteral("active")).toBool() != b.value(QStringLiteral("active")).toBool())
                    return a.value(QStringLiteral("active")).toBool();
                return a.value(QStringLiteral("signal")).toInt() > b.value(QStringLiteral("signal")).toInt();
            });

            for (const QVariantMap &entry : sorted)
                networks.append(entry);

            if (m_wifiNetworks != networks) {
                m_wifiNetworks = networks;
                emit wifiNetworksChanged();
            }
            m_wifiNetworksRefreshing = false;
            if (completed) completed();
        }, 900);
    }, 900);
}

void Backend::scanWifiNetworks() {
    runConnectionCommand(QStringLiteral("wifi"), QStringLiteral("scan"), QStringLiteral("nmcli"),
        {QStringLiteral("--wait"), QStringLiteral("10"), QStringLiteral("dev"),
         QStringLiteral("wifi"), QStringLiteral("list"), QStringLiteral("--rescan"), QStringLiteral("yes")});
}

void Backend::connectWifiNetwork(const QString &ssid, bool secure, bool saved,
    const QString &password) {
    if (ssid.isEmpty() || QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty()) return;

    // The desktop's own password prompt (GNOME) can run during activation, and
    // NetworkManager gives it 120 s. Outwait it, or a slow typist looks like a failure.
    QStringList arguments = {QStringLiteral("--wait"), QStringLiteral("180")};
    if (saved && password.isEmpty())
        arguments << QStringLiteral("connection") << QStringLiteral("up")
                  << QStringLiteral("id") << ssid;
    else
        arguments << QStringLiteral("device") << QStringLiteral("wifi")
                  << QStringLiteral("connect") << ssid;
    if (!password.isEmpty())
        arguments << QStringLiteral("password") << password;

    auto *process = new QProcess(this);
    const bool needsPasswordOnFailure = secure && password.isEmpty();
    connect(process, &QProcess::finished, this,
        [this, process, ssid, needsPasswordOnFailure](int exitCode, QProcess::ExitStatus status) {
        const bool success = status == QProcess::NormalExit && exitCode == 0;
        refreshRadio(QStringLiteral("wifi"), [this, ssid, success, needsPasswordOnFailure]() {
            emit wifiConnectionFinished(ssid, success, !success && needsPasswordOnFailure);
        });
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this,
        [this, process, ssid](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        emit wifiConnectionFinished(ssid, false, false);
        process->deleteLater();
    });
    process->start(QStringLiteral("nmcli"), arguments);
}

void Backend::disconnectWifiNetwork(const QString &ssid) {
    if (ssid.isEmpty() || !m_wifiConnected
        || QStandardPaths::findExecutable(QStringLiteral("nmcli")).isEmpty()) return;

    const QString profileName = m_wifiSsid;
    auto *process = new QProcess(this);
    connect(process, &QProcess::finished, this,
        [this, process, ssid](int exitCode, QProcess::ExitStatus status) {
        const bool success = status == QProcess::NormalExit && exitCode == 0;
        refreshRadio(QStringLiteral("wifi"), [this, ssid, success]() {
            emit wifiDisconnectionFinished(ssid, success);
        });
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this,
        [this, process, ssid](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        emit wifiDisconnectionFinished(ssid, false);
        process->deleteLater();
    });
    process->start(QStringLiteral("nmcli"),
        {QStringLiteral("--wait"), QStringLiteral("10"),
         QStringLiteral("connection"), QStringLiteral("down"),
         QStringLiteral("id"), profileName});
}

void Backend::refreshBluetoothDevices(Completion completed) {
    if (m_bluetoothRefreshing) {
        if (completed) QTimer::singleShot(25, this, [this, completed]() { refreshBluetoothDevices(completed); });
        return;
    }
    m_bluetoothAvailable = !QStandardPaths::findExecutable(QStringLiteral("bluetoothctl")).isEmpty();
    if (!m_bluetoothAvailable) {
        m_bluetoothEnabled = false;
        m_bluetoothConnected = false;
        m_bluetoothDeviceName = QStringLiteral("Bluetooth off");
        m_bluetoothStatusText = QStringLiteral("Bluetooth unavailable");
        if (!m_bluetoothDevices.isEmpty()) {
            m_bluetoothDevices.clear();
            emit bluetoothDevicesChanged();
        }
        emit systemChanged();
        if (completed) completed();
        return;
    }
    m_bluetoothRefreshing = true;
    const auto finish = [this, completed]() {
        m_bluetoothRefreshing = false;
        emit systemChanged();
        if (completed) completed();
    };
    query(QStringLiteral("bluetoothctl"), {QStringLiteral("show")}, [this, finish](QueryResult show) {
        if (!show.success) { finish(); return; }
        query(QStringLiteral("bluetoothctl"), {QStringLiteral("devices")},
            [this, finish, show](QueryResult list) {
            if (!list.success) { finish(); return; }
            auto devices = std::make_shared<QList<QVariantMap>>();
            QStringList rows;
            for (const QByteArray &line : list.output.split('\n')) {
                const QString row = QString::fromUtf8(line).trimmed();
                if (row.startsWith(QLatin1String("Device ")) && !row.section(' ', 1, 1).isEmpty())
                    rows.append(row);
            }
            const auto publish = [this, finish, show, devices]() {
                const QString info = QString::fromUtf8(show.output);
                m_bluetoothEnabled = bluetoothInfoValue(info, QStringLiteral("Powered")) == QLatin1String("yes");
                m_bluetoothConnected = false;
                m_bluetoothDeviceName = m_bluetoothEnabled ? QStringLiteral("Bluetooth on")
                    : QStringLiteral("Bluetooth off");
                m_bluetoothStatusText = m_bluetoothEnabled ? QStringLiteral("Disconnected")
                    : QStringLiteral("Radio disabled");
                if (!m_bluetoothEnabled) {
                    const QString state = bluetoothInfoValue(info, QStringLiteral("PowerState"));
                    if (!state.isEmpty()) m_bluetoothStatusText = state;
                }
                std::sort(devices->begin(), devices->end(), [](const QVariantMap &a, const QVariantMap &b) {
                    if (a.value(QStringLiteral("connected")).toBool() != b.value(QStringLiteral("connected")).toBool())
                        return a.value(QStringLiteral("connected")).toBool();
                    if (a.value(QStringLiteral("paired")).toBool() != b.value(QStringLiteral("paired")).toBool())
                        return a.value(QStringLiteral("paired")).toBool();
                    return a.value(QStringLiteral("name")).toString().localeAwareCompare(b.value(QStringLiteral("name")).toString()) < 0;
                });
                QVariantList result;
                for (QVariantMap device : *devices) {
                    if (!m_bluetoothEnabled) device.insert(QStringLiteral("connected"), false);
                    if (device.value(QStringLiteral("connected")).toBool() && !m_bluetoothConnected) {
                        m_bluetoothConnected = true;
                        m_bluetoothDeviceName = device.value(QStringLiteral("name")).toString();
                        m_bluetoothStatusText = QStringLiteral("Connected");
                    }
                    result.append(device);
                }
                if (m_bluetoothEnabled && !m_bluetoothConnected) {
                    m_bluetoothStatusText = result.isEmpty() ? QStringLiteral("No devices")
                        : QStringLiteral("%1 device%2").arg(result.size())
                            .arg(result.size() == 1 ? QString() : QStringLiteral("s"));
                }
                if (m_bluetoothDevices != result) {
                    m_bluetoothDevices = result;
                    emit bluetoothDevicesChanged();
                }
                finish();
            };
            if (rows.isEmpty()) { publish(); return; }
            auto pending = std::make_shared<int>(rows.size());
            for (const QString &row : rows) {
                const QString address = row.section(' ', 1, 1);
                const QString fallbackName = row.section(' ', 2);
                query(QStringLiteral("bluetoothctl"), {QStringLiteral("info"), address},
                    [this, address, fallbackName, devices, pending, publish](QueryResult details) {
                    if (details.success) {
                        const QString info = QString::fromUtf8(details.output);
                        const QString name = bluetoothInfoValue(info, QStringLiteral("Name"));
                        devices->append(QVariantMap{{QStringLiteral("address"), address},
                            {QStringLiteral("name"), name.isEmpty() ? fallbackName : name},
                            {QStringLiteral("paired"), bluetoothInfoValue(info, QStringLiteral("Paired")) == QLatin1String("yes")},
                            {QStringLiteral("trusted"), bluetoothInfoValue(info, QStringLiteral("Trusted")) == QLatin1String("yes")},
                            {QStringLiteral("connected"), bluetoothInfoValue(info, QStringLiteral("Connected")) == QLatin1String("yes")},
                            {QStringLiteral("icon"), bluetoothInfoValue(info, QStringLiteral("Icon"))}});
                    } else {
                        for (const QVariant &cached : m_bluetoothDevices)
                            if (cached.toMap().value(QStringLiteral("address")).toString() == address)
                                devices->append(cached.toMap());
                    }
                    if (--*pending == 0) publish();
                }, 900);
            }
        }, 900);
    }, 900);
}

void Backend::openBluetoothSettings() {
    QStringList command;
    if (!QStandardPaths::findExecutable(QStringLiteral("gnome-control-center")).isEmpty()) {
        command = {QStringLiteral("gnome-control-center"), QStringLiteral("bluetooth")};
    } else if (!QStandardPaths::findExecutable(QStringLiteral("blueman-manager")).isEmpty()) {
        command = {QStringLiteral("blueman-manager")};
    }
    launchConnectionSettings(QStringLiteral("bluetooth"), command);
}

void Backend::setBluetoothEnabled(bool enabled) {
    if (enabled == m_bluetoothEnabled) return;
    runConnectionCommand(QStringLiteral("bluetooth"),
        enabled ? QStringLiteral("power-on") : QStringLiteral("power-off"), QStringLiteral("bluetoothctl"),
        {QStringLiteral("power"), enabled ? QStringLiteral("on") : QStringLiteral("off")}, enabled ? 1 : 0);
}

void Backend::scanBluetoothDevices() {
    runConnectionCommand(QStringLiteral("bluetooth"), QStringLiteral("scan"), QStringLiteral("bluetoothctl"),
        {QStringLiteral("--timeout"), QStringLiteral("5"), QStringLiteral("scan"), QStringLiteral("on")});
}

void Backend::connectBluetoothDevice(const QString &address) {
    if (address.isEmpty() || QStandardPaths::findExecutable(QStringLiteral("bluetoothctl")).isEmpty()) return;

    QProcess::startDetached(QStringLiteral("bluetoothctl"), {QStringLiteral("connect"), address});
    QTimer::singleShot(1600, this, &Backend::refreshSystem);
    QTimer::singleShot(4000, this, &Backend::refreshSystem);
}

void Backend::disconnectBluetoothDevice(const QString &address) {
    if (address.isEmpty() || QStandardPaths::findExecutable(QStringLiteral("bluetoothctl")).isEmpty()) return;

    QProcess::startDetached(QStringLiteral("bluetoothctl"), {QStringLiteral("disconnect"), address});
    QTimer::singleShot(1000, this, &Backend::refreshSystem);
    QTimer::singleShot(3000, this, &Backend::refreshSystem);
}

bool Backend::componentEnabled(const QString &key) const {
    if (!validComponentKey(key)) return true;

    QSettings settings;
    return settings.value(QStringLiteral("components/%1").arg(key), true).toBool();
}

void Backend::setComponentEnabled(const QString &key, bool enabled) {
    if (!validComponentKey(key) || componentEnabled(key) == enabled) return;

    QSettings settings;
    settings.setValue(QStringLiteral("components/%1").arg(key), enabled);
    emit componentSettingsChanged();
}

void Backend::resetComponentSettings() {
    QSettings settings;
    for (const QString &key : componentKeys())
        settings.remove(QStringLiteral("components/%1").arg(key));
    emit componentSettingsChanged();
}
