#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QSet>
#include <QSize>
#include <QQueue>
#include <QHash>
#include <functional>

class QDBusMessage;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(int cpuPercent READ cpuPercent NOTIFY systemChanged)
    Q_PROPERTY(int ramPercent READ ramPercent NOTIFY systemChanged)
    Q_PROPERTY(int diskPercent READ diskPercent NOTIFY systemChanged)
    Q_PROPERTY(QString cpuDetail READ cpuDetail NOTIFY systemChanged)
    Q_PROPERTY(QString ramDetail READ ramDetail NOTIFY systemChanged)
    Q_PROPERTY(QString diskDetail READ diskDetail NOTIFY systemChanged)
    Q_PROPERTY(bool batteryAvailable READ batteryAvailable NOTIFY systemChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY systemChanged)
    Q_PROPERTY(bool wifiConnected READ wifiConnected NOTIFY systemChanged)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled NOTIFY systemChanged)
    Q_PROPERTY(QString wifiSsid READ wifiSsid NOTIFY systemChanged)
    Q_PROPERTY(int wifiSignalStrength READ wifiSignalStrength NOTIFY systemChanged)
    Q_PROPERTY(QString wifiStatusText READ wifiStatusText NOTIFY systemChanged)
    Q_PROPERTY(QVariantList wifiNetworks READ wifiNetworks NOTIFY wifiNetworksChanged)
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY systemChanged)
    Q_PROPERTY(bool bluetoothEnabled READ bluetoothEnabled NOTIFY systemChanged)
    Q_PROPERTY(bool bluetoothConnected READ bluetoothConnected NOTIFY systemChanged)
    Q_PROPERTY(QString bluetoothDeviceName READ bluetoothDeviceName NOTIFY systemChanged)
    Q_PROPERTY(QString bluetoothStatusText READ bluetoothStatusText NOTIFY systemChanged)
    Q_PROPERTY(QVariantList bluetoothDevices READ bluetoothDevices NOTIFY bluetoothDevicesChanged)
    Q_PROPERTY(QVariantMap connectionActions READ connectionActions NOTIFY connectionActionsChanged)
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(bool weatherAvailable READ weatherAvailable NOTIFY weatherChanged)
    Q_PROPERTY(int temperature READ temperature NOTIFY weatherChanged)
    Q_PROPERTY(int high READ high NOTIFY weatherChanged)
    Q_PROPERTY(int low READ low NOTIFY weatherChanged)
    Q_PROPERTY(QString condition READ condition NOTIFY weatherChanged)
    Q_PROPERTY(QString location READ location CONSTANT)
    Q_PROPERTY(bool hasPlayer READ hasPlayer NOTIFY musicChanged)
    Q_PROPERTY(QString songTitle READ songTitle NOTIFY musicChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY musicChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY musicChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY musicChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY musicChanged)
    Q_PROPERTY(QVariantList spectrum READ spectrum NOTIFY spectrumChanged)
    Q_PROPERTY(QString themeName READ themeName NOTIFY themeChanged)
    Q_PROPERTY(QVariantMap cardBorderModes READ cardBorderModes NOTIFY cardBorderModesChanged)
    Q_PROPERTY(int componentOpacity READ componentOpacity NOTIFY componentOpacityChanged)
    Q_PROPERTY(QStringList opacityEnabledComponents READ opacityEnabledComponents
        NOTIFY componentOpacityChanged)
    Q_PROPERTY(QStringList opacityDisabledComponents READ opacityDisabledComponents
        NOTIFY componentOpacityChanged)
    // Per-card background opacity set from a card's right-click menu: {key: 0-100}.
    Q_PROPERTY(QVariantMap cardOpacities READ cardOpacities NOTIFY componentOpacityChanged)
    Q_PROPERTY(QString dockPosition READ dockPosition NOTIFY dockSettingsChanged)
    Q_PROPERTY(int dockBgOpacity READ dockBgOpacity NOTIFY dockSettingsChanged)
    Q_PROPERTY(QStringList dockGroups READ dockGroups NOTIFY dockSettingsChanged)
    Q_PROPERTY(QStringList dockGroupOrder READ dockGroupOrder NOTIFY dockSettingsChanged)
    Q_PROPERTY(QStringList dockVisibleComponents READ dockVisibleComponents NOTIFY dockSettingsChanged)
    Q_PROPERTY(QStringList dockHiddenComponents READ dockHiddenComponents NOTIFY dockSettingsChanged)
    Q_PROPERTY(QStringList dockQuickComponents READ dockQuickComponents NOTIFY dockSettingsChanged)
    Q_PROPERTY(QVariantMap dockLayout READ dockLayout NOTIFY dockSettingsChanged)
    Q_PROPERTY(bool dockUngroupWindows READ dockUngroupWindows NOTIFY dockSettingsChanged)
    Q_PROPERTY(bool dockAutohide READ dockAutohide NOTIFY dockSettingsChanged)
    Q_PROPERTY(bool useWallpaper READ useWallpaper NOTIFY dockSettingsChanged)
    Q_PROPERTY(QVariantMap showDesktopEdgeSettings READ showDesktopEdgeSettings
        NOTIFY showDesktopEdgeSettingsChanged)
    Q_PROPERTY(int radialSpectrumSize READ radialSpectrumSize NOTIFY radialSpectrumSizeChanged)
    Q_PROPERTY(int audioSpectrumWidth READ audioSpectrumWidth NOTIFY audioSpectrumSizeChanged)
    Q_PROPERTY(int audioSpectrumHeight READ audioSpectrumHeight NOTIFY audioSpectrumSizeChanged)
    Q_PROPERTY(int clockWidth READ clockWidth NOTIFY cardSizeChanged)
    Q_PROPERTY(int clockHeight READ clockHeight NOTIFY cardSizeChanged)
    Q_PROPERTY(int weatherWidth READ weatherWidth NOTIFY cardSizeChanged)
    Q_PROPERTY(int weatherHeight READ weatherHeight NOTIFY cardSizeChanged)
    Q_PROPERTY(int audioSpectrumBarWidth READ audioSpectrumBarWidth NOTIFY audioSpectrumBarWidthChanged)
    Q_PROPERTY(int radialSpectrumRayWidth READ radialSpectrumRayWidth NOTIFY radialSpectrumRayWidthChanged)
    Q_PROPERTY(bool edgeSpectrumEnabled READ edgeSpectrumEnabled NOTIFY edgeSpectrumSettingsChanged)
    Q_PROPERTY(QString edgeSpectrumPosition READ edgeSpectrumPosition NOTIFY edgeSpectrumSettingsChanged)
    Q_PROPERTY(QString edgeSpectrumSize READ edgeSpectrumSize NOTIFY edgeSpectrumSettingsChanged)
    Q_PROPERTY(QString edgeSpectrumStyle READ edgeSpectrumStyle NOTIFY edgeSpectrumSettingsChanged)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)
    Q_PROPERTY(bool taskVimEnabled READ taskVimEnabled NOTIFY taskVimEnabledChanged)
    Q_PROPERTY(bool noteVimEnabled READ noteVimEnabled NOTIFY noteVimEnabledChanged)
    Q_PROPERTY(QString noteLastFile READ noteLastFile NOTIFY noteLastFileChanged)
    Q_PROPERTY(QStringList noteOpenFiles READ noteOpenFiles NOTIFY noteOpenFilesChanged)
    Q_PROPERTY(QVariantMap keyVisualizerSettings READ keyVisualizerSettings NOTIFY keyVisualizerSettingsChanged)
    Q_PROPERTY(QVariantMap dateTimeSettings READ dateTimeSettings NOTIFY dateTimeSettingsChanged)
    Q_PROPERTY(QString settingsSectionRequest READ settingsSectionRequest NOTIFY settingsSectionRequestChanged)
    Q_PROPERTY(bool keyCaptureAvailable READ keyCaptureAvailable NOTIFY keyCaptureAvailableChanged)
    Q_PROPERTY(bool keyCaptureGrantPending READ keyCaptureGrantPending NOTIFY keyCaptureGrantPendingChanged)

public:
    explicit Backend(QObject *parent = nullptr, const QString &panelName = QString());
    ~Backend() override;

    int cpuPercent() const { return m_cpuPercent; }
    int ramPercent() const { return m_ramPercent; }
    int diskPercent() const { return m_diskPercent; }
    QString cpuDetail() const { return m_cpuDetail; }
    QString ramDetail() const { return m_ramDetail; }
    QString diskDetail() const { return m_diskDetail; }
    bool batteryAvailable() const { return m_batteryAvailable; }
    int batteryPercent() const { return m_batteryPercent; }
    bool wifiConnected() const { return m_wifiConnected; }
    bool wifiEnabled() const { return m_wifiEnabled; }
    QString wifiSsid() const { return m_wifiSsid; }
    int wifiSignalStrength() const { return m_wifiSignalStrength; }
    QString wifiStatusText() const { return m_wifiStatusText; }
    QVariantList wifiNetworks() const { return m_wifiNetworks; }
    bool bluetoothAvailable() const { return m_bluetoothAvailable; }
    bool bluetoothEnabled() const { return m_bluetoothEnabled; }
    bool bluetoothConnected() const { return m_bluetoothConnected; }
    QString bluetoothDeviceName() const { return m_bluetoothDeviceName; }
    QString bluetoothStatusText() const { return m_bluetoothStatusText; }
    QVariantList bluetoothDevices() const { return m_bluetoothDevices; }
    QVariantMap connectionActions() const { return m_connectionActions; }
    QString userName() const { return m_userName; }
    bool weatherAvailable() const { return m_weatherAvailable; }
    int temperature() const { return m_temperature; }
    int high() const { return m_high; }
    int low() const { return m_low; }
    QString condition() const { return m_condition; }
    QString location() const { return m_location; }
    bool hasPlayer() const { return !m_player.isEmpty(); }
    QString songTitle() const { return m_songTitle; }
    QString artist() const { return m_artist; }
    qint64 positionMs() const { return m_positionMs; }
    qint64 durationMs() const { return m_durationMs; }
    bool playing() const { return m_playing; }
    QVariantList spectrum() const { return m_spectrum; }
    QString themeName() const { return m_themeName; }
    QVariantMap cardBorderModes() const { return m_cardBorderModes; }
    int componentOpacity() const { return m_componentOpacity; }
    QStringList opacityEnabledComponents() const { return m_opacityEnabledComponents; }
    QStringList opacityDisabledComponents() const { return m_opacityDisabledComponents; }
    QVariantMap cardOpacities() const { return m_cardOpacities; }
    QString dockPosition() const { return m_dockPosition; }
    int dockBgOpacity() const { return m_dockBgOpacity; }
    QStringList dockGroups() const { return m_dockGroups; }
    QStringList dockGroupOrder() const { return m_dockGroupOrder; }
    QStringList dockVisibleComponents() const { return m_dockVisibleComponents; }
    QStringList dockHiddenComponents() const { return m_dockHiddenComponents; }
    QStringList dockQuickComponents() const { return m_dockQuickComponents; }
    QVariantMap dockLayout() const { return m_dockLayout; }
    bool dockUngroupWindows() const { return m_dockUngroupWindows; }
    bool dockAutohide() const { return m_dockAutohide; }
    bool useWallpaper() const { return m_useWallpaper; }
    QVariantMap showDesktopEdgeSettings() const { return m_showDesktopEdgeSettings; }
    int radialSpectrumSize() const { return m_radialSpectrumSize; }
    int audioSpectrumWidth() const { return m_audioSpectrumWidth; }
    int audioSpectrumHeight() const { return m_audioSpectrumHeight; }
    int clockWidth() const { return m_clockSize.width(); }
    int clockHeight() const { return m_clockSize.height(); }
    int weatherWidth() const { return m_weatherSize.width(); }
    int weatherHeight() const { return m_weatherSize.height(); }
    int audioSpectrumBarWidth() const { return m_audioSpectrumBarWidth; }
    int radialSpectrumRayWidth() const { return m_radialSpectrumRayWidth; }
    bool edgeSpectrumEnabled() const { return m_edgeSpectrumEnabled; }
    QString edgeSpectrumPosition() const { return m_edgeSpectrumPosition; }
    QString edgeSpectrumSize() const { return m_edgeSpectrumSize; }
    QString edgeSpectrumStyle() const { return m_edgeSpectrumStyle; }
    QVariantList tasks() const { return m_tasks; }
    bool taskVimEnabled() const { return m_taskVimEnabled; }
    bool noteVimEnabled() const { return m_noteVimEnabled; }
    QString noteLastFile() const { return m_noteLastFile; }
    QStringList noteOpenFiles() const { return m_noteOpenFiles; }
    QVariantMap keyVisualizerSettings() const { return m_keyVisualizerSettings; }
    QVariantMap dateTimeSettings() const { return m_dateTimeSettings; }
    QString settingsSectionRequest() const { return m_settingsSectionRequest; }
    bool keyCaptureAvailable() const { return m_keyCaptureAvailable; }
    bool keyCaptureGrantPending() const { return m_keyCaptureGrantPending; }

    Q_INVOKABLE void togglePlayback();
    Q_INVOKABLE void nextTrack();
    Q_INVOKABLE void previousTrack();
    Q_INVOKABLE void seek(int seconds);
    Q_INVOKABLE bool appAvailable(const QString &name) const;
    Q_INVOKABLE void launchApp(const QString &name);
    Q_INVOKABLE void openWifiSettings();
    Q_INVOKABLE void refreshStatus();
    Q_INVOKABLE void setWifiEnabled(bool enabled);
    Q_INVOKABLE void scanWifiNetworks();
    Q_INVOKABLE void connectWifiNetwork(const QString &ssid, bool secure, bool saved,
        const QString &password);
    Q_INVOKABLE void disconnectWifiNetwork(const QString &ssid);
    Q_INVOKABLE void openBluetoothSettings();
    Q_INVOKABLE void setBluetoothEnabled(bool enabled);
    Q_INVOKABLE void scanBluetoothDevices();
    Q_INVOKABLE void connectBluetoothDevice(const QString &address);
    Q_INVOKABLE void disconnectBluetoothDevice(const QString &address);
    Q_INVOKABLE bool componentEnabled(const QString &key) const;
    Q_INVOKABLE void setComponentEnabled(const QString &key, bool enabled);
    Q_INVOKABLE void resetComponentSettings();
    Q_INVOKABLE void setThemeName(const QString &name);
    Q_INVOKABLE void setCardBorderMode(const QString &key, const QString &mode);
    Q_INVOKABLE void setComponentOpacity(int opacity);
    Q_INVOKABLE void setCardOpacity(const QString &key, int opacity);
    Q_INVOKABLE void moveOpacityComponent(const QString &key, const QString &destination,
        const QString &beforeKey);
    Q_INVOKABLE void setDockPosition(const QString &position);
    Q_INVOKABLE void setDockBgOpacity(int opacity);
    Q_INVOKABLE void setDockGroupEnabled(const QString &group, bool enabled);
    Q_INVOKABLE void moveDockGroup(const QString &source, int targetIndex);
    Q_INVOKABLE void moveDockComponent(const QString &key, const QString &destination,
        const QString &beforeKey);
    Q_INVOKABLE void moveDockLayoutItem(const QString &key, const QString &destination,
        const QString &beforeKey);
    Q_INVOKABLE void openDockComponent(const QString &key);
    Q_INVOKABLE void setDockUngroupWindows(bool enabled);
    Q_INVOKABLE void setDockAutohide(bool enabled);
    Q_INVOKABLE void setUseWallpaper(bool enabled);
    Q_INVOKABLE void setShowDesktopEdgeSetting(const QString &key, const QVariant &value);
    Q_INVOKABLE void moveEdgeHandle(const QString &key, const QString &alignment,
        const QString &beforeKey);
    Q_INVOKABLE void setRadialSpectrumSize(int size);
    Q_INVOKABLE void setAudioSpectrumSize(int width, int height);
    // key is "clock" or "weather"; the card's content scales with the size.
    Q_INVOKABLE void setCardSize(const QString &key, int width, int height);
    Q_INVOKABLE void setAudioSpectrumBarWidth(int width);
    Q_INVOKABLE void setRadialSpectrumRayWidth(int width);
    Q_INVOKABLE void setEdgeSpectrumEnabled(bool enabled);
    Q_INVOKABLE void setEdgeSpectrumPosition(const QString &position);
    Q_INVOKABLE void setEdgeSpectrumSize(const QString &size);
    Q_INVOKABLE void setEdgeSpectrumStyle(const QString &style);
    Q_INVOKABLE void addTask(const QString &text);
    Q_INVOKABLE void setTaskVimEnabled(bool enabled);
    Q_INVOKABLE void setNoteVimEnabled(bool enabled);
    Q_INVOKABLE void setNoteLastFile(const QString &path);
    // Saved files open in Note tabs, restored when the panel starts.
    Q_INVOKABLE void setNoteOpenFiles(const QStringList &paths);
    // Note file I/O: accepts local paths or file:// URLs.
    Q_INVOKABLE QVariantMap readTextFile(const QString &path) const;
    Q_INVOKABLE QString writeTextFile(const QString &path, const QString &text) const;
    Q_INVOKABLE QVariantMap renameTextFile(const QString &path, const QString &newName) const;
    Q_INVOKABLE QString localFilePath(const QString &pathOrUrl) const;
    // Puts plain text on the system clipboard.
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE QString clipboardText() const;
    // Opens GNOME's file chooser through xdg-desktop-portal; the answer arrives
    // as noteFileChosen. mode is "open" or "save".
    Q_INVOKABLE void chooseNoteFile(const QString &mode, const QString &currentPath);
    Q_INVOKABLE bool isWordCharacter(const QString &text) const;
    Q_INVOKABLE void toggleTask(const QString &id);
    Q_INVOKABLE void renameTask(const QString &id, const QString &text);
    Q_INVOKABLE void moveTask(const QString &id, int targetIndex);
    Q_INVOKABLE void deleteTask(const QString &id);
    // One shared history for list and text changes. Each step restores the
    // whole list, so an undone delete brings back the same task (id, state,
    // position). Returns the id of the task the step touched, or "" if none.
    Q_INVOKABLE QString undoTask();
    Q_INVOKABLE QString redoTask();
    Q_INVOKABLE void setKeyVisualizerSetting(const QString &key, const QVariant &value);
    Q_INVOKABLE void setDateTimeSetting(const QString &key, const QVariant &value);
    Q_INVOKABLE QString formatDate(const QDateTime &dateTime) const;
    Q_INVOKABLE QString formatTime(const QDateTime &dateTime) const;
    Q_INVOKABLE QString previewDate(const QString &format, const QString &locale) const;
    Q_INVOKABLE QString previewTime(const QString &format, const QString &locale,
        bool showSeconds) const;
    Q_INVOKABLE void startKeyCapture();
    Q_INVOKABLE void stopKeyCapture();
    Q_INVOKABLE void grantKeyCaptureAccess();
    Q_INVOKABLE void setPanelActive(bool active);

signals:
    void systemChanged();
    void weatherChanged();
    void musicChanged();
    void spectrumChanged();
    void componentSettingsChanged();
    void wifiNetworksChanged();
    void wifiConnectionFinished(const QString &ssid, bool success, bool needsPassword);
    void wifiDisconnectionFinished(const QString &ssid, bool success);
    void bluetoothDevicesChanged();
    void connectionActionsChanged();
    void themeChanged();
    void cardBorderModesChanged();
    void componentOpacityChanged();
    void dockSettingsChanged();
    void showDesktopEdgeSettingsChanged();
    void radialSpectrumSizeChanged();
    void audioSpectrumSizeChanged();
    void cardSizeChanged();
    void audioSpectrumBarWidthChanged();
    void radialSpectrumRayWidthChanged();
    void edgeSpectrumSettingsChanged();
    void tasksChanged();
    void taskVimEnabledChanged();
    void noteVimEnabledChanged();
    void noteLastFileChanged();
    void noteOpenFilesChanged();
    // path is empty when cancelled; error is set when the portal is unavailable.
    void noteFileChosen(const QString &mode, const QString &path, const QString &error);
    void keyVisualizerSettingsChanged();
    void dateTimeSettingsChanged();
    void settingsSectionRequestChanged();
    void keyCaptureAvailableChanged();
    void keyCaptureGrantPendingChanged();
    void globalKeyPressed(const QString &name, const QString &text,
        bool shift, bool ctrl, bool alt, bool super);
    void globalKeyReleased(const QString &name);

private slots:
    void handleNoteFileResponse(uint response, const QVariantMap &results,
        const QDBusMessage &message);

private:
    using Completion = std::function<void()>;
    struct QueryResult { bool success; QByteArray output; };
    struct PendingQuery {
        QString program;
        QStringList arguments;
        std::function<void(QueryResult)> completed;
        int timeoutMs;
    };
    void query(const QString &program, const QStringList &arguments,
        std::function<void(QueryResult)> completed, int timeoutMs = 1000);
    void startQueries();
    void refreshRadio(const QString &radio, Completion completed);
    void refreshWifiStatus(Completion completed = {});
    void startSpectrum();
    void setConnectionAction(const QString &radio, const QString &action, bool busy,
        const QString &message, bool success = true);
    void runConnectionCommand(const QString &radio, const QString &action,
        const QString &program, const QStringList &arguments, int expectedPower = -1);
    void finishConnectionScan(const QString &radio, int remainingChecks = 10);
    void launchConnectionSettings(const QString &radio, const QStringList &command);
    void refreshSystem();
    void refreshWeather();
    void refreshMusic();
    void refreshWifiNetworks(Completion completed = {});
    void refreshBluetoothDevices(Completion completed = {});
    void readSpectrum();
    void refreshTheme();
    void refreshKeyVisualizerSettings();
    void refreshDateTimeSettings();
    void refreshEdgeSpectrumLook();
    void refreshShowDesktopEdgeSettings();
    void refreshSettingsSectionRequest();
    void loadDockLayout();
    bool saveDockLayout(const QVariantMap &layout);
    void syncDockLayout();
    void readKeyCapture();
    void startKeyCaptureHelper(bool useEvdev);
    void keyCaptureHelperStopped();
    void setKeyCaptureAvailable(bool available);
    bool playerctlAvailable() const;
    void refreshMpris();
    void refreshMprisPlayer(const QStringList &players, int index, const QString &fallback = QString(),
        const QVariantMap &fallbackProperties = {});
    void applyMpris(const QString &player, const QVariantMap &properties);
    void refreshPlayerctl(const QStringList &players, int index = 0);
    void refreshPlayerctlMetadata(const QString &player);
    void playerCommand(const QStringList &args);
    void loadTasks();
    bool saveTasks() const;
    int taskIndex(const QString &id) const;
    void recordTaskChange(const QString &id);
    QString restoreTaskHistory(bool undo);

    QNetworkAccessManager m_network;
    QSet<QProcess *> m_queries;
    QQueue<PendingQuery> m_queryQueue;
    bool m_panelActive = false;
    bool m_pollSystem = false;
    bool m_pollWifi = false;
    bool m_pollBluetooth = false;
    bool m_pollWeather = false;
    bool m_pollMusic = false;
    bool m_pollSpectrum = false;
    bool m_wifiStatusRefreshing = false;
    bool m_wifiNetworksRefreshing = false;
    bool m_bluetoothRefreshing = false;
    bool m_musicRefreshing = false;
    bool m_weatherRefreshing = false;
    bool m_spectrumStopping = false;
    QTimer m_systemTimer;
    QTimer m_weatherTimer;
    QTimer m_musicTimer;
    quint64 m_previousTotal = 0;
    quint64 m_previousIdle = 0;
    int m_cpuPercent = 0;
    int m_ramPercent = 0;
    int m_diskPercent = 0;
    QString m_cpuDetail;
    QString m_ramDetail;
    QString m_diskDetail;
    bool m_batteryAvailable = false;
    int m_batteryPercent = 0;
    bool m_wifiConnected = false;
    bool m_wifiEnabled = false;
    QString m_wifiSsid = QStringLiteral("Wi-Fi off");
    int m_wifiSignalStrength = 0;
    QString m_wifiStatusText = QStringLiteral("Wi-Fi unavailable");
    QVariantList m_wifiNetworks;
    bool m_bluetoothAvailable = false;
    bool m_bluetoothEnabled = false;
    bool m_bluetoothConnected = false;
    QString m_bluetoothDeviceName = QStringLiteral("Bluetooth off");
    QString m_bluetoothStatusText = QStringLiteral("Bluetooth unavailable");
    QVariantList m_bluetoothDevices;
    QVariantMap m_connectionActions;
    QString m_userName;
    bool m_weatherAvailable = false;
    int m_temperature = 0;
    int m_high = 0;
    int m_low = 0;
    QString m_condition = QStringLiteral("Loading weather");
    QString m_location;
    QString m_player;
    QString m_trackId;
    bool m_playerUsesDbus = false;
    QString m_songTitle = QStringLiteral("No music playing");
    QString m_artist = QStringLiteral("Open a music app");
    qint64 m_positionMs = 0;
    qint64 m_durationMs = 0;
    bool m_playing = false;
    QProcess m_cava;
    QByteArray m_cavaBuffer;
    QVariantList m_spectrum;
    QFileSystemWatcher m_themeWatcher;
    QString m_themeName = QStringLiteral("current");
    int m_componentOpacity = 100;
    QStringList m_opacityEnabledComponents;
    QStringList m_opacityDisabledComponents;
    QVariantMap m_cardOpacities;
    QVariantMap m_cardBorderModes;
    QString m_dockPosition = QStringLiteral("bottom");
    int m_dockBgOpacity = 50;
    QStringList m_dockGroups = {QStringLiteral("zhyprbola"), QStringLiteral("running")};
    QStringList m_dockGroupOrder = {QStringLiteral("apps"), QStringLiteral("running"),
        QStringLiteral("zhyprbola")};
    QStringList m_dockVisibleComponents;
    QStringList m_dockHiddenComponents;
    QStringList m_dockQuickComponents;
    QVariantMap m_dockLayout;
    bool m_dockUngroupWindows = false;
    bool m_dockAutohide = false;
    bool m_useWallpaper = false;
    QFileSystemWatcher m_showDesktopEdgeWatcher;
    QVariantMap m_showDesktopEdgeSettings;
    int m_radialSpectrumSize = 280;
    int m_audioSpectrumWidth = 440;
    int m_audioSpectrumHeight = 172;
    QSize m_clockSize{352, 172};
    QSize m_weatherSize{256, 172};
    // Bubble bar width as a multiple (1-5) of the default ~4 px bar.
    int m_audioSpectrumBarWidth = 1;
    // Radial card ray width as a multiple (1-5) of the default ray.
    int m_radialSpectrumRayWidth = 1;
    bool m_edgeSpectrumEnabled = false;
    QString m_edgeSpectrumPosition = QStringLiteral("bottom");
    QFileSystemWatcher m_edgeSpectrumWatcher;
    QString m_edgeSpectrumSize = QStringLiteral("lg");
    QString m_edgeSpectrumStyle = QStringLiteral("bars");
    QVariantList m_tasks;
    struct TaskHistoryStep {
        QVariantList tasks;
        QString taskId;
    };
    QList<TaskHistoryStep> m_taskUndo;
    QList<TaskHistoryStep> m_taskRedo;
    bool m_taskVimEnabled = false;
    bool m_noteVimEnabled = false;
    QString m_noteLastFile;
    QStringList m_noteOpenFiles;
    QHash<QString, QString> m_noteFileRequests;
    QFileSystemWatcher m_keyVisualizerWatcher;
    QVariantMap m_keyVisualizerSettings;
    QFileSystemWatcher m_dateTimeWatcher;
    QVariantMap m_dateTimeSettings;
    QFileSystemWatcher m_settingsSectionRequestWatcher;
    QString m_settingsSectionRequest;
    QProcess m_keyCapture;
    QProcess m_keyCaptureGrant;
    QTimer m_keyCaptureRetry;
    QTimer m_keyCaptureWatchdog;
    QByteArray m_keyCaptureBuffer;
    bool m_keyCaptureAvailable = false;
    bool m_keyCaptureGrantPending = false;
    bool m_keyCaptureRequested = false;
    bool m_keyCaptureUsingEvdev = false;
};
