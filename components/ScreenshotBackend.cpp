#include "ScreenshotBackend.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <QUrl>

namespace {
// Key of the browser and its previews in the shared card-opacity and card-border files.
const QString cardKey = QStringLiteral("screenshots");

QJsonObject readJsonObject(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

QStringList opacityComponentKeys() {
    return {QStringLiteral("date-display"), QStringLiteral("time-display"),
        QStringLiteral("settings"), QStringLiteral("bluetooth"), QStringLiteral("wifi"),
        QStringLiteral("clock"), QStringLiteral("weather"), QStringLiteral("system-status"),
        QStringLiteral("audio-spectrum"), QStringLiteral("radial-spectrum"),
        QStringLiteral("music"), QStringLiteral("sound"),
        QStringLiteral("brightness"), QStringLiteral("battery"), QStringLiteral("todo"),
        QStringLiteral("calendar"), QStringLiteral("input-source"), QStringLiteral("power"),
        QStringLiteral("components"), QStringLiteral("key-visualizer"),
        QStringLiteral("screenshots")};
}

QPair<QStringList, QStringList> validatedOpacityComponents(const QJsonObject &saved) {
    const QStringList names = opacityComponentKeys();
    const QStringList defaults = {QStringLiteral("settings"), QStringLiteral("bluetooth"),
        QStringLiteral("wifi"), QStringLiteral("clock"), QStringLiteral("weather"),
        QStringLiteral("key-visualizer"), QStringLiteral("system-status"),
        QStringLiteral("audio-spectrum"), QStringLiteral("radial-spectrum"),
        QStringLiteral("music"), QStringLiteral("todo"),
        QStringLiteral("calendar"), QStringLiteral("screenshots")};
    QStringList enabled;
    QStringList disabled;
    const auto append = [&names, &enabled, &disabled](const QJsonValue &value,
                            QStringList &target) {
        if (!value.isArray()) return;
        for (const QJsonValue &entry : value.toArray()) {
            const QStringList migrated = entry.toString() == QLatin1String("clock-weather")
                ? QStringList{QStringLiteral("clock"), QStringLiteral("weather")}
                : QStringList{entry.toString()};
            for (const QString &name : migrated) {
                if (names.contains(name) && !enabled.contains(name) && !disabled.contains(name))
                    target.append(name);
            }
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
}

ScreenshotBackend::ScreenshotBackend(const QString &directory, QObject *parent)
    : QAbstractListModel(parent), m_directory(directory.isEmpty()
          ? QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation))
                .filePath(QStringLiteral("Screenshots"))
          : QDir(directory).absolutePath()) {
    const QString configDir = QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation))
        .filePath(QStringLiteral("zhyprbola"));
    QDir().mkpath(configDir);
    m_settingsPath = QDir(configDir).filePath(QStringLiteral("screenshots-edge"));
    m_watcher.addPath(configDir);
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(150);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged,
        &m_refreshTimer, qOverload<>(&QTimer::start));
    connect(&m_refreshTimer, &QTimer::timeout, this, &ScreenshotBackend::refresh);
    refresh();
}

int ScreenshotBackend::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_paths.size();
}

QVariant ScreenshotBackend::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_paths.size()) return {};
    const QFileInfo file(m_paths[index.row()]);
    switch (role) {
    case NameRole: return file.fileName();
    case PathRole: return file.absoluteFilePath();
    case UrlRole: return QUrl::fromLocalFile(file.absoluteFilePath());
    case ModifiedRole: return file.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    default: return {};
    }
}

QHash<int, QByteArray> ScreenshotBackend::roleNames() const {
    return {{NameRole, "fileName"}, {PathRole, "filePath"},
        {UrlRole, "imageUrl"}, {ModifiedRole, "modified"}};
}

void ScreenshotBackend::setError(const QString &error) {
    if (m_error == error) return;
    m_error = error;
    emit errorChanged();
}

void ScreenshotBackend::refresh() {
    const QDir configDir(QFileInfo(m_settingsPath).absolutePath());
    QFile theme(configDir.filePath(QStringLiteral("theme")));
    if (theme.open(QIODevice::ReadOnly)) {
        const QString name = QString::fromUtf8(theme.readAll()).trimmed();
        if (!name.isEmpty() && name != m_theme) {
            m_theme = name;
            emit themeChanged();
        }
    }
    QFile opacityFile(configDir.filePath(QStringLiteral("component-opacity")));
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
    QFile opacityComponentsFile(configDir.filePath(
        QStringLiteral("component-opacity-components")));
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
    refreshCardSettings();
    QFile settings(m_settingsPath);
    if (settings.open(QIODevice::ReadOnly)) {
        const QJsonObject object = QJsonDocument::fromJson(settings.readAll()).object();
        const QString side = object.value(QStringLiteral("side")).toString();
        QString alignment = object.value(QStringLiteral("alignment")).toString();
        if (alignment == QLatin1String("top")) alignment = QStringLiteral("1");
        else if (alignment == QLatin1String("center")) alignment = QStringLiteral("3");
        else if (alignment == QLatin1String("bottom")) alignment = QStringLiteral("5");
        const QStringList sizes{QStringLiteral("sm"), QStringLiteral("md"), QStringLiteral("lg")};
        const QString width = object.value(QStringLiteral("width")).toString();
        const QString height = object.value(QStringLiteral("height")).toString();
        const QString edgeWidth = sizes.contains(width) ? width : QStringLiteral("sm");
        const QString edgeHeight = sizes.contains(height) ? height : QStringLiteral("lg");
        if ((side == QLatin1String("left") || side == QLatin1String("right")
                || side == QLatin1String("top") || side == QLatin1String("bottom"))
            && QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
                QStringLiteral("4"), QStringLiteral("5")}.contains(alignment)
            && (side != m_side || alignment != m_alignment
                || edgeWidth != m_edgeWidth || edgeHeight != m_edgeHeight)) {
            m_side = side;
            m_alignment = alignment;
            m_edgeWidth = edgeWidth;
            m_edgeHeight = edgeHeight;
            emit positionChanged();
        }
    }
    refreshFiles();
}

void ScreenshotBackend::refreshCardSettings() {
    const QDir configDir(QFileInfo(m_settingsPath).absolutePath());
    QVariantMap opacities;
    const int opacity = readJsonObject(configDir.filePath(QStringLiteral("card-opacity")))
        .value(cardKey).toInt(-1);
    if (opacity >= 0 && opacity <= 100) opacities.insert(cardKey, opacity);
    if (opacities != m_cardOpacities) {
        m_cardOpacities = opacities;
        emit componentOpacityChanged();
    }
    QVariantMap modes;
    const QString mode = readJsonObject(configDir.filePath(QStringLiteral("card-border")))
        .value(cardKey).toString();
    if (mode == QLatin1String("show") || mode == QLatin1String("hide"))
        modes.insert(cardKey, mode);
    if (modes != m_cardBorderModes) {
        m_cardBorderModes = modes;
        emit cardBorderModesChanged();
    }
}

// Other cards share these files, so only this key is replaced.
bool ScreenshotBackend::saveCardSetting(const QString &name, const QJsonValue &value) {
    const QString path = QDir(QFileInfo(m_settingsPath).absolutePath()).filePath(name);
    QJsonObject saved = readJsonObject(path);
    saved.insert(cardKey, value);
    QSaveFile file(path);
    const QByteArray json = QJsonDocument(saved).toJson(QJsonDocument::Compact) + '\n';
    if (file.open(QIODevice::WriteOnly) && file.write(json) == json.size() && file.commit())
        return true;
    setError(QStringLiteral("Cannot save window appearance."));
    return false;
}

void ScreenshotBackend::setCardOpacity(const QString &key, int opacity) {
    if (key != cardKey) return;
    if (saveCardSetting(QStringLiteral("card-opacity"), qBound(0, opacity, 100)))
        refreshCardSettings();
}

void ScreenshotBackend::setCardBorderMode(const QString &key, const QString &mode) {
    if (key != cardKey || (mode != QLatin1String("show") && mode != QLatin1String("hide"))) return;
    if (saveCardSetting(QStringLiteral("card-border"), mode)) refreshCardSettings();
}

void ScreenshotBackend::refreshFiles(const QString &renamedPath, const QString &newPath) {
    QDir dir(m_directory);
    // Watch the parent too, so a missing Screenshots directory can appear later.
    for (const QString &path : {m_directory, QFileInfo(m_directory).absolutePath()})
        if (QFileInfo::exists(path) && !m_watcher.directories().contains(path))
            m_watcher.addPath(path);
    QStringList paths;
    for (const QFileInfo &file : dir.entryInfoList(
             {QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"),
              QStringLiteral("*.webp"), QStringLiteral("*.bmp")},
             QDir::Files | QDir::Readable | QDir::NoSymLinks, QDir::Time | QDir::Name))
        paths.append(file.absoluteFilePath());
    if (paths != m_paths) {
        beginResetModel();
        m_paths = paths;
        endResetModel();
    }
    QStringList selected;
    for (const QString &path : m_paths)
        if (m_selected.contains(path == newPath ? renamedPath : path)) selected.append(path);
    if (selected != m_selected) {
        m_selected = selected;
        emit selectionChanged();
    }
    if (m_anchor == renamedPath) m_anchor = newPath;
    if (!m_paths.contains(m_anchor)) m_anchor.clear();
}

void ScreenshotBackend::Show() {
    refresh();
    if (m_opened) return;
    m_opened = true;
    emit openedChanged();
}

void ScreenshotBackend::Hide() {
    if (!m_opened) return;
    m_opened = false;
    emit openedChanged();
}

void ScreenshotBackend::dismiss() {
    Hide();
    emit dismissRequested();
}

void ScreenshotBackend::Quit() {
    QCoreApplication::exit(0);
}

void ScreenshotBackend::setPosition(const QString &side, const QString &alignment) {
    if ((side != QLatin1String("left") && side != QLatin1String("right")
            && side != QLatin1String("top") && side != QLatin1String("bottom"))
        || !QStringList{QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
            QStringLiteral("4"), QStringLiteral("5")}.contains(alignment)) return;
    QFile existing(m_settingsPath);
    QJsonObject saved;
    if (existing.open(QIODevice::ReadOnly))
        saved = QJsonDocument::fromJson(existing.readAll()).object();
    saved.insert(QStringLiteral("side"), side);
    saved.insert(QStringLiteral("alignment"), alignment);
    QSaveFile settings(m_settingsPath);
    const QByteArray json = QJsonDocument(saved).toJson();
    if (!settings.open(QIODevice::WriteOnly) || settings.write(json) != json.size()
        || !settings.commit()) {
        setError(QStringLiteral("Cannot save edge position."));
        return;
    }
    m_side = side;
    m_alignment = alignment;
    emit positionChanged();
}

void ScreenshotBackend::setEdgeSize(const QString &key, const QString &value) {
    if ((key != QLatin1String("width") && key != QLatin1String("height"))
        || !QStringList{QStringLiteral("sm"), QStringLiteral("md"),
            QStringLiteral("lg")}.contains(value)) return;
    QFile existing(m_settingsPath);
    QJsonObject saved;
    if (existing.open(QIODevice::ReadOnly))
        saved = QJsonDocument::fromJson(existing.readAll()).object();
    if (!saved.contains(QStringLiteral("side")))
        saved.insert(QStringLiteral("side"), m_side);
    if (!saved.contains(QStringLiteral("alignment")))
        saved.insert(QStringLiteral("alignment"), m_alignment);
    saved.insert(key, value);
    QSaveFile settings(m_settingsPath);
    const QByteArray json = QJsonDocument(saved).toJson();
    if (!settings.open(QIODevice::WriteOnly) || settings.write(json) != json.size()
        || !settings.commit()) {
        setError(QStringLiteral("Cannot save edge size."));
        return;
    }
    refresh();
}

void ScreenshotBackend::select(int index, bool control, bool shift) {
    if (index < 0 || index >= m_paths.size()) return;
    const QString path = m_paths[index];
    if (shift && m_paths.contains(m_anchor)) {
        if (!control) m_selected.clear();
        const int anchor = m_paths.indexOf(m_anchor);
        for (int i = qMin(anchor, index); i <= qMax(anchor, index); ++i)
            if (!m_selected.contains(m_paths[i])) m_selected.append(m_paths[i]);
    } else if (control) {
        if (!m_selected.removeAll(path)) m_selected.append(path);
        m_anchor = path;
    } else {
        m_selected = {path};
        m_anchor = path;
    }
    // Clipboard paths always follow the visible order, even after Ctrl-click.
    QStringList ordered;
    for (const QString &item : m_paths)
        if (m_selected.contains(item)) ordered.append(item);
    m_selected = ordered;
    emit selectionChanged();
}

void ScreenshotBackend::selectAll() {
    m_selected = m_paths;
    emit selectionChanged();
}

void ScreenshotBackend::selectIndices(const QVariantList &indices) {
    QSet<int> selectedIndices;
    for (const QVariant &value : indices) {
        bool valid = false;
        const int index = value.toInt(&valid);
        if (valid && index >= 0 && index < m_paths.size()) selectedIndices.insert(index);
    }
    QStringList selected;
    for (int index = 0; index < m_paths.size(); ++index)
        if (selectedIndices.contains(index)) selected.append(m_paths[index]);
    if (selected == m_selected) return;
    m_selected = selected;
    m_anchor = selected.isEmpty() ? QString() : selected.last();
    emit selectionChanged();
}

void ScreenshotBackend::copyPaths() {
    if (!m_selected.isEmpty())
        QGuiApplication::clipboard()->setText(m_selected.join(QLatin1Char('\n')));
}

QString ScreenshotBackend::renameScreenshot(const QString &path, const QString &newName) {
    const QFileInfo source(path);
    if (!m_paths.contains(path) || !source.isFile() || source.isSymLink())
        return QStringLiteral("Screenshot no longer exists.");

    QString name = newName.trimmed();
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')) || name.contains(QLatin1Char('/'))
        || name.contains(QLatin1Char('\\')) || name.contains(QChar::Null))
        return QStringLiteral("Enter a valid screenshot name.");
    const QString suffix = QFileInfo(name).suffix();
    if (suffix.isEmpty()) {
        name += QLatin1Char('.') + source.suffix();
    } else if (suffix.compare(source.suffix(), Qt::CaseInsensitive) != 0) {
        return QStringLiteral("Keep the .%1 extension.").arg(source.suffix());
    }
    if (name == source.fileName()) return {};

    const QFileInfo destination(source.dir().filePath(name));
    if (destination.exists() || destination.isSymLink())
        return QStringLiteral("A file named %1 already exists.").arg(name);
    QFile file(path);
    if (!file.rename(destination.filePath()))
        return QStringLiteral("Cannot rename screenshot: %1").arg(file.errorString());
    refreshFiles(path, destination.filePath());
    return {};
}

void ScreenshotBackend::deleteSelected() {
    setError({});
    if (m_selected.isEmpty()) return;
    const QString transaction = QDir(m_directory).filePath(QStringLiteral(".zhyprbola-trash/%1-%2")
        .arg(QDateTime::currentMSecsSinceEpoch(), 16, 10, QLatin1Char('0'))
        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    if (!QDir().mkpath(transaction)) {
        setError(QStringLiteral("Cannot create undo storage."));
        return;
    }
    QJsonArray names;
    for (const QString &path : m_selected) names.append(QFileInfo(path).fileName());
    // Journal first: a crash between renames remains recoverable with Ctrl+Z.
    QSaveFile manifest(QDir(transaction).filePath(QStringLiteral("manifest.json")));
    const QByteArray json = QJsonDocument(names).toJson();
    if (!manifest.open(QIODevice::WriteOnly) || manifest.write(json) != json.size()
        || !manifest.commit()) {
        QDir(transaction).removeRecursively();
        setError(QStringLiteral("Cannot save undo history; no files deleted."));
        return;
    }
    for (const QString &path : m_selected) {
        if (!m_paths.contains(path)) continue;
        if (!QFile::rename(path, QDir(transaction).filePath(QFileInfo(path).fileName())))
            setError(QStringLiteral("Some images could not be deleted."));
    }
    refresh();
}

void ScreenshotBackend::undo() {
    setError({});
    QDir trash(QDir(m_directory).filePath(QStringLiteral(".zhyprbola-trash")));
    const QStringList transactions = trash.entryList(QDir::Dirs | QDir::NoDotAndDotDot,
        QDir::Name | QDir::Reversed);
    for (const QString &id : transactions) {
        QDir transaction(trash.filePath(id));
        QFile manifest(transaction.filePath(QStringLiteral("manifest.json")));
        if (!manifest.open(QIODevice::ReadOnly)) continue;
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(manifest.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isArray()) continue;
        bool found = false;
        bool conflict = false;
        QStringList restored;
        for (const QJsonValue &entry : document.array()) {
            const QString name = entry.toString();
            if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")
                || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))) continue;
            const QString staged = transaction.filePath(name);
            if (!QFileInfo::exists(staged)) continue;
            found = true;
            const QString destination = QDir(m_directory).filePath(name);
            if (QFileInfo::exists(destination) || !QFile::rename(staged, destination)) {
                conflict = true;
                continue;
            }
            restored.append(destination);
        }
        if (!conflict) {
            QFile::remove(transaction.filePath(QStringLiteral("manifest.json")));
            trash.rmdir(id);
        }
        if (!found) continue;
        refresh();
        m_selected = restored;
        emit selectionChanged();
        if (conflict)
            setError(QStringLiteral("Some files could not be restored. Existing files were kept."));
        return;
    }
}
