#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class ScreenshotBackend : public QAbstractListModel {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zhyprbola.Screenshots")
    Q_PROPERTY(QString directory READ directory CONSTANT)
    Q_PROPERTY(QStringList selectedPaths READ selectedPaths NOTIFY selectionChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QString edgeSide READ edgeSide NOTIFY positionChanged)
    Q_PROPERTY(QString edgeAlignment READ edgeAlignment NOTIFY positionChanged)
    Q_PROPERTY(QString edgeWidth READ edgeWidth NOTIFY positionChanged)
    Q_PROPERTY(QString edgeHeight READ edgeHeight NOTIFY positionChanged)
    Q_PROPERTY(bool opened READ opened NOTIFY openedChanged)
    Q_PROPERTY(QString themeName READ themeName NOTIFY themeChanged)
    Q_PROPERTY(int componentOpacity READ componentOpacity NOTIFY componentOpacityChanged)
    Q_PROPERTY(QVariantMap cardOpacities READ cardOpacities NOTIFY componentOpacityChanged)
    Q_PROPERTY(QVariantMap cardBorderModes READ cardBorderModes NOTIFY cardBorderModesChanged)
    Q_PROPERTY(QStringList opacityEnabledComponents READ opacityEnabledComponents
        NOTIFY componentOpacityChanged)
    Q_PROPERTY(QStringList opacityDisabledComponents READ opacityDisabledComponents
        NOTIFY componentOpacityChanged)
public:
    explicit ScreenshotBackend(const QString &directory = {}, QObject *parent = nullptr);
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, UrlRole, ModifiedRole };
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString directory() const { return m_directory; }
    QStringList selectedPaths() const { return m_selected; }
    QString error() const { return m_error; }
    QString edgeSide() const { return m_side; }
    QString edgeAlignment() const { return m_alignment; }
    QString edgeWidth() const { return m_edgeWidth; }
    QString edgeHeight() const { return m_edgeHeight; }
    bool opened() const { return m_opened; }
    QString themeName() const { return m_theme; }
    int componentOpacity() const { return m_componentOpacity; }
    QVariantMap cardOpacities() const { return m_cardOpacities; }
    QVariantMap cardBorderModes() const { return m_cardBorderModes; }
    QStringList opacityEnabledComponents() const { return m_opacityEnabledComponents; }
    QStringList opacityDisabledComponents() const { return m_opacityDisabledComponents; }
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void setPosition(const QString &side, const QString &alignment);
    Q_INVOKABLE void setEdgeSize(const QString &key, const QString &value);
    Q_INVOKABLE void setCardOpacity(const QString &key, int opacity);
    Q_INVOKABLE void setCardBorderMode(const QString &key, const QString &mode);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void select(int index, bool control, bool shift);
    Q_INVOKABLE void selectIndices(const QVariantList &indices);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void copyPaths();
    Q_INVOKABLE QString renameScreenshot(const QString &path, const QString &newName);
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void undo();
public slots:
    Q_SCRIPTABLE void Show();
    Q_SCRIPTABLE void Hide();
    Q_SCRIPTABLE void Quit();
signals:
    void selectionChanged();
    void errorChanged();
    void positionChanged();
    void openedChanged();
    void themeChanged();
    void componentOpacityChanged();
    void cardBorderModesChanged();
    Q_SCRIPTABLE void dismissRequested();
private:
    void refreshFiles(const QString &renamedPath = {}, const QString &newPath = {});
    void refreshCardSettings();
    bool saveCardSetting(const QString &name, const QJsonValue &value);
    void setError(const QString &error);
    QString m_directory;
    QStringList m_paths;
    QStringList m_selected;
    QString m_anchor;
    QString m_error;
    QString m_side = QStringLiteral("left");
    QString m_alignment = QStringLiteral("3");
    QString m_edgeWidth = QStringLiteral("sm");
    QString m_edgeHeight = QStringLiteral("lg");
    QString m_settingsPath;
    QString m_theme = QStringLiteral("current");
    int m_componentOpacity = 100;
    QVariantMap m_cardOpacities;
    QVariantMap m_cardBorderModes;
    QStringList m_opacityEnabledComponents;
    QStringList m_opacityDisabledComponents;
    bool m_opened = true;
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};
