import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Clutter from 'gi://Clutter';
import Meta from 'gi://Meta';
import Mtk from 'gi://Mtk';
import Shell from 'gi://Shell';
import St from 'gi://St';
import Pango from 'gi://Pango';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import {AppMenu} from 'resource:///org/gnome/shell/ui/appMenu.js';
import * as BoxPointer from 'resource:///org/gnome/shell/ui/boxpointer.js';
import * as DND from 'resource:///org/gnome/shell/ui/dnd.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';
import * as Keyboard from 'resource:///org/gnome/shell/ui/status/keyboard.js';
import {SoundMenu} from './soundMenu.js';
import {BrightnessMenu} from './brightnessMenu.js';
import {BatteryIndicator, BatteryMenu} from './batteryMenu.js';
import {ScreenshotEdge, ShowDesktopEdge} from './screenshotEdge.js';

const DockPosition = Object.freeze({
    LEFT: 'left',
    RIGHT: 'right',
    TOP: 'top',
    BOTTOM: 'bottom',
});

const DEFAULT_DOCK_POSITION = DockPosition.BOTTOM;
const SHOW_DESKTOP_SIZE = 10;
const SHOW_DESKTOP_KEYBINDING = 'zhyprbola-toggle-desktop';
// Super+O belongs to this extension; the dock's Search button reuses it.
const SUPER_O_SEARCH_UUID = 'super-o-search@codex.local';

const DOCK_CONFIG = Object.freeze({
    iconSize: 16,
    buttonSize: 27,
    groupSpacing: 4,
    padding: 4,
});
// Auto-hide reveals the dock on a second push into its screen edge, so the
// first touch leaves controls at a window's edge usable. Any push counts,
// whatever its speed or angle, unlike GNOME's hot-corner pressure.
const DOCK_AUTOHIDE = Object.freeze({
    pushPause: 150, // ms without pushing that separates two pushes
    pushTimeout: 1000, // ms to push again
    hideDelay: 500, // ms after the pointer leaves
    checkInterval: 100, // ms
    duration: 200, // ms slide
});
const QUICK_MENU_CONFIG = Object.freeze({
    maxColumns: 5,
});

const DOCK_GROUPS = ['apps', 'running', 'zhyprbola'];
const DEFAULT_ENABLED_DOCK_GROUPS = ['zhyprbola', 'running'];
const DEFAULT_DOCK_GROUP_ORDER = ['apps', 'running', 'zhyprbola'];
const DOCK_COMPONENTS = [
    ['workspaces', 'Workspaces'],
    ['search', 'Search'],
    ['date-display', 'Date'],
    ['time-display', 'Time'],
    ['key-count', 'Daily Key Count'],
    ['settings', 'Zhyprbola settings'],
    ['bluetooth', 'Bluetooth'],
    ['wifi', 'Wi-Fi'],
    ['clock', 'Clock'],
    ['weather', 'Weather'],
    ['key-visualizer', 'Key Visualizer'],
    ['system-status', 'System Status'],
    ['audio-spectrum', 'Audio Spectrum'],
    ['music', 'Music Player'],
    ['sound', 'Sound'],
    ['brightness', 'Brightness'],
    ['battery', 'Battery'],
    ['todo', 'Tasks'],
    ['note', 'Note'],
    ['calendar', 'Calendar'],
    ['input-source', 'Input Source'],
    ['power', 'Power'],
    ['components', 'Components'],
    ['radial-spectrum', 'Radial Spectrum'],
];
const INLINE_DOCK_COMPONENTS = ['workspaces', 'date-display', 'time-display', 'key-count'];
const WORKSPACE_PAGER = Object.freeze({cellSize: 16, activeExtra: 12, dotSize: 6});
const KEY_COUNT_ITEM_LENGTH = 124;
const KEY_COUNT_STAT_KEYS = Object.freeze([
    'today', '7-days', '15-days', 'month', '3-months', '6-months', 'year',
    'best-day', 'all',
]);
const DEFAULT_PINNED_APPS = [
    ['google-chrome.desktop', 'com.google.Chrome.desktop', 'chromium.desktop'],
    ['org.gnome.Terminal.desktop', 'org.gnome.Console.desktop', 'kgx.desktop',
        'kitty.desktop'],
    ['org.gnome.TextEditor.desktop', 'org.gnome.gedit.desktop', 'xpad.desktop'],
    ['code.desktop', 'code-oss.desktop'],
];
const THEMES = [
    {name: 'current', wallpaper: '1.png', iconColor: '#875a82'},
    {name: 'white', wallpaper: '2.png', iconColor: '#467b9d'},
    {name: 'white-sky', wallpaper: '3.png', iconColor: '#1e73e7'},
    {name: 'forest', wallpaper: '4.png', iconColor: '#477f6d'},
    // Dock keeps iconColor; popups use One Half Dark terminal colors.
    {name: 'one-half-gray', wallpaper: '5.png', iconColor: '#68717d',
        menuSurface: '#282c34', menuAccent: '#dcdfe4'},
    {name: 'red', wallpaper: '6.png', iconColor: '#b83252'},
    {name: 'mauve', wallpaper: '7.png', iconColor: '#be345f'},
    {name: 'silver-dawn', wallpaper: '8.png', iconColor: '#6275a6'},
];

function menuSurface(theme) {
    return theme.menuSurface ?? '#fafcfd';
}

function menuAccent(theme) {
    return theme.menuAccent ?? theme.iconColor;
}

const PANEL_TITLES = Object.freeze({
    screenshots: 'Zhyprbola Screenshots',
    bluetooth: 'Zhyprbola Bluetooth',
    wifi: 'Zhyprbola Wi-Fi',
    clock: 'Zhyprbola Clock',
    weather: 'Zhyprbola Weather',
    'clock-weather': 'Zhyprbola Clock & Weather',
    'key-visualizer': 'Zhyprbola Key Visualizer',
    'system-status': 'Zhyprbola System Status',
    'audio-spectrum': 'Zhyprbola Audio Spectrum',
    'radial-spectrum': 'Zhyprbola Radial Spectrum',
    music: 'Zhyprbola Music Player',
    sound: 'Zhyprbola Sound',
    battery: 'Zhyprbola Battery',
    todo: 'Zhyprbola Tasks',
    note: 'Zhyprbola Note',
    calendar: 'Zhyprbola Calendar',
    settings: 'Zhyprbola Settings',
});

// Expand the retired component in place, retaining its saved region or menu.
function splitClockWeather(items) {
    return (Array.isArray(items) ? items : []).flatMap(key =>
        key === 'clock-weather' ? ['clock', 'weather'] : [key]);
}

function normalizedDockLayout(saved, fallback) {
    if (!Array.isArray(saved?.regions) || saved.regions.length !== 3)
        return fallback;
    const known = new Set([...DOCK_COMPONENTS.map(([name]) => name), 'apps', 'running']);
    const seen = new Set();
    const take = (values, zone) => splitClockWeather(values).filter(key => {
        if (!known.has(key) || seen.has(key) || (zone !== 'region' && key === 'settings') ||
            (zone === 'quick' && ['apps', 'running', 'settings', 'components', ...INLINE_DOCK_COMPONENTS].includes(key)))
            return false;
        seen.add(key);
        return true;
    });
    const regions = saved.regions.map(items => take(items, 'region'));
    const hidden = take(saved.hidden, 'hidden');
    const quick = take(saved.quick, 'quick');
    fallback.regions.forEach((items, index) => regions[index].push(...take(items, 'region')));
    hidden.push(...take(fallback.hidden, 'hidden'));
    quick.push(...take(fallback.quick, 'quick'));
    return {version: 1, regions, hidden, quick};
}

class ClickOnlyPopupMenuManager extends PopupMenu.PopupMenuManager {
    _changeMenu() {
        // GNOME calls this on hover and focus changes. Dock menus are opened
        // explicitly by their button handlers, so neither should switch menus.
    }
}

export default class ZhyprbolaExtension extends Extension {
    enable() {
        this._disabling = false;
        this._connectionNames = {wifi: '', bluetooth: ''};
        this._connectionStates = {
            wifi: {enabled: null, strength: null},
            bluetooth: {enabled: null},
        };
        this._connectionLengths = {};
        this._connectionCancellable = new Gio.Cancellable();
        this._connectionRefreshPending = false;
        this._connectionRefreshQueued = false;
        this._dockInteractions = new Set();
        this._dockRebuildPending = false;
        this._dock = null;
        this._showDesktopButton = null;
        this._showDesktopEdge = null;
        this._showDesktopKeybindingRegistered = false;
        this._keybindingSettings = null;
        this._appMenu = null;
        this._appMenuApp = null;
        this._soundMenu = null;
        this._keyCountMenu = null;
        this._keyCountStatLabels = null;
        this._keyCountStatKey = 'today';
        this._brightnessMenu = null;
        this._batteryMenu = null;
        this._desktopWindows = new Map();
        this._layoutIdleId = 0;
        this._panelGeometryLaterId = 0;
        this._appRefreshId = 0;
        this._wallpaperRefreshId = 0;
        this._settingsPlacementId = 0;
        this._edgePlacementId = 0;
        this._edgeProcess = null;
        this._settingsSyncId = 0;
        this._settingsMonitor = null;
        this._panelRequestId = 0;
        this._panelRequestPollId = 0;
        this._panelRequestMonitor = null;
        this._pendingPanels = new Set();
        this._lastFocusedWindow = global.display.focus_window;
        this._windowBeforeSettings = null;
        this._panelIconSources = new Map();
        this._panelGicons = new Map();
        this._inputSourceMenu = null;
        this._inputSourceButton = null;
        this._inputSourceLabel = null;
        this._inputSourceMenuCloseId = 0;
        this._runningOrder = new Map();
        this._nextRunningOrder = 0;
        this._keyCountProcess = null;
        this._keyCountStream = null;
        this._keyCountCancellable = null;
        this._keyCountSaveId = 0;
        this._keyCountStageId = 0;
        this._keyCountReady = false;
        this._keyCountPressed = new Set();
        this._keyCountGrantProcess = null;
        this._keyCountAccessMessage = null;
        this._keyCountRetryId = 0;
        this._themePath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'theme']);
        this._dockPositionPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-position']);
        this._dockBgOpacityPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-bg-opacity']);
        this._dockUngroupWindowsPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-ungroup-windows']);
        this._dockAutohidePath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-autohide']);
        this._useWallpaperPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'use-wallpaper']);
        this._edgeEnabledPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'edge-spectrum-enabled']);
        this._edgePositionPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'edge-spectrum-position']);
        this._edgeSizePath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'edge-spectrum-size']);
        this._edgeAbovePath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'edge-spectrum-above']);
        this._edgeStickyPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'edge-spectrum-sticky']);
        this._dockGroupsPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-groups']);
        this._dockGroupOrderPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-group-order']);
        this._dockLayoutPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-layout']);
        this._dockComponentsPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'dock-components']);
        this._dateTimePath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'date-time']);
        this._keyCountPath = GLib.build_filenamev([
            GLib.get_user_state_dir(), 'zhyprbola', 'key-count.json']);
        this._pinnedAppsPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'pinned-apps']);
        this._panelRequestPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'panel-request']);
        this._connectionRefreshPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'connection-refresh']);
        this._settingsSectionRequestPath = GLib.build_filenamev([
            GLib.get_user_config_dir(), 'zhyprbola', 'settings-section-request']);
        this._themeName = this._readTheme();
        this._dockPosition = this._readDockPosition();
        this._dockBgOpacity = this._readDockBgOpacity();
        this._dockUngroupWindows = this._readDockUngroupWindows();
        this._dockAutohide = this._readDockAutohide();
        this._dockRevealed = !this._dockAutohide;
        this._useWallpaper = this._readUseWallpaper();
        this._edgeEnabled = this._readEdgeEnabled();
        this._edgePosition = this._readEdgePosition();
        this._dockGroups = this._readDockGroups();
        this._dockGroupOrder = this._readDockGroupOrder();
        this._dockComponents = this._readDockComponents();
        this._dockLayout = this._readDockLayout(this._dockComponents);
        this._dockComponents = this._componentsForLayout(this._dockLayout);
        this._dateTimeSettings = this._readDateTimeSettings();
        this._loadKeyCount();
        this._pinnedApps = this._readPinnedApps();
        this._panelRequest = this._readPanelRequest();
        this._connectionRefreshToken = this._readConnectionRefreshToken();
        this._appSystem = Shell.AppSystem.get_default();
        this._windowTracker = Shell.WindowTracker.get_default();
        this._backgroundSettings = new Gio.Settings({
            schema_id: 'org.gnome.desktop.background',
        });
        this._inputSourceSettings = new Gio.Settings({
            schema_id: 'org.gnome.desktop.input-sources',
        });
        this._inputSourceManager = Keyboard.getInputSourceManager?.() ?? null;
        this._inputSourcePath = GLib.build_filenamev([
            GLib.get_user_runtime_dir(), 'zhyprbola', 'input-source']);
        this._publishedInputSource = null;

        this._createDock();
        this._startKeyCounter();
        this._refreshConnections();
        this._connectionTimerId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 5, () => {
            this._refreshConnections();
            return GLib.SOURCE_CONTINUE;
        });
        this._registerShowDesktopKeybinding();
        this._screenshotEdge = new ScreenshotEdge(() => Gio.Subprocess.new(
            ['bash', GLib.build_filenamev([this.path, 'panel-command.sh']), 'screenshots', '--resident'],
            Gio.SubprocessFlags.NONE),
            () => (THEMES.find(theme => theme.name === this._themeName) ?? THEMES[0]).iconColor,
            () => this._dockPosition, () => this._dockEdgeOffset());
        this._showDesktopEdge = new ShowDesktopEdge(() => this._toggleDesktop(),
            () => (THEMES.find(theme => theme.name === this._themeName) ?? THEMES[0]).iconColor,
            () => this._dockPosition, () => this._dockEdgeOffset());
        this._updateShowDesktopState();
        this._dateTimeTimerId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, () => {
            this._refreshDateTimeLabels();
            this._ensureCurrentKeyCountDate();
            return GLib.SOURCE_CONTINUE;
        });
        this._applyDockPosition();
        this._applyTheme();
        this._applyWallpaper(true);
        this._watchSettings();
        this._startPanelRequestPolling();
        this._startEdgeSpectrum();
        this._watchEdgeMenu();

        this._appSystem.connectObject('app-state-changed',
            () => this._queueAppRefresh(), this);
        this._windowTracker.connectObject('tracked-windows-changed',
            () => this._queueAppRefresh(), this);

        global.display.connectObject(
            'workareas-changed', () => this._queueLayout(),
            'window-created', (_display, window) => {
                this._pinKeyVisualizer(window);
                this._queueAppRefresh();
            },
            'notify::focus-window', () => {
                const focused = global.display.focus_window;
                // Clicking a launcher in Settings gives Settings focus first.
                if (focused?.get_title() === PANEL_TITLES.settings)
                    this._windowBeforeSettings = this._lastFocusedWindow;
                else if (focused)
                    this._windowBeforeSettings = null;
                if (focused)
                    this._lastFocusedWindow = focused;
                this._updateShowDesktopState();
                this._queueAppRefresh();
            }, this);
        this._watchWorkspaces();
        for (const window of global.display.list_all_windows())
            this._pinKeyVisualizer(window);
        Main.layoutManager.connectObject('monitors-changed', () => {
            this._screenshotEdge?.layout();
            this._showDesktopEdge?.layout();
            this._queueLayout();
            this._restartEdgeSpectrum();
        }, this);
        this._inputSourceSettings.connectObject(
            'changed::current', () => this._queueInputSourceRefresh(),
            'changed::sources', () => this._queueInputSourceRefresh(), this);
        try {
            this._inputSourceManager?.connectObject(
                'current-source-changed', () => this._queueInputSourceRefresh(),
                'sources-changed', () => this._queueInputSourceRefresh(), this);
        } catch (error) {
            logError(error, 'Failed to watch GNOME input source manager');
        }
        this._publishInputSource();
    }

    disable() {
        this._disabling = true;
        this._stopKeyCounter();
        this._connectionCancellable?.cancel();
        if (this._connectionTimerId) {
            GLib.source_remove(this._connectionTimerId);
            this._connectionTimerId = 0;
        }
        this._unregisterShowDesktopKeybinding();
        this._screenshotEdge?.destroy();
        this._screenshotEdge = null;
        this._showDesktopEdge?.destroy();
        this._showDesktopEdge = null;
        global.display.disconnectObject(this);
        for (const window of this._keyVisualizerTitleWatches ?? [])
            window.disconnectObject(this);
        this._keyVisualizerTitleWatches?.clear();
        global.workspace_manager.disconnectObject(this);
        Main.layoutManager.disconnectObject(this);
        this._appSystem.disconnectObject(this);
        this._windowTracker.disconnectObject(this);
        this._inputSourceSettings.disconnectObject(this);
        this._inputSourceManager?.disconnectObject?.(this);
        GLib.unlink(this._inputSourcePath);
        if (this._dateTimeTimerId) {
            GLib.source_remove(this._dateTimeTimerId);
            this._dateTimeTimerId = 0;
        }

        if (this._layoutIdleId) {
            GLib.source_remove(this._layoutIdleId);
            this._layoutIdleId = 0;
        }
        if (this._appRefreshId) {
            GLib.source_remove(this._appRefreshId);
            this._appRefreshId = 0;
        }
        if (this._inputSourceMenuCloseId) {
            GLib.source_remove(this._inputSourceMenuCloseId);
            this._inputSourceMenuCloseId = 0;
        }

        this._cancelWallpaperRefresh();
        if (this._settingsPlacementId) {
            GLib.source_remove(this._settingsPlacementId);
            this._settingsPlacementId = 0;
        }
        this._unwatchEdgeMenu();
        this._stopEdgeSpectrum();
        if (this._settingsSyncId) {
            GLib.source_remove(this._settingsSyncId);
            this._settingsSyncId = 0;
        }
        this._settingsMonitor?.cancel();
        this._settingsMonitor = null;
        if (this._panelRequestId) {
            GLib.source_remove(this._panelRequestId);
            this._panelRequestId = 0;
        }
        if (this._panelRequestPollId) {
            GLib.source_remove(this._panelRequestPollId);
            this._panelRequestPollId = 0;
        }
        this._panelRequestMonitor?.cancel();
        this._panelRequestMonitor = null;
        this._restoreDesktopWindows();
        this._destroyDock();
        this._appSystem = null;
        this._windowTracker = null;
        this._backgroundSettings = null;
        this._inputSourceSettings = null;
        this._inputSourceManager = null;
        this._panelIconSources = null;
        this._panelGicons = null;
        this._runningOrder = null;
        this._windowOrderFallbackIds = null;
        this._nextWindowOrderFallbackId = 0;
        this._lastFocusedWindow = null;
        this._windowBeforeSettings = null;
    }

    _registerShowDesktopKeybinding() {
        this._keybindingSettings = this.getSettings();
        Main.wm.addKeybinding(
            SHOW_DESKTOP_KEYBINDING,
            this._keybindingSettings,
            Meta.KeyBindingFlags.IGNORE_AUTOREPEAT,
            Shell.ActionMode.NORMAL,
            () => this._toggleDesktop());
        this._showDesktopKeybindingRegistered = true;
    }

    _unregisterShowDesktopKeybinding() {
        if (!this._showDesktopKeybindingRegistered)
            return;

        Main.wm.removeKeybinding(SHOW_DESKTOP_KEYBINDING);
        this._showDesktopKeybindingRegistered = false;
        this._keybindingSettings = null;
    }

    _createDock() {
        const vertical = [DockPosition.LEFT, DockPosition.RIGHT].includes(this._dockPosition);
        this._dock = new St.BoxLayout({
            style_class: `zhyprbola-dock zhyprbola-dock-${this._dockPosition}`,
            style: 'spacing: 0;',
            vertical,
            reactive: true,
            track_hover: true,
        });
        if (vertical)
            this._dock.add_style_class_name('zhyprbola-dock-vertical');

        this._dockGroupsByName = new Map();
        this._dockRegions = new Map();
        this._dockItems = new Map();
        this._dockRenderState = new Map();
        this._panelIcons = new Map();
        this._dateTimeLabels = new Map();
        this._keyCountLabels = new Set();
        this._workspaceIndicators = new Set();
        this._menuManager = new ClickOnlyPopupMenuManager(this._dock);
        // Groups only cover their icons. The dock catches releases in the
        // margin around a group so a drop near the draft slot still snaps in.
        this._dock._delegate = {
            handleDragOver: source => {
                const target = this._dockDragSnapTarget(source);
                if (!target || !this._previewDockItemDrag(target.groupName, target.group, source,
                    target.position))
                    return DND.DragMotionResult.CONTINUE;
                return DND.DragMotionResult.MOVE_DROP;
            },
            acceptDrop: source => {
                const target = this._dockDragSnapTarget(source);
                return !!target && this._dropDockItem(target.groupName, target.group, source,
                    target.position);
            },
        };
        for (const name of this._regionNames()) {
            const region = new St.Widget({
                style_class: `zhyprbola-dock-region zhyprbola-dock-region-${name}`,
            });
            this._dock.add_child(region);
            this._dockRegions.set(name, region);
            if (!this._dockLayout && !this._dockGroups.includes(name))
                continue;

            const group = new St.BoxLayout({
                style_class: `zhyprbola-dock-group zhyprbola-dock-group-${name}`,
                vertical,
                reactive: true,
            });
            if (this._dockLayout || name === 'apps' || name === 'running') {
                group._delegate = {
                    handleDragOver: (source, _actor, x, y) => {
                        if (!this._previewDockItemDrag(source?.groupName ?? name, group, source,
                            vertical ? y : x))
                            return DND.DragMotionResult.CONTINUE;
                        return DND.DragMotionResult.MOVE_DROP;
                    },
                    acceptDrop: (source, _actor, x, y) =>
                        this._dropDockItem(source?.groupName ?? name, group, source,
                            vertical ? y : x),
                };
            }
            region.add_child(group);
            this._dockGroupsByName.set(name, group);
        }

        this._createComponentButtons();
        this._refreshAppGroups();

        Main.layoutManager.addChrome(this._dock, {
            affectsStruts: !this._dockAutohide,
            trackFullscreen: true,
        });
        this._showDesktopButton = new St.Button({
            style_class: 'zhyprbola-show-desktop',
            reactive: true,
            can_focus: true,
            track_hover: true,
            accessible_name: 'Show desktop / Restore windows',
        });
        this._showDesktopButton.connect('clicked', () => this._toggleDesktop());
        this._updateShowDesktopState();
        Main.layoutManager.addChrome(this._showDesktopButton, {
            affectsStruts: false,
            trackFullscreen: true,
        });
        this._dockRevealed = !this._dockAutohide;
        this._applyDockReveal(0);
        this._layoutDock();
    }

    _dockEdgeOffset() {
        return this._dockRevealed ? DOCK_CONFIG.buttonSize : 0;
    }

    // Hidden: slide the dock and its corner button just past the screen edge.
    _applyDockReveal(duration) {
        const vertical = [DockPosition.LEFT, DockPosition.RIGHT].includes(this._dockPosition);
        const sign = [DockPosition.LEFT, DockPosition.TOP].includes(this._dockPosition) ? -1 : 1;
        const property = vertical ? 'translation_x' : 'translation_y';
        const value = this._dockRevealed ? 0 : sign * DOCK_CONFIG.buttonSize;
        for (const actor of [this._dock, this._showDesktopButton]) {
            if (!actor)
                continue;
            if (duration > 0) {
                actor.ease({[property]: value, duration,
                    mode: Clutter.AnimationMode.EASE_OUT_QUAD});
            } else {
                actor.remove_all_transitions();
                actor[property] = value;
            }
        }
        this._screenshotEdge?.layout({duration});
        this._showDesktopEdge?.layout({duration});
    }

    _updateDockBarrier() {
        const monitor = Main.layoutManager.primaryMonitor;
        let geometry = null;
        if (this._dockAutohide && this._dock && monitor) {
            const {x, y, width, height} = monitor;
            geometry = {
                [DockPosition.BOTTOM]: {x1: x, x2: x + width, y1: y + height, y2: y + height,
                    directions: Meta.BarrierDirection.NEGATIVE_Y},
                [DockPosition.TOP]: {x1: x, x2: x + width, y1: y, y2: y,
                    directions: Meta.BarrierDirection.POSITIVE_Y},
                [DockPosition.LEFT]: {x1: x, x2: x, y1: y, y2: y + height,
                    directions: Meta.BarrierDirection.POSITIVE_X},
                [DockPosition.RIGHT]: {x1: x + width, x2: x + width, y1: y, y2: y + height,
                    directions: Meta.BarrierDirection.NEGATIVE_X},
            }[this._dockPosition] ?? null;
        }
        const key = geometry ? JSON.stringify(geometry) : '';
        if (key === (this._dockBarrierKey ?? ''))
            return;
        this._destroyDockBarrier();
        if (!geometry)
            return;
        try {
            this._dockBarrier = new Meta.Barrier({backend: global.backend, ...geometry});
            this._dockBarrier.connect('hit', (barrier, event) => {
                // Once revealed, let the pointer through to a neighbouring monitor.
                if (this._dockRevealed)
                    barrier.release(event);
                else
                    this._pushDockEdge(event.time);
            });
            this._dockBarrier.connect('left', () => (this._dockEdgePushTime = null));
            this._dockBarrierKey = key;
        } catch (error) {
            logError(error, 'Failed to create the dock auto-hide barrier');
            this._destroyDockBarrier();
        }
    }

    _destroyDockBarrier() {
        this._dockEdgePushTime = null;
        this._dockBarrier?.destroy();
        this._dockBarrier = null;
        this._dockBarrierKey = '';
    }

    // One push reports many hits; a short pause between hits starts another.
    _pushDockEdge(time) {
        const pause = time - (this._dockEdgePushTime ?? -Infinity);
        this._dockEdgePushTime = time;
        if (pause < DOCK_AUTOHIDE.pushPause || pause > DOCK_AUTOHIDE.pushTimeout)
            return;
        const modes = Shell.ActionMode.NORMAL | Shell.ActionMode.OVERVIEW;
        if (!(Main.actionMode & modes) || Main.layoutManager.primaryMonitor?.inFullscreen)
            return;
        this._dockEdgePushTime = null;
        this._revealDock();
    }

    _revealDock() {
        if (!this._dockAutohide || !this._dock)
            return;
        this._dockLastActive = GLib.get_monotonic_time();
        if (!this._dockRevealed) {
            this._dockRevealed = true;
            this._applyDockReveal(DOCK_AUTOHIDE.duration);
        }
        if (this._dockHideWatchId)
            return;
        this._dockHideWatchId = GLib.timeout_add(GLib.PRIORITY_DEFAULT,
            DOCK_AUTOHIDE.checkInterval, () => {
                if (!this._dock || !this._dockAutohide || !this._dockRevealed) {
                    this._dockHideWatchId = 0;
                    return GLib.SOURCE_REMOVE;
                }
                const now = GLib.get_monotonic_time();
                if (this._dockKeepsRevealed()) {
                    this._dockLastActive = now;
                    return GLib.SOURCE_CONTINUE;
                }
                if (now - this._dockLastActive < DOCK_AUTOHIDE.hideDelay * 1000)
                    return GLib.SOURCE_CONTINUE;
                this._dockHideWatchId = 0;
                this._dockRevealed = false;
                this._applyDockReveal(DOCK_AUTOHIDE.duration);
                return GLib.SOURCE_REMOVE;
            });
    }

    // Stay out while the pointer is on the dock or a handle it pushed, a dock
    // menu is open, or a dock item is pressed or dragged.
    _dockKeepsRevealed() {
        if (this._dockInteractions.size > 0 || this._menuManager?.activeMenu)
            return true;
        const [px, py] = global.get_pointer();
        return [this._dock, this._showDesktopButton, this._screenshotEdge?.actor,
            this._showDesktopEdge?.actor].some(actor => {
            if (!actor?.visible)
                return false;
            const [x, y] = actor.get_transformed_position();
            const [width, height] = actor.get_transformed_size();
            return px >= x && px < x + width && py >= y && py < y + height;
        });
    }

    _isComponentWindow(window) {
        const title = window.get_title() ?? '';
        const wmClass = window.get_wm_class() ?? '';
        return title.startsWith('Zhyprbola ') || /zhyprbola/i.test(wmClass);
    }

    // Typed keys stay visible while switching workspaces.
    _pinKeyVisualizer(window) {
        if (!window || this._keyVisualizerTitleWatches?.has(window) ||
            this._stickKeyVisualizer(window))
            return;
        // Wayland windows can be created before Qt sends their title or app id.
        this._keyVisualizerTitleWatches ??= new Set();
        this._keyVisualizerTitleWatches.add(window);
        const unwatch = () => {
            window.disconnectObject(this);
            this._keyVisualizerTitleWatches.delete(window);
        };
        const retry = () => {
            if (this._stickKeyVisualizer(window))
                unwatch();
        };
        window.connectObject(
            'notify::title', retry,
            'shown', () => {
                retry();
                if (this._keyVisualizerTitleWatches.has(window) &&
                    !this._isComponentWindow(window))
                    unwatch();
            },
            'unmanaged', unwatch, this);
    }

    _stickKeyVisualizer(window) {
        if (window.get_title() !== PANEL_TITLES['key-visualizer'])
            return false;
        if (!window.is_on_all_workspaces())
            window.stick();
        return true;
    }

    _setPanelAnimationTarget(window) {
        const title = window.get_title();
        const panelName = Object.keys(PANEL_TITLES).find(name =>
            PANEL_TITLES[name] === title) ?? (title === 'Zhyprbola Panel' ? 'bluetooth' : null);
        // Screenshots has its own resident show/hide lifecycle.
        if (!this._dock || !panelName || panelName === 'screenshots')
            return;

        const buttons = this._dockButtons();
        const inComponentRegion = this._dockComponents.visible.includes(panelName);
        const source = buttons.find(button => button._panelName === panelName)
            ?? (inComponentRegion ? this._componentOverflow(panelName) : null)
            ?? buttons.find(button => button._panelName === 'components')
            ?? buttons.find(button => button._panelName === 'settings');
        if (!source) {
            this._setDesktopAnimationTarget(window);
            return;
        }

        const [x, y] = source.get_transformed_position();
        const [width, height] = source.get_transformed_size();
        if (width <= 0 || height <= 0) {
            this._setDesktopAnimationTarget(window);
            return;
        }
        window.set_icon_geometry(new Mtk.Rectangle({
            x: Math.round(x),
            y: Math.round(y),
            width: Math.max(1, Math.round(width)),
            height: Math.max(1, Math.round(height)),
        }));
    }

    _queuePanelAnimationTargets() {
        if (this._panelGeometryLaterId || !this._dock || this._disabling)
            return;
        // St allocates buttons after layout. Read their final stage coordinates
        // before painting, also covering windows minimized by their QML button.
        this._panelGeometryLaterId = global.compositor.get_laters().add(
            Meta.LaterType.BEFORE_REDRAW, () => {
                this._panelGeometryLaterId = 0;
                for (const window of global.display.list_all_windows())
                    this._setPanelAnimationTarget(window);
                return GLib.SOURCE_REMOVE;
            });
    }

    _setDesktopAnimationTarget(window) {
        if (!this._dock)
            return;

        const [x, y] = this._dock.get_transformed_position();
        const [width, height] = this._dock.get_transformed_size();
        if (width <= 0 || height <= 0)
            return;

        // Shell uses icon geometry for its minimize and restore animations.
        // Use a small target at the dock's actual center on any screen edge.
        window.set_icon_geometry(new Mtk.Rectangle({
            x: Math.round(x + width / 2),
            y: Math.round(y + height / 2),
            width: 1,
            height: 1,
        }));
    }

    _toggleDesktop() {
        const windows = global.display.list_all_windows();
        const workspace = global.workspace_manager.get_active_workspace();
        const targets = global.display.sort_windows_by_stacking(windows.filter(window =>
            !this._isComponentWindow(window) && !window.minimized &&
            window.can_minimize() && window.located_on_workspace(workspace)));
        // Visible windows take priority over an earlier hide operation. A
        // partially restored desktop must not require two clicks to hide again.
        if (targets.length === 0) {
            this._restoreDesktopWindows(workspace);
            return;
        }

        const focused = global.display.focus_window;
        this._desktopWindows.set(workspace, {
            // Each hide is a fresh snapshot. Windows that were already minimized,
            // including ones left hidden by an earlier round, must stay minimized
            // when this snapshot is restored.
            ids: targets.map(window => window.get_stable_sequence()),
            focusedId: focused?.get_stable_sequence(),
        });
        for (const window of targets) {
            this._setDesktopAnimationTarget(window);
            window.minimize();
        }
        this._updateShowDesktopState();
    }

    _updateShowDesktopState() {
        if (!this._showDesktopButton && !this._showDesktopEdge)
            return;
        const workspace = global.workspace_manager.get_active_workspace();
        const savedIds = new Set(this._desktopWindows.get(workspace)?.ids ?? []);
        const hidden = global.display.list_all_windows().some(window =>
            savedIds.has(window.get_stable_sequence()) && window.minimized &&
            window.located_on_workspace(workspace));
        if (hidden)
            this._showDesktopButton?.add_style_pseudo_class('checked');
        else
            this._showDesktopButton?.remove_style_pseudo_class('checked');
        this._showDesktopEdge?.setChecked(hidden);
    }

    _restoreDesktopWindows(workspace = null) {
        // Resolve live windows by ID so closed windows cannot leave stale objects.
        const live = new Map(global.display.list_all_windows()
            .map(window => [window.get_stable_sequence(), window]));
        const activeWorkspace = global.workspace_manager.get_active_workspace();
        let restoreFocus = null;
        for (const [savedWorkspace, saved] of this._desktopWindows) {
            if (workspace && savedWorkspace !== workspace)
                continue;
            this._desktopWindows.delete(savedWorkspace);
            for (const id of saved.ids) {
                const window = live.get(id);
                if (!window || this._isComponentWindow(window) || !window.minimized ||
                    (workspace && !window.located_on_workspace(workspace)))
                    continue;
                this._setDesktopAnimationTarget(window);
                window.unminimize();
                if (id === saved.focusedId && window.located_on_workspace(activeWorkspace))
                    restoreFocus = window;
            }
        }
        restoreFocus?.activate(global.get_current_time());
        this._updateShowDesktopState();
    }

    _regionNames() {
        return this._dockLayout ? ['region-1', 'region-2', 'region-3'] : this._dockGroupOrder;
    }

    _readDockLayout(components, groups = this._dockGroups, order = this._dockGroupOrder) {
        const hidden = [...components.hidden];
        const regions = order.map(name => {
            if (name === 'zhyprbola') return [...components.visible];
            if (groups.includes(name)) return [name];
            hidden.push(name);
            return [];
        });
        const fallback = {version: 1, regions, hidden, quick: [...components.quick]};
        try {
            const [, contents] = GLib.file_get_contents(this._dockLayoutPath);
            return normalizedDockLayout(JSON.parse(new TextDecoder().decode(contents)), fallback);
        } catch (_) {
            return fallback;
        }
    }

    _componentsForLayout(layout) {
        return {visible: layout.regions.flat().filter(key => !['apps', 'running'].includes(key)),
            hidden: layout.hidden, quick: layout.quick};
    }

    _componentItem(name) {
        return {name, label: new Map(DOCK_COMPONENTS).get(name),
            kind: name === 'input-source' ? 'input-source'
                : name === 'workspaces' ? 'workspaces'
                : ['date-display', 'time-display'].includes(name) ? 'date-time'
                : name === 'key-count' ? 'key-count' : 'panel'};
    }

    _composeDockRegions() {
        if (!this._dockLayout) return;
        this._dockLayout.regions.forEach((items, index) => {
            this._dockItems.set(`region-${index + 1}`, items.flatMap(name =>
                ['apps', 'running'].includes(name)
                    ? (this._dockItems.get(name) ?? []).map(item => ({...item, appGroup: name}))
                    : [this._componentItem(name)]));
        });
    }

    _dockButtons() {
        return [...this._dockGroupsByName.values()].flatMap(group => group.get_children());
    }

    _componentOverflow(name) {
        const index = this._dockLayout?.regions.findIndex(items => items.includes(name));
        const group = this._dockGroupsByName.get(index >= 0 ? `region-${index + 1}` : 'zhyprbola');
        return group?.get_children().find(button => button._dockOverflow);
    }

    _trackComponentButton(button) {
        const delegate = {button, destroyed: false, dragging: false};
        button.connect('notify::pressed', () => this._trackDockInteraction(delegate));
        button.connect('destroy', () => {
            delegate.destroyed = true;
            this._dockInteractions.delete(delegate);
            for (const key of ['_soundMenu', '_brightnessMenu', '_batteryMenu', '_keyCountMenu',
                '_inputSourceMenu', '_quickMenu', '_powerMenu']) {
                if (this[key]?.sourceActor === button) {
                    this[key].destroy();
                    this[key] = null;
                    if (key === '_keyCountMenu') this._keyCountStatLabels = null;
                }
            }
            if (this._inputSourceButton === button) {
                this._inputSourceButton = null;
                this._inputSourceLabel = null;
            }
        });
        return button;
    }

    _createComponentButtons() {
        if (this._dockLayout) {
            this._composeDockRegions();
            return;
        }
        const group = this._dockGroupsByName.get('zhyprbola');
        if (!group)
            return;

        const labels = new Map(DOCK_COMPONENTS);
        this._dockItems.set('zhyprbola', this._dockComponents.visible.map(name => ({
            kind: name === 'input-source' ? 'input-source'
                : name === 'workspaces' ? 'workspaces'
                : name === 'date-display' || name === 'time-display' ? 'date-time'
                    : name === 'key-count' ? 'key-count' : 'panel',
            name,
            label: labels.get(name),
        })));
    }

    _pinnedShellApps() {
        const entries = this._pinnedApps
            ? this._pinnedApps.map(id => [id]) : DEFAULT_PINNED_APPS;
        const apps = [];
        const ids = new Set();
        for (const candidates of entries) {
            const app = candidates.map(id => this._appSystem.lookup_app(id))
                .find(candidate => candidate);
            if (app && !ids.has(app.get_id())) {
                apps.push(app);
                ids.add(app.get_id());
            }
        }
        return apps;
    }

    _createAppButton(item, groupName) {
        const {app} = item;
        const content = new St.Widget({
            width: DOCK_CONFIG.buttonSize,
            height: DOCK_CONFIG.buttonSize,
            layout_manager: new Clutter.FixedLayout(),
        });
        const iconX = this._dockPosition === DockPosition.LEFT ? 5 : 6;
        const iconY = this._dockPosition === DockPosition.TOP ? 5 : 6;
        const icon = new St.Icon({
            gicon: app.get_icon(),
            icon_size: DOCK_CONFIG.iconSize,
            style_class: 'zhyprbola-dock-app-icon',
            x: iconX,
            y: iconY,
        });
        content.add_child(icon);
        const indicator = new St.Widget({
            style_class: 'zhyprbola-dock-app-indicator',
        });
        content.add_child(indicator);
        const button = new St.Button({
            style_class: 'zhyprbola-dock-app-button',
            button_mask: St.ButtonMask.ONE,
            child: content,
            can_focus: true,
            reactive: true,
            track_hover: true,
            accessible_name: item.label,
        });
        button.connect('clicked', () => {
            const current = button._delegate.item;
            current.window ? this._activateWindow(current.window)
                : this._activateApp(current.app);
        });
        const key = this._itemOrderKey(item);
        button._delegate = {
            groupName,
            key,
            button,
            item,
            indicator,
            destroyed: false,
            dragging: false,
            dragActor: null,
            dropAccepted: false,
            originalIndex: -1,
            getDragActor: () => {
                const actor = new St.Icon({
                    gicon: button._delegate.item.app.get_icon(),
                    icon_size: DOCK_CONFIG.iconSize,
                    style_class: 'zhyprbola-dock-app-icon',
                });
                button._delegate.dragActor = actor;
                actor.connect('destroy', () => { button._delegate.dragActor = null; });
                return actor;
            },
            getDragActorSource: () => button,
        };
        const delegate = button._delegate;
        const rightClick = new Clutter.ClickGesture({
            required_button: Clutter.BUTTON_SECONDARY,
            recognize_on_press: true,
        });
        rightClick.connect('recognize', () => this._openAppMenu(button));
        button.add_action(rightClick);
        button.connect('popup-menu', () => {
            this._openAppMenu(button);
            this._appMenu?.actor.navigate_focus(null, St.DirectionType.TAB_FORWARD, false);
        });
        button.connect('notify::pressed', () => this._trackDockInteraction(delegate));
        button.connect('destroy', () => {
            delegate.destroyed = true;
            if (this._appMenu?.sourceActor === button) {
                this._appMenu.destroy();
                this._appMenu = null;
                this._appMenuApp = null;
            }
            this._dockInteractions.delete(delegate);
        });
        this._updateAppButton(button, item);
        const draggable = DND.makeDraggable(button, {timeoutThreshold: 200});
        draggable.connect('drag-begin', () => {
            if (delegate.destroyed)
                return;
            this._appMenu?.close();
            delegate.dragging = true;
            this._trackDockInteraction(delegate);
            const group = button.get_parent();
            button._delegate.originalIndex = group.get_children()
                .filter(child => child._delegate?.groupName === delegate.groupName).indexOf(button);
            button._delegate.dropAccepted = false;
            button.reactive = false;
            content.opacity = 0;
            button.add_style_class_name('zhyprbola-dock-drag-placeholder');
        });
        const finishDrag = () => {
            if (delegate.destroyed)
                return;
            const group = button.get_parent();
            if (!group)
                return;
            // The draft slot is still on screen, so release snaps the icon
            // into it wherever the pointer ended up.
            if (!button._delegate.dropAccepted && button._delegate.originalIndex >= 0) {
                const draftIndex = group.get_children()
                    .filter(child => child._delegate?.groupName === delegate.groupName)
                    .indexOf(button);
                if (draftIndex !== button._delegate.originalIndex)
                    this._commitDockDraft(delegate.groupName, group, button._delegate);
            }
            button.reactive = true;
            content.opacity = 255;
            button.remove_style_class_name('zhyprbola-dock-drag-placeholder');
        };
        draggable.connect('drag-end', () => {
            finishDrag();
            delegate.dragging = false;
            this._trackDockInteraction(delegate);
        });
        // Cancellation starts a snap-back animation. Keep the source alive
        // until drag-end, when DND releases its modal grab and source actor.
        draggable.connect('drag-cancelled', finishDrag);
        return button;
    }

    _openAppMenu(button) {
        const delegate = button._delegate;
        if (!this._dock || delegate.destroyed || delegate.dragging)
            return;
        const {app, window} = delegate.item;
        if (this._appMenu?.sourceActor === button && this._appMenuApp === app) {
            this._appMenu.toggle();
            return;
        }
        this._appMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        // Apps has its own pinned-apps config; GNOME's Pin to Dash action
        // would update a different list and have no effect on this dock.
        const menu = new AppMenu(button, side, {
            favoritesSection: false,
            showSingleWindows: true,
        });
        menu.actor.add_style_class_name('zhyprbola-app-menu');
        menu.setApp(app);
        if (delegate.groupName === 'running' && this._dockUngroupWindows && window) {
            // GNOME's AppMenu Quit action targets Shell.App and can therefore
            // close sibling windows. A window-sized dock item must instead
            // close the Meta.Window represented by that specific item.
            menu._quitItem.destroy();
            menu._quitItem = menu.addAction('Close Window', () => {
                if (window.can_close())
                    window.delete(global.get_current_time());
            });
        }
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._appMenu = menu;
        this._appMenuApp = app;
        menu.open();
    }

    _trackDockInteraction(delegate) {
        if (!delegate.destroyed && (delegate.dragging || delegate.button.pressed))
            this._dockInteractions.add(delegate);
        else if (this._dockInteractions.delete(delegate))
            this._queueLayout();
    }

    _updateAppButton(button, item) {
        const {app, window = null, running} = item;
        button._delegate.item = item;
        button.accessible_name = item.label;
        const indicator = button._delegate.indicator;
        indicator.visible = running;
        const focused = window ? window.has_focus()
            : app.get_windows().some(appWindow => appWindow.has_focus());
        const vertical = [DockPosition.LEFT, DockPosition.RIGHT]
            .includes(this._dockPosition);
        const width = vertical ? 4 : (focused ? 14 : 4);
        const height = vertical ? (focused ? 14 : 4) : 4;
        const iconX = this._dockPosition === DockPosition.LEFT ? 5 : 6;
        const iconY = this._dockPosition === DockPosition.TOP ? 5 : 6;
        indicator.set_size(width, height);
        indicator.set_position(this._dockPosition === DockPosition.LEFT ? 0
            : this._dockPosition === DockPosition.RIGHT ? DOCK_CONFIG.buttonSize - width
            : iconX + (DOCK_CONFIG.iconSize - width) / 2,
        this._dockPosition === DockPosition.TOP ? 0
            : this._dockPosition === DockPosition.BOTTOM ? DOCK_CONFIG.buttonSize - height
            : iconY + (DOCK_CONFIG.iconSize - height) / 2);
    }

    _previewDockItemDrag(groupName, group, source, position) {
        if (source?.destroyed || source?.groupName !== groupName ||
            source.button?.get_parent() !== group)
            return false;
        const buttons = group.get_children().filter(child =>
            child._delegate?.groupName === groupName);
        const step = DOCK_CONFIG.buttonSize + DOCK_CONFIG.groupSpacing;
        const targetIndex = buttons.filter(child => child !== source.button &&
            position >= ((this._dockPosition === DockPosition.LEFT || this._dockPosition === DockPosition.RIGHT
                ? child.y : child.x) ?? buttons.indexOf(child) * step) + DOCK_CONFIG.buttonSize / 2)
            .length;
        this._moveDockDragPlaceholder(group, source.button, targetIndex);
        return true;
    }

    _dockDragSnapTarget(source) {
        const group = source?.button?.get_parent();
        if (!group || source.destroyed || !source.groupName)
            return null;
        const [groupX, groupY] = group.get_transformed_position();
        const [groupWidth, groupHeight] = group.get_transformed_size();
        const [pointerX, pointerY] = global.get_pointer();
        const margin = DOCK_CONFIG.buttonSize / 2;
        const x = pointerX - groupX;
        const y = pointerY - groupY;
        if (x < -margin || y < -margin || x > groupWidth + margin || y > groupHeight + margin)
            return null;
        const vertical = [DockPosition.LEFT, DockPosition.RIGHT].includes(this._dockPosition);
        return {group, groupName: source.groupName, position: vertical ? y : x};
    }

    _dropDockItem(groupName, group, source, position) {
        if (!this._previewDockItemDrag(groupName, group, source, position))
            return false;
        this._commitDockDraft(groupName, group, source);
        return true;
    }

    _commitDockDraft(groupName, group, source) {
        const keys = group.get_children()
            .filter(child => child._delegate?.groupName === groupName)
            .map(child => child._delegate.key);
        source.dropAccepted = true;
        GLib.idle_add_once(GLib.PRIORITY_DEFAULT_IDLE, () =>
            this._commitDockItemOrder(groupName, keys));
    }

    _moveDockDragPlaceholder(group, button, targetIndex) {
        // Reorder the empty button slot while the drag icon follows the pointer.
        const buttons = group.get_children().filter(child =>
            child._delegate?.groupName === button._delegate.groupName);
        if (buttons.indexOf(button) === targetIndex)
            return;
        group.set_child_at_index(button, group.get_children().indexOf(buttons[targetIndex]));
        const reordered = group.get_children().filter(child =>
            child._delegate?.groupName === button._delegate.groupName);
        const property = [DockPosition.LEFT, DockPosition.RIGHT]
            .includes(this._dockPosition) ? 'translation_y' : 'translation_x';
        const step = DOCK_CONFIG.buttonSize + DOCK_CONFIG.groupSpacing;
        for (const child of buttons) {
            if (child === button)
                continue;
            const delta = (buttons.indexOf(child) - reordered.indexOf(child)) * step;
            if (delta === 0)
                continue;
            child[property] += delta;
            child.ease({[property]: 0, duration: 130,
                mode: Clutter.AnimationMode.EASE_OUT_QUAD});
        }
    }

    _commitDockItemOrder(groupName, keys) {
        const items = this._dockItems?.get(groupName);
        if (!items)
            return;
        const byKey = new Map(items.map(item => [this._itemOrderKey(item), item]));
        const visible = keys.map(key => byKey.get(key));
        if (visible.some(item => !item))
            return;
        const visibleKeys = new Set(keys);
        const reordered = [...visible, ...items.filter(item =>
            !visibleKeys.has(this._itemOrderKey(item)))];
        if (reordered.every((candidate, index) => candidate === items[index]))
            return;

        if (groupName === 'apps') {
            const ids = reordered.map(candidate => candidate.app.get_id());
            for (const id of this._pinnedApps ?? []) {
                if (!ids.includes(id))
                    ids.push(id);
            }
            try {
                GLib.mkdir_with_parents(GLib.path_get_dirname(this._pinnedAppsPath), 0o700);
                GLib.file_set_contents(this._pinnedAppsPath, `${ids.join(',')}\n`);
                this._pinnedApps = ids;
            } catch (error) {
                logError(error, 'Failed to save dock app order');
                return;
            }
        } else {
            const orderedKeys = reordered.map(candidate => this._itemOrderKey(candidate));
            const rememberedKeys = [...this._runningOrder.keys()]
                .sort((left, right) => this._runningOrder.get(left) - this._runningOrder.get(right))
                .filter(key => !orderedKeys.includes(key));
            // Keep absent-but-live windows and the other grouping mode's keys,
            // giving every remembered item a distinct rank after a drag.
            this._runningOrder = new Map([...orderedKeys, ...rememberedKeys]
                .map((key, index) => [key, index]));
            this._nextRunningOrder = this._runningOrder.size;
        }
        this._dockItems.set(groupName, reordered);
        this._composeDockRegions();
        this._dockRenderState.delete(groupName);
        this._queueLayout();
    }

    _activateWindow(window) {
        if (!window)
            return;
        if (window.has_focus()) {
            window.minimize();
            return;
        }
        if (window.minimized)
            window.unminimize();
        window.activate(global.get_current_time());
    }

    _activateApp(app) {
        const focused = app.get_windows().find(window => window.has_focus());
        if (focused)
            focused.minimize();
        else
            app.activate();
    }

    _windowItemsForApp(app) {
        return app.get_windows()
            .filter(window => !window.get_title()?.startsWith('Zhyprbola '))
            .map(window => ({
                kind: 'app',
                app,
                window,
                label: window.get_title() || app.get_name(),
                running: true,
            }));
    }

    _itemOrderKey(item) {
        if (item.window) {
            const windowId = item.window.get_stable_sequence?.() ?? item.window.get_id?.();
            if (windowId !== undefined && windowId !== null)
                return `window:${windowId}`;
            // Titles and app associations can change during a window's life.
            // Use object identity when Mutter's stable ID is unavailable.
            this._windowOrderFallbackIds ??= new WeakMap();
            this._nextWindowOrderFallbackId ??= 0;
            if (!this._windowOrderFallbackIds.has(item.window))
                this._windowOrderFallbackIds.set(item.window, this._nextWindowOrderFallbackId++);
            return `window:fallback:${this._windowOrderFallbackIds.get(item.window)}`;
        }
        return `${item.app.get_id()}:app`;
    }

    _orderRunningItems(items) {
        const activeKeys = new Set();
        for (const item of items) {
            const key = this._itemOrderKey(item);
            activeKeys.add(key);
            if (!this._runningOrder.has(key))
                this._runningOrder.set(key, this._nextRunningOrder++);
        }
        // Shell.App/WindowTracker can temporarily omit or reassociate a live
        // window. Remove its saved position only after it leaves Mutter's list.
        const liveWindows = global.display.list_all_windows();
        const liveKeys = new Set(liveWindows.map(window => this._itemOrderKey({window})));
        for (const app of this._appSystem.get_running())
            liveKeys.add(this._itemOrderKey({app}));
        for (const window of liveWindows) {
            const app = this._windowTracker.get_window_app(window);
            if (app) liveKeys.add(this._itemOrderKey({app}));
        }
        for (const key of this._runningOrder.keys()) {
            if (!activeKeys.has(key) && !liveKeys.has(key))
                this._runningOrder.delete(key);
        }
        if (this._runningOrder.size === 0)
            this._nextRunningOrder = 0;
        return items.sort((left, right) =>
            (this._runningOrder.get(this._itemOrderKey(left)) -
                this._runningOrder.get(this._itemOrderKey(right))));
    }

    _refreshAppGroups() {
        if (!this._dockGroupsByName)
            return;
        this._dockItems.set('apps', this._pinnedShellApps().map(app => {
            const windows = this._windowItemsForApp(app);
            return {kind: 'app', app, label: app.get_name(), running: windows.length > 0};
        }));

        const runningApps = new Map();
        const seenWindows = new Set();
        const addWindows = (app, windows) => {
            if (!app)
                return;
            for (const window of windows) {
                if (seenWindows.has(window) ||
                    window.get_title()?.startsWith('Zhyprbola '))
                    continue;
                seenWindows.add(window);
                const key = app.get_id() ?? app;
                if (!runningApps.has(key))
                    runningApps.set(key, {app, windows: []});
                runningApps.get(key).windows.push(window);
            }
        };
        for (const app of this._appSystem.get_running())
            addWindows(app, app.get_windows());
        for (const app of this._pinnedShellApps())
            addWindows(app, app.get_windows());
        for (const window of global.display.list_all_windows()) {
            if (!window.is_skip_taskbar())
                addWindows(this._windowTracker.get_window_app(window), [window]);
        }

        const running = [];
        for (const {app, windows} of runningApps.values()) {
            if (this._dockUngroupWindows)
                running.push(...windows.map(window => ({kind: 'app', app, window,
                    label: window.get_title() || app.get_name(), running: true})));
            else
                running.push({kind: 'app', app, label: app.get_name(), running: true,
                    window: app.get_windows().length === 0 ? windows[0] : null});
        }
        this._dockItems.set('running', this._orderRunningItems(running));
        this._composeDockRegions();
        this._queueLayout();
    }

    _queueAppRefresh() {
        if (this._appRefreshId)
            return;
        this._appRefreshId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._appRefreshId = 0;
            this._refreshAppGroups();
            return GLib.SOURCE_REMOVE;
        });
    }

    _queueInputSourceRefresh() {
        this._publishInputSource();
        if (!this._dock)
            return;
        if (this._inputSourceMenu && !this._inputSourceMenuCloseId) {
            this._inputSourceMenuCloseId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
                this._inputSourceMenuCloseId = 0;
                this._inputSourceMenu?.destroy();
                this._inputSourceMenu = null;
                return GLib.SOURCE_REMOVE;
            });
        }
        this._refreshInputSourceButton();
    }

    _publishInputSource() {
        const source = this._currentManagerInputSource();
        const id = source?.type === 'xkb' ? source.id : null;
        if (!source || id === this._publishedInputSource)
            return;
        if (!id) {
            GLib.unlink(this._inputSourcePath);
            this._publishedInputSource = null;
            return;
        }
        try {
            GLib.mkdir_with_parents(GLib.path_get_dirname(this._inputSourcePath), 0o700);
            GLib.file_set_contents(this._inputSourcePath, `${id}\n`);
            this._publishedInputSource = id;
        } catch (error) {
            logError(error, 'Failed to publish GNOME input source');
        }
    }

    _readTheme() {
        try {
            const [, contents] = GLib.file_get_contents(this._themePath);
            const savedName = new TextDecoder().decode(contents).trim();
            const name = savedName === 'rose-galaxy' ? 'mauve' : savedName;
            return THEMES.some(theme => theme.name === name) ? name : 'current';
        } catch (_) {
            return 'current';
        }
    }

    _readDockPosition() {
        try {
            const [, contents] = GLib.file_get_contents(this._dockPositionPath);
            const name = new TextDecoder().decode(contents).trim();
            return Object.values(DockPosition).includes(name) ? name : DEFAULT_DOCK_POSITION;
        } catch (_) {
            return DEFAULT_DOCK_POSITION;
        }
    }

    _readDockBgOpacity() {
        try {
            const [, contents] = GLib.file_get_contents(this._dockBgOpacityPath);
            const text = new TextDecoder().decode(contents).trim();
            const opacity = Number(text);
            return text && Number.isInteger(opacity) && opacity >= 0 && opacity <= 100
                ? opacity : 50;
        } catch (_) {
            return 50;
        }
    }

    _readDockUngroupWindows() {
        try {
            const [, contents] = GLib.file_get_contents(this._dockUngroupWindowsPath);
            return new TextDecoder().decode(contents).trim() === 'true';
        } catch (_) {
            return false;
        }
    }

    _readDockAutohide() {
        try {
            const [, contents] = GLib.file_get_contents(this._dockAutohidePath);
            return new TextDecoder().decode(contents).trim() === 'true';
        } catch (_) {
            return false;
        }
    }

    _readUseWallpaper() {
        try {
            const [, contents] = GLib.file_get_contents(this._useWallpaperPath);
            return new TextDecoder().decode(contents).trim() === 'true';
        } catch (_) {
            return false;
        }
    }

    _readEdgeEnabled() {
        try {
            const [, contents] = GLib.file_get_contents(this._edgeEnabledPath);
            return new TextDecoder().decode(contents).trim() === 'true';
        } catch (_) {
            return false;
        }
    }

    _readEdgePosition() {
        try {
            const [, contents] = GLib.file_get_contents(this._edgePositionPath);
            const position = new TextDecoder().decode(contents).trim();
            return Object.values(DockPosition).includes(position)
                ? position : DockPosition.BOTTOM;
        } catch (_) {
            return DockPosition.BOTTOM;
        }
    }

    _readDockGroups() {
        try {
            const [, contents] = GLib.file_get_contents(this._dockGroupsPath);
            const names = new TextDecoder().decode(contents).trim().split(/[\s,]+/)
                .filter(name => DOCK_GROUPS.includes(name));
            const groups = [...new Set(names)];
            if (!groups.includes('zhyprbola'))
                groups.push('zhyprbola');
            return groups;
        } catch (_) {
            return [...DEFAULT_ENABLED_DOCK_GROUPS];
        }
    }

    _readDockGroupOrder() {
        try {
            const [, contents] = GLib.file_get_contents(this._dockGroupOrderPath);
            const names = new TextDecoder().decode(contents).trim()
                .split(/[\s,]+/).filter(name => DOCK_GROUPS.includes(name));
            return [...new Set(names),
                ...DEFAULT_DOCK_GROUP_ORDER.filter(name => !names.includes(name))];
        } catch (_) {
            return [...DEFAULT_DOCK_GROUP_ORDER];
        }
    }

    _readDockComponents() {
        const defaults = DOCK_COMPONENTS.map(([name]) => name);
        try {
            const [, contents] = GLib.file_get_contents(this._dockComponentsPath);
            const saved = JSON.parse(new TextDecoder().decode(contents));
            if (!Array.isArray(saved.visible) || !Array.isArray(saved.hidden))
                throw new Error('Invalid dock components');
            const known = new Set(defaults);
            const visible = [...new Set(splitClockWeather(saved.visible).filter(name => known.has(name)))];
            const hidden = [...new Set(splitClockWeather(saved.hidden).filter(name =>
                name !== 'settings' && known.has(name) && !visible.includes(name)))];
            const quick = [...new Set(splitClockWeather(saved.quick)
                .filter(name => name !== 'settings' && name !== 'components'
                    && !INLINE_DOCK_COMPONENTS.includes(name) && known.has(name) &&
                    !visible.includes(name) && !hidden.includes(name)))];
            if (!visible.includes('settings')) visible.push('settings');
            for (const name of defaults) {
                if (!visible.includes(name) && !hidden.includes(name) &&
                    !quick.includes(name) && !INLINE_DOCK_COMPONENTS.includes(name))
                    (name === 'sound' || name === 'brightness' || name === 'battery'
                        || name === 'key-visualizer' || name === 'radial-spectrum'
                        ? quick : visible).push(name);
            }
            for (const name of ['key-count', 'time-display', 'date-display', 'workspaces']) {
                if (!visible.includes(name) && !hidden.includes(name))
                    visible.unshift(name);
            }
            return {visible, hidden, quick};
        } catch (_) {
            return {visible: defaults.filter(name =>
                name !== 'sound' && name !== 'brightness' && name !== 'battery'
                    && name !== 'key-visualizer' && name !== 'radial-spectrum'),
                hidden: [], quick: ['sound', 'brightness', 'battery', 'key-visualizer',
                    'radial-spectrum']};
        }
    }

    _readDateTimeSettings() {
        const defaults = {dateFormat: 'yyyy-MM-dd', dateLocale: 'global',
            timeFormat: '24-colon', timeLocale: 'global', showSeconds: false};
        try {
            const [, contents] = GLib.file_get_contents(this._dateTimePath);
            const saved = JSON.parse(new TextDecoder().decode(contents));
            const dateFormats = ['yyyy-MM-dd', 'dd-MM-yyyy', 'yyyy/MM/dd', 'dd/MM/yyyy',
                'yyyyMMdd', 'ddMMyyyy', 'd MMM yyyy', 'ddd, d MMM yyyy'];
            return {
                dateFormat: dateFormats.includes(saved.dateFormat)
                    ? saved.dateFormat : defaults.dateFormat,
                dateLocale: ['global', 'thai'].includes(saved.dateLocale)
                    ? saved.dateLocale : defaults.dateLocale,
                timeFormat: ['24-colon', '12-colon', '24-dot', '12-dot']
                    .includes(saved.timeFormat) ? saved.timeFormat : defaults.timeFormat,
                timeLocale: ['global', 'thai'].includes(saved.timeLocale)
                    ? saved.timeLocale : defaults.timeLocale,
                showSeconds: typeof saved.showSeconds === 'boolean'
                    ? saved.showSeconds : defaults.showSeconds,
            };
        } catch (_) {
            return defaults;
        }
    }

    _dateTimeLocale(name) {
        return name === 'thai' ? 'th-TH-u-ca-buddhist-nu-latn' : 'en-US';
    }

    _formatDockDate(now = new Date()) {
        const {dateFormat, dateLocale} = this._dateTimeSettings;
        const locale = this._dateTimeLocale(dateLocale);
        const parts = Object.fromEntries(new Intl.DateTimeFormat(locale,
            {year: 'numeric', month: '2-digit', day: '2-digit'})
            .formatToParts(now).filter(part => part.type !== 'literal')
            .map(part => [part.type, part.value]));
        const day = new Intl.DateTimeFormat(locale, {day: 'numeric'}).format(now);
        const monthShort = new Intl.DateTimeFormat(locale, {month: 'short'}).format(now);
        const weekdayShort = new Intl.DateTimeFormat(locale, {weekday: 'short'}).format(now);
        switch (dateFormat) {
        case 'dd-MM-yyyy': return `${parts.day}-${parts.month}-${parts.year}`;
        case 'yyyy/MM/dd': return `${parts.year}/${parts.month}/${parts.day}`;
        case 'dd/MM/yyyy': return `${parts.day}/${parts.month}/${parts.year}`;
        case 'yyyyMMdd': return `${parts.year}${parts.month}${parts.day}`;
        case 'ddMMyyyy': return `${parts.day}${parts.month}${parts.year}`;
        case 'd MMM yyyy': return `${day} ${monthShort} ${parts.year}`;
        case 'ddd, d MMM yyyy': return `${weekdayShort}, ${day} ${monthShort} ${parts.year}`;
        default: return `${parts.year}-${parts.month}-${parts.day}`;
        }
    }

    _formatDockTime(now = new Date()) {
        const {timeFormat, timeLocale, showSeconds} = this._dateTimeSettings;
        const twelveHour = timeFormat.startsWith('12');
        const parts = Object.fromEntries(new Intl.DateTimeFormat(
            this._dateTimeLocale(timeLocale), {hour: '2-digit', minute: '2-digit',
                second: '2-digit', hourCycle: twelveHour ? 'h12' : 'h23'})
            .formatToParts(now).filter(part => part.type !== 'literal')
            .map(part => [part.type, part.value]));
        const separator = timeFormat.endsWith('dot') ? '.' : ':';
        const time = [parts.hour, parts.minute, ...(showSeconds ? [parts.second] : [])]
            .join(separator);
        return twelveHour ? `${time} ${parts.dayPeriod}` : time;
    }

    _dateTimeItemLength(name) {
        if (name === 'time-display') {
            const twelveHour = this._dateTimeSettings.timeFormat.startsWith('12');
            return (twelveHour ? 76 : 52) +
                (this._dateTimeSettings.showSeconds ? 24 : 0);
        }
        const format = this._dateTimeSettings.dateFormat;
        if (format.includes('ddd')) return 178;
        if (format.includes('MMM')) return 136;
        return 106;
    }

    _refreshDateTimeLabels() {
        if (!this._dateTimeLabels)
            return;
        const now = new Date();
        for (const [name, label] of this._dateTimeLabels) {
            const value = name === 'date-display'
                ? this._formatDockDate(now) : this._formatDockTime(now);
            if (label.text !== value)
                label.text = value;
        }
    }

    _localDateKey(now = new Date()) {
        const pad = value => String(value).padStart(2, '0');
        return `${now.getFullYear()}-${pad(now.getMonth() + 1)}-${pad(now.getDate())}`;
    }

    _loadKeyCount() {
        this._keyCountDate = this._localDateKey();
        this._keyCountDays = {};
        this._keyCountStatKey = 'today';
        try {
            const [, contents] = GLib.file_get_contents(this._keyCountPath);
            const saved = JSON.parse(new TextDecoder().decode(contents));
            if (KEY_COUNT_STAT_KEYS.includes(saved.display))
                this._keyCountStatKey = saved.display;
            if (saved.days && typeof saved.days === 'object') {
                for (const [date, count] of Object.entries(saved.days)) {
                    if (/^\d{4}-\d{2}-\d{2}$/.test(date) && Number.isSafeInteger(count)
                        && count >= 0)
                        this._keyCountDays[date] = count;
                }
            } else if (/^\d{4}-\d{2}-\d{2}$/.test(saved.date)
                && Number.isSafeInteger(saved.count) && saved.count >= 0) {
                // Migrate the original single-day state without losing its total.
                this._keyCountDays[saved.date] = saved.count;
            }
        } catch (_) {
            // A missing or invalid state file starts a fresh daily count.
        }
        this._keyCount = this._keyCountDays[this._keyCountDate] ?? 0;
    }

    _ensureCurrentKeyCountDate(now = new Date()) {
        const date = this._localDateKey(now);
        if (date === this._keyCountDate)
            return;
        this._keyCountDate = date;
        this._keyCount = this._keyCountDays[date] ?? 0;
        this._keyCountDays[date] = this._keyCount;
        this._refreshKeyCountLabels();
        this._saveKeyCount();
    }

    _keyCountText() {
        const selected = this._keyCountStatKey ?? 'today';
        const stat = selected === 'today'
            ? {shortLabel: '1d', value: this._keyCount ?? 0}
            : this._keyCountStats().find(item => item.key === selected);
        const value = new Intl.NumberFormat('en-US').format(stat?.value ?? 0);
        return `keys:${stat?.shortLabel ?? '1d'}:${value}`;
    }

    _refreshKeyCountLabels() {
        const text = this._keyCountText();
        for (const label of this._keyCountLabels ?? [])
            label.text = text;
        this._refreshKeyCountMenu();
    }

    _recordKeyPress() {
        this._ensureCurrentKeyCountDate();
        this._keyCount++;
        this._keyCountDays[this._keyCountDate] = this._keyCount;
        this._refreshKeyCountLabels();
        if (!this._keyCountSaveId) {
            this._keyCountSaveId = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 2, () => {
                this._keyCountSaveId = 0;
                this._saveKeyCount();
                return GLib.SOURCE_REMOVE;
            });
        }
    }

    _saveKeyCount() {
        if (!this._keyCountPath)
            return;
        try {
            GLib.mkdir_with_parents(GLib.path_get_dirname(this._keyCountPath), 0o700);
            GLib.file_set_contents(this._keyCountPath,
                `${JSON.stringify({version: 1, display: this._keyCountStatKey,
                    days: this._keyCountDays})}\n`);
        } catch (error) {
            logError(error, 'Failed to save daily key count');
        }
    }

    _keyCountStats(now = new Date()) {
        const today = this._localDateKey(now);
        const cutoff = (days = 0, months = 0) => {
            const date = new Date(now.getFullYear(), now.getMonth(), now.getDate());
            if (months) {
                const target = new Date(now.getFullYear(), now.getMonth() - months, 1);
                const lastDay = new Date(target.getFullYear(), target.getMonth() + 1, 0)
                    .getDate();
                date.setFullYear(target.getFullYear(), target.getMonth(),
                    Math.min(now.getDate(), lastDay));
            } else {
                date.setDate(date.getDate() - days);
            }
            return this._localDateKey(date);
        };
        const days = this._keyCountDays ?? {};
        const sum = (from = '', to = '9999-99-99') => Object.entries(days)
            .reduce((total, [date, count]) => date >= from && date <= to
                ? total + count : total, 0);
        const month = `${today.slice(0, 7)}-01`;
        const year = `${today.slice(0, 4)}-01-01`;
        return [
            {key: 'today', label: 'Today', shortLabel: '1d', value: days[today] ?? 0},
            {key: '7-days', label: '7 days', shortLabel: '7d',
                value: sum(cutoff(6), today)},
            {key: '15-days', label: '15 days', shortLabel: '15d',
                value: sum(cutoff(14), today)},
            {key: 'month', label: 'This month', shortLabel: 'month',
                value: sum(month, today)},
            {key: '3-months', label: '3 months', shortLabel: '3m',
                value: sum(cutoff(0, 3), today)},
            {key: '6-months', label: '6 months', shortLabel: '6m',
                value: sum(cutoff(0, 6), today)},
            {key: 'year', label: 'This year', shortLabel: 'year',
                value: sum(year, today)},
            {key: 'best-day', label: 'Best day', shortLabel: 'max1d',
                value: Math.max(0, ...Object.values(days))},
            {key: 'all', label: 'All time', shortLabel: 'all', value: sum()},
        ];
    }

    _refreshKeyCountMenu() {
        if (!this._keyCountStatLabels)
            return;
        const format = new Intl.NumberFormat('en-US');
        for (const stat of this._keyCountStats()) {
            const label = this._keyCountStatLabels.get(stat.key);
            if (label)
                label.text = format.format(stat.value);
        }
    }

    _onKeyCountEvent(event) {
        const type = event.type();
        if (type !== Clutter.EventType.KEY_PRESS && type !== Clutter.EventType.KEY_RELEASE)
            return Clutter.EVENT_PROPAGATE;
        const code = event.get_key_code();
        if (type === Clutter.EventType.KEY_RELEASE) {
            this._keyCountPressed.delete(code);
            return Clutter.EVENT_PROPAGATE;
        }
        const repeated = this._keyCountPressed.has(code);
        this._keyCountPressed.add(code);
        if (!repeated && !this._disabling && !this._keyCountReady)
            this._recordKeyPress();
        return Clutter.EVENT_PROPAGATE;
    }

    _setKeyCounterReady(ready) {
        this._keyCountReady = ready;
        if (ready)
            this._keyCountAccessMessage = null;
        this._refreshKeyCountAccess();
    }

    _refreshKeyCountAccess() {
        if (this._keyCountStatusLabel)
            this._keyCountStatusLabel.text = this._keyCountReady
                ? 'Counting across applications'
                : this._keyCountGrantProcess ? 'Waiting for permission…'
                : this._keyCountAccessMessage ?? 'Limited to GNOME events — allow access for other apps';
        if (this._keyCountAccessItem) {
            this._keyCountAccessItem.visible = !this._keyCountReady;
            this._keyCountAccessItem.setSensitive(!this._keyCountGrantProcess);
        }
    }

    _grantKeyCountAccess() {
        if (this._disabling || this._keyCountReady || this._keyCountGrantProcess)
            return;
        const script = GLib.build_filenamev([this.path, 'grant-key-capture']);
        try {
            const process = Gio.Subprocess.new(['pkexec', script],
                Gio.SubprocessFlags.STDOUT_SILENCE | Gio.SubprocessFlags.STDERR_SILENCE);
            this._keyCountGrantProcess = process;
            this._keyCountAccessMessage = null;
            this._refreshKeyCountAccess();
            process.wait_async(null, (source, result) => {
                if (this._keyCountGrantProcess !== process)
                    return;
                this._keyCountGrantProcess = null;
                let success = false;
                try {
                    source.wait_finish(result);
                    success = source.get_successful();
                } catch (_) {
                    // Leave a retryable status for authorization failures.
                }
                if (this._disabling)
                    return;
                this._keyCountAccessMessage = success
                    ? 'Access allowed — connecting…'
                    : 'Permission cancelled or unavailable — try again';
                this._refreshKeyCountAccess();
                if (!success || this._keyCountReady)
                    return;
                if (this._keyCountRetryId) {
                    GLib.source_remove(this._keyCountRetryId);
                    this._keyCountRetryId = 0;
                }
                const previous = this._keyCountProcess;
                this._keyCountProcess = null;
                this._keyCountCancellable?.cancel();
                this._keyCountCancellable = null;
                this._keyCountStream = null;
                previous?.force_exit();
                this._startKeyCounter(true);
            });
        } catch (_) {
            this._keyCountGrantProcess = null;
            this._keyCountAccessMessage = 'Could not request permission — try again';
            this._refreshKeyCountAccess();
        }
    }

    _readKeyCounterLine(process, stream, cancellable) {
        stream.read_line_async(GLib.PRIORITY_DEFAULT, cancellable, (source, result) => {
            let line;
            try {
                [line] = source.read_line_finish_utf8(result);
            } catch (error) {
                if (!cancellable.is_cancelled())
                    logError(error, 'Failed to read daily key counter');
                return;
            }
            if (this._keyCountProcess !== process || line === null)
                return;
            try {
                const type = JSON.parse(line).type;
                if (type === 'ready' || type === 'press')
                    this._setKeyCounterReady(true);
                if (type === 'press')
                    this._recordKeyPress();
            } catch (_) {
                // Ignore malformed helper output and continue reading.
            }
            this._readKeyCounterLine(process, stream, cancellable);
        });
    }

    _startKeyCounter(useEvdev = false) {
        if (this._disabling || this._keyCountProcess)
            return;
        // Like KeyVizz, keep Shell events available when global access is denied.
        // A ready helper takes exclusive ownership to avoid counting twice.
        if (!this._keyCountStageId)
            this._keyCountStageId = global.stage.connect('captured-event',
                (_actor, event) => this._onKeyCountEvent(event));
        const script = GLib.build_filenamev([this.path, 'key-count-capture.js']);
        const helper = GLib.build_filenamev([this.path, 'key-count-command.sh']);
        const command = useEvdev ? ['bash', helper] : ['gjs', '-m', script];
        if (!Gio.File.new_for_path(useEvdev ? helper : script).query_exists(null))
            return;
        try {
            const process = Gio.Subprocess.new(command,
                Gio.SubprocessFlags.STDIN_PIPE | Gio.SubprocessFlags.STDOUT_PIPE |
                Gio.SubprocessFlags.STDERR_SILENCE);
            const stream = new Gio.DataInputStream({base_stream: process.get_stdout_pipe()});
            const cancellable = new Gio.Cancellable();
            this._keyCountProcess = process;
            this._keyCountStream = stream;
            this._keyCountCancellable = cancellable;
            this._readKeyCounterLine(process, stream, cancellable);
            process.wait_async(null, (source, result) => {
                try {
                    source.wait_finish(result);
                } catch (_) {
                    // Failure is handled by the fallback/retry below.
                }
                if (this._keyCountProcess !== process)
                    return;
                cancellable.cancel();
                this._keyCountAccessMessage = null;
                this._setKeyCounterReady(false);
                this._keyCountProcess = null;
                this._keyCountStream = null;
                this._keyCountCancellable = null;
                if (this._disabling)
                    return;
                if (!useEvdev) {
                    this._startKeyCounter(true);
                    return;
                }
                if (!this._keyCountRetryId) {
                    this._keyCountRetryId = GLib.timeout_add_seconds(
                        GLib.PRIORITY_DEFAULT, 30, () => {
                            this._keyCountRetryId = 0;
                            this._startKeyCounter(false);
                            return GLib.SOURCE_REMOVE;
                        });
                }
            });
        } catch (error) {
            logError(error, 'Failed to start daily key counter');
            if (!useEvdev)
                this._startKeyCounter(true);
        }
    }

    _stopKeyCounter() {
        const grant = this._keyCountGrantProcess;
        this._keyCountGrantProcess = null;
        grant?.force_exit();
        this._keyCountAccessItem = null;
        this._keyCountAccessMessage = null;
        if (this._keyCountStageId) {
            global.stage.disconnect(this._keyCountStageId);
            this._keyCountStageId = 0;
        }
        this._keyCountPressed.clear();
        this._setKeyCounterReady(false);
        this._keyCountStatusLabel = null;
        if (this._keyCountSaveId) {
            GLib.source_remove(this._keyCountSaveId);
            this._keyCountSaveId = 0;
        }
        if (this._keyCountRetryId) {
            GLib.source_remove(this._keyCountRetryId);
            this._keyCountRetryId = 0;
        }
        this._saveKeyCount();
        this._keyCountCancellable?.cancel();
        this._keyCountProcess?.force_exit();
        this._keyCountProcess = null;
        this._keyCountStream = null;
        this._keyCountCancellable = null;
    }

    _readPinnedApps() {
        try {
            const [, contents] = GLib.file_get_contents(this._pinnedAppsPath);
            return new TextDecoder().decode(contents).trim()
                .split(/[\s,]+/).filter(Boolean);
        } catch (_) {
            return null;
        }
    }

    _readPanelRequest() {
        try {
            return new TextDecoder().decode(
                GLib.file_get_contents(this._panelRequestPath)[1]).trim();
        } catch (_) {
            return '';
        }
    }

    _readConnectionRefreshToken() {
        try {
            return new TextDecoder().decode(
                GLib.file_get_contents(this._connectionRefreshPath)[1]).trim();
        } catch (_) {
            return '';
        }
    }

    _watchSettings() {
        const directory = GLib.path_get_dirname(this._themePath);
        try {
            GLib.mkdir_with_parents(directory, 0o700);
            this._settingsMonitor = Gio.File.new_for_path(directory)
                .monitor_directory(Gio.FileMonitorFlags.NONE, null);
            this._settingsMonitor.connect('changed', () => {
                if (this._settingsSyncId)
                    return;
                this._settingsSyncId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 50, () => {
                    this._settingsSyncId = 0;
                    this._syncSettings();
                    return GLib.SOURCE_REMOVE;
                });
            });
            this._panelRequestMonitor = Gio.File.new_for_path(this._panelRequestPath)
                .monitor_file(Gio.FileMonitorFlags.NONE, null);
            this._panelRequestMonitor.connect('changed', () =>
                this._queuePanelRequest());
        } catch (error) {
            logError(error, 'Failed to watch Zhyprbola settings');
        }
    }

    _queuePanelRequest() {
        if (this._panelRequestId)
            return;
        this._panelRequestId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 30, () => {
            this._panelRequestId = 0;
            this._handlePanelRequest();
            return GLib.SOURCE_REMOVE;
        });
    }

    _startPanelRequestPolling() {
        if (this._panelRequestPollId)
            return;
        this._panelRequestPollId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 500, () => {
            this._handlePanelRequest();
            return GLib.SOURCE_CONTINUE;
        });
    }

    _handlePanelRequest() {
        const panelRequest = this._readPanelRequest();
        if (!panelRequest || panelRequest === this._panelRequest)
            return;

        this._panelRequest = panelRequest;
        const panelName = panelRequest.split(':').slice(1).join(':');
        if (PANEL_TITLES[panelName])
            this._openPanel(panelName, true);
    }

    _syncSettings() {
        const theme = this._readTheme();
        const position = this._readDockPosition();
        const bgOpacity = this._readDockBgOpacity();
        const dockUngroupWindows = this._readDockUngroupWindows();
        const dockAutohide = this._dockAutohidePath ? this._readDockAutohide() : this._dockAutohide;
        const useWallpaper = this._readUseWallpaper();
        const edgeEnabled = this._readEdgeEnabled();
        const edgePosition = this._readEdgePosition();
        const dockGroups = this._readDockGroups();
        const dockGroupOrder = this._readDockGroupOrder();
        let dockComponents = this._readDockComponents();
        const dockLayout = this._dockLayoutPath
            ? this._readDockLayout(dockComponents, dockGroups, dockGroupOrder) : this._dockLayout;
        if (dockLayout) dockComponents = this._componentsForLayout(dockLayout);
        const layoutChanged = JSON.stringify(dockLayout) !== JSON.stringify(this._dockLayout);
        const dateTimeSettings = this._readDateTimeSettings();
        const pinnedApps = this._readPinnedApps();
        const connectionRefreshToken = this._readConnectionRefreshToken();
        const themeChanged = theme !== this._themeName;
        const positionChanged = position !== this._dockPosition;
        const bgOpacityChanged = bgOpacity !== this._dockBgOpacity;
        const dockUngroupWindowsChanged = dockUngroupWindows !== this._dockUngroupWindows;
        // Struts are fixed when the dock is added as chrome, so a mode change rebuilds it.
        const dockAutohideChanged = dockAutohide !== this._dockAutohide;
        const wallpaperChanged = useWallpaper !== this._useWallpaper;
        const edgeChanged = edgeEnabled !== this._edgeEnabled ||
            edgePosition !== this._edgePosition;
        const groupsChanged = dockGroups.join(',') !== this._dockGroups.join(',') ||
            dockGroupOrder.join(',') !== this._dockGroupOrder.join(',') ||
            JSON.stringify(pinnedApps) !== JSON.stringify(this._pinnedApps);
        const componentsChanged = dockComponents.visible.join(',') !==
            this._dockComponents.visible.join(',') || dockComponents.hidden.join(',') !==
            this._dockComponents.hidden.join(',') || dockComponents.quick.join(',') !==
            this._dockComponents.quick.join(',');
        const dateTimeChanged = JSON.stringify(dateTimeSettings) !==
            JSON.stringify(this._dateTimeSettings);
        const connectionsChanged = Boolean(connectionRefreshToken) &&
            connectionRefreshToken !== this._connectionRefreshToken;

        this._themeName = theme;
        this._dockPosition = position;
        this._dockBgOpacity = bgOpacity;
        this._dockUngroupWindows = dockUngroupWindows;
        this._dockAutohide = dockAutohide;
        this._useWallpaper = useWallpaper;
        this._edgeEnabled = edgeEnabled;
        this._edgePosition = edgePosition;
        this._dockGroups = dockGroups;
        this._dockGroupOrder = dockGroupOrder;
        this._dockComponents = dockComponents;
        this._dockLayout = dockLayout;
        this._dateTimeSettings = dateTimeSettings;
        this._pinnedApps = pinnedApps;
        this._connectionRefreshToken = connectionRefreshToken;

        this._handlePanelRequest();
        if (positionChanged || groupsChanged || componentsChanged || dockUngroupWindowsChanged ||
            dockAutohideChanged || layoutChanged)
            this._rebuildDock();
        else if (themeChanged)
            this._applyTheme();
        else if (bgOpacityChanged)
            this._applyDockBackground();
        if (dateTimeChanged) {
            for (const name of this._regionNames()) this._dockRenderState.delete(name);
            this._queueLayout();
            this._refreshDateTimeLabels();
        }
        if (themeChanged || wallpaperChanged)
            this._applyWallpaper(wallpaperChanged && useWallpaper);
        if (edgeChanged)
            this._restartEdgeSpectrum();
        if (connectionsChanged)
            this._refreshConnections();
    }

    _startEdgeSpectrum() {
        if (!this._edgeEnabled || this._edgeProcess)
            return;

        const launcher = GLib.build_filenamev([this.path, 'panel-command.sh']);
        const monitor = Main.layoutManager.primaryMonitor;
        if (!monitor || !Gio.File.new_for_path(launcher).query_exists(null))
            return;

        try {
            const processLauncher =
                Gio.SubprocessLauncher.new(Gio.SubprocessFlags.NONE);
            processLauncher.setenv('ZHYPRBOLA_EDGE_SCREEN_X', String(monitor.x), true);
            processLauncher.setenv('ZHYPRBOLA_EDGE_SCREEN_Y', String(monitor.y), true);
            processLauncher.setenv('ZHYPRBOLA_EDGE_SCREEN_WIDTH',
                String(monitor.width), true);
            processLauncher.setenv('ZHYPRBOLA_EDGE_SCREEN_HEIGHT',
                String(monitor.height), true);
            const process = processLauncher.spawnv(['bash', launcher, 'edge-spectrum']);
            this._edgeProcess = process;
            this._placeEdgeSpectrum(process);
            process.wait_async(null, (source, result) => {
                try {
                    source.wait_finish(result);
                } catch (error) {
                    logError(error, 'Failed to wait for edge spectrum');
                }
                if (this._edgeProcess === process) {
                    this._edgeProcess = null;
                    // A clean exit is Close in the window menu; stops and
                    // crashes end by signal and leave the setting alone.
                    if (source.get_if_exited() && source.get_exit_status() === 0)
                        this._writeEdgeSetting(this._edgeEnabledPath, false);
                }
            });
        } catch (error) {
            logError(error, 'Failed to open edge spectrum');
        }
    }

    _stopEdgeSpectrum() {
        if (this._edgeSignals)
            this._edgeWindow?.disconnectObject(this._edgeSignals);
        this._edgeSignals = null;
        this._edgeWindow = null;
        if (this._edgePlacementId) {
            GLib.source_remove(this._edgePlacementId);
            this._edgePlacementId = 0;
        }
        this._edgeProcess?.force_exit();
        this._edgeProcess = null;
    }

    _restartEdgeSpectrum() {
        this._stopEdgeSpectrum();
        this._startEdgeSpectrum();
    }

    _placeEdgeSpectrum(process) {
        let attempts = 0;
        this._edgePlacementId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 50, () => {
            const window = global.display.list_all_windows().find(item =>
                item.get_title() === 'Zhyprbola Edge Spectrum' &&
                item.get_pid() === Number(process.get_identifier()));
            const frame = window?.get_frame_rect();
            const actor = window?.get_compositor_private();
            const monitor = Main.layoutManager.primaryMonitor;
            if (actor?.mapped && frame?.width > 0 && frame?.height > 0 && monitor) {
                this._edgeWindow = window;
                // Wayland ignores Qt's stays-on-top hint; only the Shell can set it.
                if (this._readEdgeSetting(this._edgeAbovePath, true))
                    window.make_above();
                if (this._readEdgeSetting(this._edgeStickyPath, false))
                    window.stick();
                // Remember what the window menu changes. Unmanaging clears the
                // workspace state, which must not be saved as a choice.
                // Own owner: dropping these must not drop the Key Visualizer watch.
                const signals = this._edgeSignals = {};
                window.connectObject(
                    'notify::above', () => this._writeEdgeSetting(
                        this._edgeAbovePath, window.is_above()),
                    'notify::on-all-workspaces', () => this._writeEdgeSetting(
                        this._edgeStickyPath, window.is_on_all_workspaces()),
                    'notify::minimized', () => {
                        // Hide has no launcher to restore from: turn it off instead.
                        if (window.minimized)
                            this._writeEdgeSetting(this._edgeEnabledPath, false);
                    },
                    'unmanaging', () => {
                        window.disconnectObject(signals);
                        if (this._edgeWindow === window)
                            this._edgeWindow = null;
                    }, signals);
                this._layoutEdgeSpectrum();
                this._edgePlacementId = 0;
                return GLib.SOURCE_REMOVE;
            }
            if (++attempts >= 100 || process.get_if_exited()) {
                this._edgePlacementId = 0;
                return GLib.SOURCE_REMOVE;
            }
            return GLib.SOURCE_CONTINUE;
        });
    }

    _readEdgeSetting(path, fallback) {
        try {
            const [, contents] = GLib.file_get_contents(path);
            const value = new TextDecoder().decode(contents).trim();
            return value === 'true' || (value !== 'false' && fallback);
        } catch (_) {
            return fallback;
        }
    }

    _writeEdgeSetting(path, value) {
        try {
            GLib.file_set_contents(path, `${value}\n`);
        } catch (error) {
            logError(error, 'Failed to save edge spectrum setting');
        }
    }

    // The strip lets every click through, so the Shell never sees a click on
    // it. Catch the window-menu click where it lands instead: on the window
    // underneath, or on the desktop.
    _watchEdgeMenu() {
        const manager = Main.wm._windowMenuManager;
        const original = manager?.showWindowMenuForWindow;
        if (!original)
            return;
        const replacement = (window, type, rect) => {
            const [x, y, state] = global.get_pointer();
            const target = this._edgeMenuHit(x, y, state, window)
                ? this._edgeWindow : window;
            return original.call(manager, target, type, rect);
        };
        manager.showWindowMenuForWindow = replacement;
        this._edgeMenuOverride = {manager, replacement};
        this._edgeMenuStageId = global.stage.connect('captured-event', (_stage, event) => {
            if (event.type() !== Clutter.EventType.BUTTON_PRESS ||
                event.get_button() !== Meta.prefs_get_mouse_button_menu() ||
                Main.actionMode !== Shell.ActionMode.NORMAL ||
                !(global.stage.get_event_actor(event) instanceof Meta.BackgroundActor))
                return Clutter.EVENT_PROPAGATE;
            const [x, y] = event.get_coords();
            if (!this._edgeMenuHit(x, y, event.get_state()))
                return Clutter.EVENT_PROPAGATE;
            original.call(manager, this._edgeWindow, Meta.WindowMenuType.WM,
                {x, y, width: 0, height: 0});
            return Clutter.EVENT_STOP;
        });
    }

    _unwatchEdgeMenu() {
        const {manager, replacement} = this._edgeMenuOverride ?? {};
        // Deleting the own property uncovers the prototype's method again.
        if (manager && manager.showWindowMenuForWindow === replacement)
            delete manager.showWindowMenuForWindow;
        this._edgeMenuOverride = null;
        if (this._edgeMenuStageId) {
            global.stage.disconnect(this._edgeMenuStageId);
            this._edgeMenuStageId = 0;
        }
    }

    _edgeMenuHit(x, y, state, below = null) {
        const window = this._edgeWindow;
        if (!window || window === below || window.minimized ||
            !window.located_on_workspace(global.workspace_manager.get_active_workspace()))
            return false;
        // Title bars and the keyboard open the same menu without the modifier.
        const mods = Meta.prefs_get_mouse_button_mods();
        const mask = (mods & Clutter.ModifierType.SUPER_MASK ? Clutter.ModifierType.MOD4_MASK : 0) |
            (mods & ~Clutter.ModifierType.SUPER_MASK);
        if (!mask || (state & mask) !== mask)
            return false;
        // Only the bars count; the rest of the window is always empty.
        const frame = window.get_frame_rect();
        const length = this._readEdgeBarLength();
        let {x: left, y: top, width, height} = frame;
        if (this._edgePosition === DockPosition.LEFT || this._edgePosition === DockPosition.RIGHT) {
            if (this._edgePosition === DockPosition.RIGHT)
                left += width - length;
            width = length;
        } else {
            if (this._edgePosition === DockPosition.BOTTOM)
                top += height - length;
            height = length;
        }
        if (x < left || x >= left + width || y < top || y >= top + height)
            return false;
        // A window covering the strip keeps its own menu.
        return !below ||
            global.display.sort_windows_by_stacking([window, below])[1] === window;
    }

    _readEdgeBarLength() {
        try {
            const [, contents] = GLib.file_get_contents(this._edgeSizePath);
            return {sm: 54, md: 108}[new TextDecoder().decode(contents).trim()] ?? 161;
        } catch (_) {
            return 161;
        }
    }

    _layoutEdgeSpectrum() {
        const window = this._edgeWindow;
        const monitor = Main.layoutManager.primaryMonitor;
        if (!window || !monitor)
            return;
        const frame = window.get_frame_rect();
        let x = monitor.x;
        let y = monitor.y;
        if (this._edgePosition === DockPosition.RIGHT)
            x += monitor.width - frame.width;
        else if (this._edgePosition === DockPosition.BOTTOM)
            y += monitor.height - frame.height;

        // Attach the spectrum baseline to the dock instead of reserving a
        // second fixed margin inside the spectrum window.
        if (this._dock && !this._dockAutohide && this._edgePosition === this._dockPosition) {
            switch (this._edgePosition) {
            case DockPosition.LEFT:
                x = this._dock.get_x() + this._dock.get_width();
                break;
            case DockPosition.RIGHT:
                x = this._dock.get_x() - frame.width;
                break;
            case DockPosition.TOP:
                y = this._dock.get_y() + this._dock.get_height();
                break;
            case DockPosition.BOTTOM:
                y = this._dock.get_y() - frame.height;
                break;
            }
        }
        if (frame.x !== x || frame.y !== y)
            window.move_frame(false, x, y);
    }

    _applyTheme() {
        this._screenshotEdge?.layout();
        this._showDesktopEdge?.layout();
        this._soundMenu?.destroy();
        this._soundMenu = null;
        this._keyCountMenu?.destroy();
        this._keyCountMenu = null;
        this._keyCountStatLabels = null;
        this._brightnessMenu?.destroy();
        this._brightnessMenu = null;
        this._batteryMenu?.destroy();
        this._batteryMenu = null;
        this._appMenu?.destroy();
        this._appMenu = null;
        this._appMenuApp = null;
        if (this._themeName === 'white' || this._themeName === 'white-sky') {
            this._dock.add_style_class_name('zhyprbola-dock-white');
        } else {
            this._dock.remove_style_class_name('zhyprbola-dock-white');
        }
        if (this._themeName === 'white-sky') {
            this._dock.add_style_class_name('zhyprbola-dock-white-sky');
        } else {
            this._dock.remove_style_class_name('zhyprbola-dock-white-sky');
        }
        if (this._themeName === 'forest') {
            this._dock.add_style_class_name('zhyprbola-dock-forest');
        } else {
            this._dock.remove_style_class_name('zhyprbola-dock-forest');
        }
        if (this._themeName === 'one-half-gray') {
            this._dock.add_style_class_name('zhyprbola-dock-one-half-gray');
        } else {
            this._dock.remove_style_class_name('zhyprbola-dock-one-half-gray');
        }
        if (this._themeName === 'red') {
            this._dock.add_style_class_name('zhyprbola-dock-red');
        } else {
            this._dock.remove_style_class_name('zhyprbola-dock-red');
        }
        if (this._themeName === 'mauve') {
            this._dock.add_style_class_name('zhyprbola-dock-mauve');
        } else {
            this._dock.remove_style_class_name('zhyprbola-dock-mauve');
        }
        if (this._themeName === 'silver-dawn') {
            this._dock.add_style_class_name('zhyprbola-dock-silver-dawn');
        } else {
            this._dock.remove_style_class_name('zhyprbola-dock-silver-dawn');
        }
        this._applyDockBackground();
        for (const [name, icon] of this._panelIcons) {
            if (name !== 'battery')
                icon.gicon = this._panelGicon(name);
        }
        this._overflowMenu?.destroy();
        this._overflowMenu = null;
        this._quickMenu?.destroy();
        this._quickMenu = null;
        this._inputSourceMenu?.destroy();
        this._inputSourceMenu = null;
    }

    _applyDockBackground() {
        const color = (THEMES.find(theme => theme.name === this._themeName) ?? THEMES[0])
            .iconColor;
        const red = parseInt(color.slice(1, 3), 16);
        const green = parseInt(color.slice(3, 5), 16);
        const blue = parseInt(color.slice(5, 7), 16);
        this._dock.set_style(`spacing: 0; background-color: rgba(${red}, ${green}, ` +
            `${blue}, ${this._dockBgOpacity / 100});`);
    }

    _applyDockPosition() {
        this._layoutDock();
    }

    _rebuildDock() {
        if (this._dockInteractions.size > 0) {
            this._dockRebuildPending = true;
            return;
        }
        this._dockRebuildPending = false;
        this._destroyDock();
        this._createDock();
        this._applyTheme();
        this._applyDockPosition();
    }

    _destroyDock() {
        if (!this._dock)
            return;

        this._destroyDockBarrier();
        if (this._dockHideWatchId) {
            GLib.source_remove(this._dockHideWatchId);
            this._dockHideWatchId = 0;
        }

        if (this._panelGeometryLaterId) {
            global.compositor.get_laters().remove(this._panelGeometryLaterId);
            this._panelGeometryLaterId = 0;
        }

        this._soundMenu?.destroy();
        this._soundMenu = null;
        this._keyCountMenu?.destroy();
        this._keyCountMenu = null;
        this._keyCountStatLabels = null;
        this._brightnessMenu?.destroy();
        this._brightnessMenu = null;
        this._batteryMenu?.destroy();
        this._batteryMenu = null;

        this._appMenu?.destroy();
        this._appMenu = null;
        this._appMenuApp = null;

        // Destroy the drag clone while its source is still alive so DND can
        // cancel and release its modal grab before the dock is destroyed.
        for (const delegate of [...this._dockInteractions])
            delegate.dragActor?.destroy();
        this._dockInteractions.clear();

        this._inputSourceMenu?.destroy();
        this._inputSourceMenu = null;
        if (this._inputSourceMenuCloseId) {
            GLib.source_remove(this._inputSourceMenuCloseId);
            this._inputSourceMenuCloseId = 0;
        }
        this._inputSourceButton = null;
        this._inputSourceLabel = null;
        this._powerMenu?.destroy();
        this._powerMenu = null;
        this._overflowMenu?.destroy();
        this._overflowMenu = null;
        this._quickMenu?.destroy();
        this._quickMenu = null;
        if (this._showDesktopButton) {
            Main.layoutManager.removeChrome(this._showDesktopButton);
            this._showDesktopButton.destroy();
            this._showDesktopButton = null;
        }
        Main.layoutManager.removeChrome(this._dock);
        this._dock.destroy();
        this._workspaceIndicators?.clear();
        this._dock = null;
        this._dockGroupsByName = null;
        this._dockRegions = null;
        this._dockItems = null;
        this._dockRenderState = null;
        this._menuManager = null;
        this._panelIcons = null;
    }

    _applyWallpaper(forceRefresh = false) {
        if (!this._useWallpaper || !this._backgroundSettings) {
            this._cancelWallpaperRefresh();
            return;
        }

        const theme = THEMES.find(item => item.name === this._themeName);
        if (!theme)
            return;

        const path = GLib.build_filenamev([this.path, 'wallpapers', theme.wallpaper]);
        const file = Gio.File.new_for_path(path);
        if (!file.query_exists(null)) {
            logError(new Error(`Missing Zhyprbola wallpaper: ${path}`));
            return;
        }

        const uri = file.get_uri();
        if (forceRefresh &&
            this._backgroundSettings.get_string('picture-uri') === uri &&
            this._backgroundSettings.get_string('picture-uri-dark') === uri) {
            this._backgroundSettings.set_string('picture-uri', '');
            this._backgroundSettings.set_string('picture-uri-dark', '');
            this._scheduleWallpaperSet(uri);
            return;
        }

        this._cancelWallpaperRefresh();
        this._setWallpaperUri(uri);
    }

    _scheduleWallpaperSet(uri) {
        this._cancelWallpaperRefresh();

        this._wallpaperRefreshId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 250, () => {
            this._wallpaperRefreshId = 0;
            this._setWallpaperUri(uri);
            return GLib.SOURCE_REMOVE;
        });
    }

    _cancelWallpaperRefresh() {
        if (!this._wallpaperRefreshId)
            return;

        GLib.source_remove(this._wallpaperRefreshId);
        this._wallpaperRefreshId = 0;
    }

    _setWallpaperUri(uri) {
        if (!this._backgroundSettings)
            return;

        this._backgroundSettings.set_string('picture-uri', uri);
        this._backgroundSettings.set_string('picture-uri-dark', uri);
        this._backgroundSettings.set_string('picture-options', 'zoom');
    }

    _inputSources() {
        const managerSources = this._managerInputSources();
        if (managerSources.length > 0)
            return managerSources;
        try {
            return this._inputSourceSettings.get_value('sources').deep_unpack()
                .map(([type, id]) => ({type, id}));
        } catch (error) {
            logError(error, 'Failed to read GNOME input sources');
            return [];
        }
    }

    _managerInputSources() {
        const sources = this._inputSourceManager?.inputSources ??
            this._inputSourceManager?._inputSources;
        if (!sources)
            return [];
        const values = Array.isArray(sources) ? sources : Object.values(sources);
        return values.map((source, index) => ({
            type: source.type,
            id: source.id,
            index: source.index ?? index,
            code: source.shortName,
            label: source.displayName,
            managerSource: source,
        }));
    }

    _currentManagerInputSource() {
        return this._inputSourceManager?.currentSource ??
            this._inputSourceManager?._currentSource ?? null;
    }

    _currentInputSourceIndex(sources = this._inputSources()) {
        if (sources.length === 0)
            return -1;
        const currentSource = this._currentManagerInputSource();
        if (currentSource) {
            const current = sources.findIndex(source =>
                source.managerSource === currentSource ||
                (currentSource.index !== undefined &&
                    source.index === currentSource.index) ||
                (source.type === currentSource.type && source.id === currentSource.id));
            if (current >= 0)
                return current;
        }
        try {
            const current = this._inputSourceSettings.get_uint('current');
            return current < sources.length ? current : 0;
        } catch (error) {
            return 0;
        }
    }

    _inputSourceCode(source = null) {
        if (source?.code)
            return source.code.toLowerCase();
        if (source?.shortName)
            return source.shortName.toLowerCase();
        const id = source?.id ?? '';
        if (id.startsWith('th'))
            return 'th';
        if (id.startsWith('us') || id.startsWith('en'))
            return 'en';
        return id.slice(0, 2).toLowerCase() || '--';
    }

    _inputSourceName(source = null) {
        if (source?.label)
            return source.label;
        if (source?.displayName)
            return source.displayName;
        const id = source?.id ?? '';
        if (id.startsWith('th'))
            return 'Thai';
        if (id.startsWith('us'))
            return 'English (US)';
        if (id.startsWith('en'))
            return 'English';
        return id || 'Unknown';
    }

    _currentInputSourceCode() {
        const sources = this._inputSources();
        const index = this._currentInputSourceIndex(sources);
        return this._inputSourceCode(sources[index] ?? this._currentManagerInputSource());
    }

    _refreshInputSourceButton() {
        const code = this._currentInputSourceCode();
        if (this._inputSourceLabel)
            this._inputSourceLabel.text = code;
        if (this._inputSourceButton)
            this._inputSourceButton.accessible_name = `Input Source: ${code}`;
    }

    _createInputSourceButton() {
        const label = new St.Label({
            text: this._currentInputSourceCode(),
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
            style_class: 'zhyprbola-dock-language-label',
        });
        const button = new St.Button({
            style_class: 'zhyprbola-dock-button zhyprbola-dock-language-button',
            child: label,
            can_focus: true,
            reactive: true,
            track_hover: true,
            accessible_name: `Input Source: ${label.text}`,
        });
        button.connect('clicked', () => this._openInputSourceMenu(button));
        this._inputSourceButton = button;
        this._inputSourceLabel = label;
        return this._trackComponentButton(button);
    }

    _openInputSourceMenu(button) {
        if (this._inputSourceMenu?.sourceActor === button) {
            this._inputSourceMenu.toggle();
            return;
        }
        if (this._inputSourceMenuCloseId) {
            GLib.source_remove(this._inputSourceMenuCloseId);
            this._inputSourceMenuCloseId = 0;
        }
        this._inputSourceMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const menu = new PopupMenu.PopupMenu(button, 0.5, side);
        const theme = THEMES.find(item => item.name === this._themeName);
        const sources = this._inputSources();
        const current = this._currentInputSourceIndex(sources);
        menu.actor.add_style_class_name('zhyprbola-input-source-menu');
        menu.actor.add_style_class_name(`zhyprbola-input-source-${theme.name}`);
        menu.box.set_style(`background-color: ${menuSurface(theme)}; color: ${menuAccent(theme)};`);
        for (const [index, source] of sources.entries()) {
            const item = menu.addAction(this._inputSourceName(source), () => {
                if (source.managerSource?.activate)
                    source.managerSource.activate(true);
                else
                    this._inputSourceSettings.set_uint('current', index);
                this._queueInputSourceRefresh();
            });
            item.actor.add_style_class_name('zhyprbola-input-source-item');
            item.set_style(`color: ${menuAccent(theme)};`);
            item.label.x_expand = true;
            item.label.set_style(`color: ${menuAccent(theme)};`);
            const code = new St.Label({
                text: this._inputSourceCode(source),
                style_class: 'zhyprbola-input-source-code',
            });
            code.set_style(`color: ${menuAccent(theme)};`);
            item.actor.add_child(code);
            // NONE keeps the ornament column visible, unlike the default HIDDEN.
            item.setOrnament(index === current ? PopupMenu.Ornament.DOT : PopupMenu.Ornament.NONE);
        }
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._inputSourceMenu = menu;
        menu.open();
    }

    _connectionName(name) {
        return this._connectionNames?.[name] ?? '';
    }

    _connectionIconName(name) {
        const state = this._connectionStates?.[name];
        if (state?.enabled === false)
            return `${name}-off`;
        if (name !== 'wifi' || !this._connectionName(name) || state?.strength === null ||
            state?.strength === undefined)
            return name;
        if (state.strength <= 33)
            return 'wifi-weak';
        if (state.strength <= 66)
            return 'wifi-medium';
        return 'wifi-strong';
    }

    _wifiSignalLabel() {
        switch (this._connectionIconName('wifi')) {
        case 'wifi-weak': return 'Weak signal';
        case 'wifi-medium': return 'Medium signal';
        case 'wifi-strong': return 'Strong signal';
        default: return '';
        }
    }

    _connectionAccessibleName(name, label) {
        const connection = this._connectionName(name);
        if (this._connectionStates?.[name]?.enabled === false)
            return `${label}: Off`;
        if (!connection)
            return label;
        const signal = name === 'wifi' ? this._wifiSignalLabel() : '';
        return `${label}: ${connection}${signal ? `, ${signal}` : ''}`;
    }

    _parseWifiConnection(output) {
        const lines = output.replace(/\x1b\[[0-9;]*m/g, '').split('\n');
        const active = lines.find(line => line.startsWith('yes:'));
        if (!active)
            return {name: '', strength: null};
        const payload = active.slice(4);
        const signal = payload.match(/^(\d{1,3}):(.*)$/u);
        return {
            name: (signal ? signal[2] : payload).replace(/\\([\\:])/g, '$1'),
            strength: signal ? Math.max(0, Math.min(100, Number(signal[1]))) : null,
        };
    }

    _parseConnectionName(name, output) {
        const lines = output.replace(/\x1b\[[0-9;]*m/g, '').split('\n');
        if (name === 'wifi')
            return this._parseWifiConnection(output).name;
        const device = lines.find(line => /^Device [\dA-Fa-f:]{17} /u.test(line));
        return device ? device.slice(25) : '';
    }

    _runConnectionCommand(argv, cancellable) {
        return new Promise(resolve => {
            const finish = (successful, output = '') => resolve({successful, output});
            try {
                const launcher = new Gio.SubprocessLauncher({flags:
                    Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_SILENCE});
                launcher.setenv('LC_ALL', 'C', true);
                const process = launcher.spawnv(argv);
                const cancelId = cancellable.connect(() => process.force_exit());
                let timeoutId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 3000, () => {
                    timeoutId = 0;
                    process.force_exit();
                    return GLib.SOURCE_REMOVE;
                });
                process.communicate_utf8_async(null, cancellable, (source, result) => {
                    if (timeoutId) {
                        GLib.source_remove(timeoutId);
                        timeoutId = 0;
                    }
                    cancellable.disconnect(cancelId);
                    try {
                        const [, output] = source.communicate_utf8_finish(result);
                        finish(source.get_successful(), output);
                    } catch (_) {
                        finish(false);
                    }
                });
            } catch (_) {
                finish(false);
            }
        });
    }

    _updateConnectionStatus(name, connectionName, state, cancellable) {
        if (this._connectionCancellable !== cancellable || cancellable.is_cancelled())
            return;
        let changed = false;
        if (this._connectionNames[name] !== connectionName) {
            this._connectionNames[name] = connectionName;
            delete this._connectionLengths[name];
            changed = true;
        }
        const previousState = this._connectionStates[name];
        if (previousState?.enabled !== state.enabled ||
            previousState?.strength !== state.strength) {
            this._connectionStates[name] = state;
            changed = true;
        }
        if (changed)
            this._queueLayout();
    }

    async _refreshConnections() {
        if (this._disabling)
            return;
        if (this._connectionRefreshPending) {
            this._connectionRefreshQueued = true;
            return;
        }
        this._connectionRefreshPending = true;
        const cancellable = this._connectionCancellable;
        await Promise.all([
            Promise.all([
                this._runConnectionCommand(
                    ['nmcli', '--wait', '3', '--terse', 'radio', 'wifi'], cancellable),
                this._runConnectionCommand(['nmcli', '--wait', '3', '--terse', '--escape', 'yes',
                    '--fields', 'ACTIVE,SIGNAL,SSID', 'device', 'wifi', 'list', '--rescan', 'no'],
                cancellable),
            ]).then(([power, list]) => {
                const connection = list.successful
                    ? this._parseWifiConnection(list.output) : {name: '', strength: null};
                this._updateConnectionStatus('wifi', connection.name, {
                    enabled: power.successful
                        ? power.output.trim().toLowerCase() === 'enabled' : null,
                    strength: connection.strength,
                }, cancellable);
            }),
            Promise.all([
                this._runConnectionCommand(
                    ['bluetoothctl', 'show'], cancellable),
                this._runConnectionCommand(
                    ['bluetoothctl', 'devices', 'Connected'], cancellable),
            ]).then(([power, devices]) => {
                this._updateConnectionStatus('bluetooth', devices.successful
                    ? this._parseConnectionName('bluetooth', devices.output) : '', {
                    enabled: power.successful
                        ? /^\s*Powered:\s+yes\s*$/imu.test(power.output) : null,
                }, cancellable);
            }),
        ]);
        if (this._connectionCancellable === cancellable) {
            this._connectionRefreshPending = false;
            if (this._connectionRefreshQueued && !this._disabling) {
                this._connectionRefreshQueued = false;
                this._refreshConnections();
            }
        }
    }

    _dockItemLength(item) {
        if (item.kind === 'workspaces')
            return this._workspacePagerLength();
        if (item.kind === 'date-time')
            return this._dateTimeItemLength(item.name);
        if (item.kind === 'key-count')
            return KEY_COUNT_ITEM_LENGTH;
        const name = this._connectionName(item.name);
        if (!name)
            return DOCK_CONFIG.buttonSize;
        this._connectionLengths ??= {};
        if (!this._connectionLengths[item.name]) {
            const label = this._connectionLabel(name);
            // Measure with the dock's theme and font, just like the visible label.
            this._dock.add_child(label);
            this._connectionLengths[item.name] = Math.max(DOCK_CONFIG.buttonSize,
                Math.ceil(label.get_preferred_width(-1)[1]) + DOCK_CONFIG.iconSize + 16);
            label.destroy();
        }
        return this._connectionLengths[item.name];
    }

    _connectionLabel(name) {
        const characters = Array.from(name);
        return new St.Label({
            text: characters.slice(0, 12).join('') + (characters.length > 12 ? '...' : ''),
            style_class: 'zhyprbola-dock-connection-label',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
        });
    }

    _createPanelButton({iconName, accessibleName, panelName}) {
        const statusIconName = ['wifi', 'bluetooth'].includes(panelName)
            ? this._connectionIconName(panelName) : iconName;
        const icon = new St.Icon({
            gicon: this._panelGicon(statusIconName),
            style_class: 'zhyprbola-dock-icon',
        });
        this._panelIcons.set(statusIconName, icon);
        icon.connect('destroy', () => {
            if (this._panelIcons?.get(statusIconName) === icon) this._panelIcons.delete(statusIconName);
        });

        const button = new St.Button({
            style_class: 'zhyprbola-dock-button',
            child: icon,
            can_focus: true,
            reactive: true,
            track_hover: true,
            accessible_name: this._connectionAccessibleName(panelName, accessibleName),
        });
        button._panelName = panelName;
        if (panelName === 'battery')
            new BatteryIndicator(icon, button);
        const name = this._connectionName(panelName);
        if (name) {
            const vertical = [DockPosition.LEFT, DockPosition.RIGHT].includes(this._dockPosition);
            const length = this._dockItemLength({name: panelName});
            const label = this._connectionLabel(name);
            label.clutter_text.ellipsize = Pango.EllipsizeMode.NONE;
            const content = new St.BoxLayout({
                style_class: 'zhyprbola-dock-connection-row',
                vertical: false,
                width: length,
                height: DOCK_CONFIG.buttonSize,
            });
            let child = content;
            if (vertical)
                child = this._createVerticalDockContent(content, length);
            button.set_child(child);
            icon.set_size(DOCK_CONFIG.iconSize, DOCK_CONFIG.iconSize);
            icon.y_align = Clutter.ActorAlign.CENTER;
            icon.y_expand = false;
            label.y_align = Clutter.ActorAlign.CENTER;
            label.y_expand = false;
            content.add_child(icon);
            content.add_child(label);
            button.accessible_name = this._connectionAccessibleName(panelName, accessibleName);
            button.set_size(vertical ? DOCK_CONFIG.buttonSize : length,
                vertical ? length : DOCK_CONFIG.buttonSize);
        }

        button.connect('clicked', () => {
            if (panelName === 'power')
                this._openPowerMenu(button);
            else if (panelName === 'search')
                this._openWindowSearch();
            else if (panelName === 'components')
                this._openQuickMenu(button);
            else if (panelName === 'sound')
                this._openSoundMenu(button);
            else if (panelName === 'brightness')
                this._openBrightnessMenu(button);
            else if (panelName === 'battery')
                this._openBatteryMenu(button);
            else
                this._openPanel(panelName);
        });
        return this._trackComponentButton(button);
    }

    _watchWorkspaces() {
        global.workspace_manager.connectObject(
            'active-workspace-changed', () => {
                // Fallback for a Key Visualizer whose creation was missed.
                for (const window of global.display.list_all_windows())
                    this._stickKeyVisualizer(window);
                this._updateShowDesktopState();
                this._refreshWorkspaceIndicators();
            },
            'notify::n-workspaces', () => {
                this._refreshWorkspaceIndicators();
                this._queueLayout();
            },
            'workspaces-reordered', () => this._refreshWorkspaceIndicators(), this);
    }

    _workspaceCount() {
        return Math.max(1, global.workspace_manager?.n_workspaces ?? 1);
    }

    _workspacePagerLength() {
        return this._workspaceCount() * WORKSPACE_PAGER.cellSize + WORKSPACE_PAGER.activeExtra;
    }

    _activateWorkspace(index) {
        const manager = global.workspace_manager;
        if (!manager || index < 0 || index >= manager.n_workspaces ||
            index === manager.get_active_workspace_index())
            return;
        manager.get_workspace_by_index(index)?.activate(global.get_current_time());
    }

    _refreshWorkspaceIndicators() {
        for (const pager of this._workspaceIndicators ?? [])
            pager._syncWorkspaces();
    }

    _createWorkspacePager(vertical) {
        const pager = new St.BoxLayout({
            style_class: 'zhyprbola-workspaces',
            vertical,
            accessible_name: 'Workspaces',
        });
        this._workspaceIndicators ??= new Set();
        this._workspaceIndicators.add(pager);
        pager.connect('destroy', () => this._workspaceIndicators?.delete(pager));
        pager._syncWorkspaces = () => {
            const count = this._workspaceCount();
            const active = global.workspace_manager?.get_active_workspace_index() ?? 0;
            const buttons = pager.get_children();
            for (const button of buttons.slice(count))
                button.destroy();
            for (let index = buttons.length; index < count; index++) {
                const dot = new St.Widget({
                    style_class: 'zhyprbola-workspace-dot',
                    x_align: Clutter.ActorAlign.CENTER,
                    y_align: Clutter.ActorAlign.CENTER,
                });
                const button = new St.Button({
                    style_class: 'zhyprbola-workspace-button',
                    child: dot,
                    reactive: true,
                    can_focus: true,
                    track_hover: true,
                });
                button.connect('clicked', () => this._activateWorkspace(index));
                this._trackComponentButton(button);
                pager.add_child(button);
            }
            for (const [index, button] of pager.get_children().entries()) {
                const selected = index === active;
                const cellLength = WORKSPACE_PAGER.cellSize +
                    (selected ? WORKSPACE_PAGER.activeExtra : 0);
                const dotLength = WORKSPACE_PAGER.dotSize +
                    (selected ? WORKSPACE_PAGER.activeExtra : 0);
                button.checked = selected;
                button.accessible_name = `Workspace ${index + 1}${selected ? ' (current)' : ''}`;
                button.set_size(vertical ? DOCK_CONFIG.buttonSize : cellLength,
                    vertical ? cellLength : DOCK_CONFIG.buttonSize);
                const [dot] = button.get_children();
                dot.set_size(vertical ? WORKSPACE_PAGER.dotSize : dotLength,
                    vertical ? dotLength : WORKSPACE_PAGER.dotSize);
            }
            const length = this._workspacePagerLength();
            pager.set_size(vertical ? DOCK_CONFIG.buttonSize : length,
                vertical ? length : DOCK_CONFIG.buttonSize);
        };
        pager._syncWorkspaces();
        return pager;
    }

    _createVerticalDockContent(content, length, styleClass = '') {
        // Center the content at its natural height before rotating the frame.
        // Giving St.Label the full dock height leaves its text at the top,
        // which becomes a sideways offset after rotation.
        const frame = new St.Widget({
            layout_manager: new Clutter.BinLayout(),
            width: length,
            height: DOCK_CONFIG.buttonSize,
        });
        content.x_align = Clutter.ActorAlign.CENTER;
        content.y_align = Clutter.ActorAlign.CENTER;
        frame.add_child(content);
        frame.set_pivot_point(0.5, 0.5);
        frame.set_rotation_angle(Clutter.RotateAxis.Z_AXIS, -90);
        frame.set_position((DOCK_CONFIG.buttonSize - length) / 2,
            (length - DOCK_CONFIG.buttonSize) / 2);
        const widget = new St.Widget({
            style_class: styleClass,
            layout_manager: new Clutter.FixedLayout(),
            width: DOCK_CONFIG.buttonSize,
            height: length,
        });
        widget.add_child(frame);
        return widget;
    }

    _createDateTimeWidget(name, vertical) {
        const length = this._dateTimeItemLength(name);
        const label = new St.Label({
            text: name === 'date-display' ? this._formatDockDate() : this._formatDockTime(),
            style_class: 'zhyprbola-dock-datetime-label',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
        });
        label.clutter_text.ellipsize = Pango.EllipsizeMode.END;
        this._dateTimeLabels.set(name, label);
        label.connect('destroy', () => {
            if (this._dateTimeLabels?.get(name) === label) this._dateTimeLabels.delete(name);
        });
        let child = label;
        if (vertical) {
            label.width = length - 8;
            child = this._createVerticalDockContent(label, length,
                'zhyprbola-dock-datetime');
        }
        const button = new St.Button({
            style_class: 'zhyprbola-dock-button zhyprbola-dock-datetime-button',
            child,
            can_focus: true,
            reactive: true,
            track_hover: true,
            accessible_name: name === 'date-display' ? 'Date settings' : 'Time settings',
        });
        button.set_size(vertical ? DOCK_CONFIG.buttonSize : length,
            vertical ? length : DOCK_CONFIG.buttonSize);
        button.connect('clicked', () => this._openDateTimeSettings());
        return this._trackComponentButton(button);
    }

    _createKeyCountWidget(vertical) {
        const label = new St.Label({
            text: this._keyCountText(),
            style_class: 'zhyprbola-dock-datetime-label zhyprbola-dock-key-count-label',
            x_align: Clutter.ActorAlign.CENTER,
            y_align: Clutter.ActorAlign.CENTER,
        });
        label.clutter_text.ellipsize = Pango.EllipsizeMode.END;
        this._keyCountLabels.add(label);
        label.connect('destroy', () => this._keyCountLabels?.delete(label));
        let child = label;
        if (vertical) {
            label.width = KEY_COUNT_ITEM_LENGTH - 8;
            child = this._createVerticalDockContent(label, KEY_COUNT_ITEM_LENGTH,
                'zhyprbola-dock-datetime zhyprbola-dock-key-count');
        }
        const button = new St.Button({
            style_class: 'zhyprbola-dock-button zhyprbola-dock-datetime-button ' +
                'zhyprbola-dock-key-count-button',
            child,
            can_focus: true,
            reactive: true,
            track_hover: true,
            accessible_name: 'Daily key count; open key statistics',
        });
        button.set_size(vertical ? DOCK_CONFIG.buttonSize : KEY_COUNT_ITEM_LENGTH,
            vertical ? KEY_COUNT_ITEM_LENGTH : DOCK_CONFIG.buttonSize);
        button.connect('clicked', () => this._openKeyCountMenu(button));
        return this._trackComponentButton(button);
    }

    _openDateTimeSettings() {
        try {
            GLib.mkdir_with_parents(GLib.path_get_dirname(this._settingsSectionRequestPath),
                0o700);
            GLib.file_set_contents(this._settingsSectionRequestPath,
                `${GLib.get_monotonic_time()}:date-time\n`);
        } catch (error) {
            logError(error, 'Failed to select Date & Time settings');
        }
        const window = global.display.list_all_windows()
            .find(item => item?.get_title() === PANEL_TITLES.settings);
        if (!window?.has_focus())
            this._openPanel('settings');
    }

    _openWindowSearch() {
        // Same action as Super+O; plain Overview when that extension is off.
        const search = Main.extensionManager.lookup(SUPER_O_SEARCH_UUID)?.stateObj;
        if (typeof search?.toggle === 'function')
            search.toggle();
        else
            Main.overview.toggle();
    }

    _panelGicon(name, color = '#ffffff') {
        // The strongest Wi-Fi state uses the regular Wi-Fi artwork.
        const iconName = name === 'wifi-strong' ? 'wifi' : name;
        const key = `${iconName}:${color.toLowerCase()}`;
        const cached = this._panelGicons.get(key);
        if (cached)
            return cached;
        const path = GLib.build_filenamev([this.path, 'icons', `${iconName}.svg`]);
        try {
            let source = this._panelIconSources.get(iconName);
            if (!source) {
                const [, contents] = GLib.file_get_contents(path);
                source = new TextDecoder().decode(contents);
                this._panelIconSources.set(iconName, source);
            }
            const svg = source.replace(/#fff(?:fff)?\b/gi, color);
            const icon = Gio.BytesIcon.new(new GLib.Bytes(new TextEncoder().encode(svg)));
            this._panelGicons.set(key, icon);
            return icon;
        } catch (error) {
            logError(error, `Failed to color Zhyprbola icon: ${name}`);
            return new Gio.FileIcon({file: Gio.File.new_for_path(path)});
        }
    }

    _renderDockRegion(name, length, vertical, slot, center = length / 2) {
        const group = this._dockGroupsByName.get(name);
        if (!group)
            return;
        const items = this._dockItems.get(name) ?? [];
        const state = `${length}:${items.length}:${vertical}:${slot}:${center}:` +
            JSON.stringify(items.map(item => item.kind === 'workspaces'
                ? [item.name, this._workspaceCount()] : item.kind === 'app'
                ? `${item.appGroup ?? name}:${this._itemOrderKey(item)}` : [item.name, this._connectionName(item.name),
                    this._connectionIconName(item.name)]));
        const renderKey = item => `${item.appGroup ?? name}:${this._itemOrderKey(item)}`;
        const appButtons = new Map(group.get_children()
            .filter(child => child._delegate?.key)
            .map(child => [`${child._delegate.groupName}:${child._delegate.key}`, child]));
        const componentKey = item => JSON.stringify([vertical, item.kind, item.name,
            this._dockItemLength(item), this._connectionName(item.name), this._connectionIconName(item.name)]);
        const componentButtons = new Map(group.get_children()
            .filter(child => child._dockComponentKey)
            .map(child => [child._dockComponentKey, child]));
        if (this._dockRenderState.get(name) === state) {
            for (const item of items) {
                const button = item.kind === 'app'
                    ? appButtons.get(renderKey(item)) : null;
                if (button)
                    this._updateAppButton(button, item);
            }
            return;
        }

        this._overflowMenu?.destroy();
        this._overflowMenu = null;
        const itemLengths = items.map(item => this._dockItemLength(item));
        const preferred = itemLengths.reduce((sum, size) => sum + size, 0) +
            Math.max(0, items.length - 1) * DOCK_CONFIG.groupSpacing;
        const overflow = preferred > length;
        const itemLimit = length - (overflow
            ? DOCK_CONFIG.buttonSize + DOCK_CONFIG.groupSpacing : 0);
        let visibleCount = 0;
        let used = 0;
        for (const itemLength of itemLengths) {
            const next = used + (visibleCount ? DOCK_CONFIG.groupSpacing : 0) + itemLength;
            if (next > itemLimit)
                break;
            used = next;
            visibleCount++;
        }
        const visibleKeys = new Set(items.slice(0, visibleCount)
            .filter(item => item.kind === 'app').map(renderKey));
        const visibleComponents = new Set(items.slice(0, visibleCount)
            .filter(item => item.kind !== 'app').map(componentKey));
        for (const child of group.get_children()) {
            if (child._delegate
                ? !visibleKeys.has(`${child._delegate.groupName}:${child._delegate.key}`)
                : !visibleComponents.has(child._dockComponentKey))
                child.destroy();
        }
        for (const item of items.slice(0, visibleCount)) {
            const existing = item.kind === 'app'
                ? appButtons.get(renderKey(item)) : componentButtons.get(componentKey(item));
            if (existing) {
                if (item.kind === 'app') this._updateAppButton(existing, item);
                group.set_child_at_index(existing, items.indexOf(item));
                continue;
            }
            const button = item.kind === 'input-source'
                ? this._createInputSourceButton()
                : item.kind === 'workspaces'
                ? this._createWorkspacePager(vertical)
                : item.kind === 'date-time'
                ? this._createDateTimeWidget(item.name, vertical)
                : item.kind === 'key-count'
                ? this._createKeyCountWidget(vertical)
                : item.kind === 'panel'
                ? this._createPanelButton({iconName: item.name,
                    accessibleName: item.label, panelName: item.name})
                : this._createAppButton(item, item.appGroup ?? name);
            if (item.kind !== 'app') button._dockComponentKey = componentKey(item);
            group.insert_child_at_index(button, items.indexOf(item));
        }
        if (overflow) {
            const more = new St.Button({
                style_class: 'zhyprbola-dock-button zhyprbola-dock-more',
                child: new St.Icon({icon_name: 'view-more-symbolic',
                    style_class: 'zhyprbola-dock-icon'}),
                can_focus: true,
                reactive: true,
                track_hover: true,
                accessible_name: `More ${name}`,
            });
            more._dockOverflow = true;
            more.connect('clicked', () =>
                this._showOverflow(more,
                    (this._dockItems.get(name) ?? []).slice(visibleCount)));
            group.add_child(more);
        }

        used += overflow ? DOCK_CONFIG.buttonSize +
            (visibleCount ? DOCK_CONFIG.groupSpacing : 0) : 0;
        const offset = slot === 0 ? 0 : slot === 1
            ? Math.min(Math.max(0, length - used), Math.max(0, Math.floor(center - used / 2)))
            : length - used;
        group.set_size(vertical ? DOCK_CONFIG.buttonSize : used,
            vertical ? used : DOCK_CONFIG.buttonSize);
        group.set_position(vertical ? 0 : Math.max(0, offset),
            vertical ? Math.max(0, offset) : 0);
        this._dockRenderState.set(name, state);
    }

    _styleOverflowAction(menu, action, color) {
        action.add_style_class_name('zhyprbola-overflow-item');
        action.set_style(`color: ${color};`);
        action.label.set_style(`color: ${color};`);
        action.connect('notify::hover', () => {
            // GNOME focuses hovered rows. Release that pointer-acquired focus
            // on leave so :focus cannot keep the highlight after hover ends.
            if (!action.hover && action.has_key_focus()) {
                action.active = false;
                menu.actor.grab_key_focus();
            }
        });
    }

    _showOverflow(button, items) {
        if (this._overflowMenu?.sourceActor === button) {
            this._overflowMenu.toggle();
            return;
        }
        this._overflowMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const menu = new PopupMenu.PopupMenu(button, 0.5, side);
        const theme = THEMES.find(item => item.name === this._themeName) ?? THEMES[0];
        menu.actor.add_style_class_name('zhyprbola-overflow-menu');
        menu.actor.add_style_class_name(`zhyprbola-overflow-${theme.name}`);
        menu.box.set_style(`background-color: ${menuSurface(theme)}; color: ${menuAccent(theme)};`);
        const addAction = (label, callback, icon) => {
            // A null icon still creates the same icon column for text-only rows.
            const action = menu.addAction(label, callback, icon ?? null);
            this._styleOverflowAction(menu, action, menuAccent(theme));
            return action;
        };
        for (const item of items) {
            if (item.kind === 'workspaces') {
                const active = global.workspace_manager.get_active_workspace_index();
                for (let index = 0; index < this._workspaceCount(); index++) {
                    addAction(`Workspace ${index + 1}${index === active ? ' (current)' : ''}`,
                        () => this._activateWorkspace(index),
                        this._panelGicon(item.name, menuAccent(theme)));
                }
                continue;
            }
            if (item.kind === 'date-time') {
                const value = item.name === 'date-display'
                    ? this._formatDockDate() : this._formatDockTime();
                addAction(`${item.label}: ${value}`,
                    () => this._openDateTimeSettings(),
                    this._panelGicon(item.name, menuAccent(theme)));
                continue;
            }
            if (item.kind === 'key-count') {
                addAction(this._keyCountText(),
                    () => this._openKeyCountMenu(button),
                    this._panelGicon(item.name, menuAccent(theme)));
                continue;
            }
            const icon = item.kind !== 'app'
                ? this._panelGicon(this._connectionIconName(item.name), menuAccent(theme))
                : item.app.get_icon();
            const action = addAction(item.label, () => {
                if (item.name === 'power') {
                    GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
                        if (this._dock)
                            this._openPowerMenu(button);
                        return GLib.SOURCE_REMOVE;
                    });
                } else if (item.name === 'search') {
                    GLib.idle_add_once(GLib.PRIORITY_DEFAULT_IDLE, () =>
                        this._dock && this._openWindowSearch());
                } else if (item.name === 'components') {
                    GLib.idle_add_once(GLib.PRIORITY_DEFAULT_IDLE, () =>
                        this._dock && this._openQuickMenu(button));
                } else if (item.kind === 'input-source') {
                    GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
                        if (this._dock)
                            this._openInputSourceMenu(button);
                        return GLib.SOURCE_REMOVE;
                    });
                } else if (item.kind === 'panel')
                    item.name === 'sound' ? this._openSoundMenu(button)
                        : item.name === 'brightness' ? this._openBrightnessMenu(button)
                            : item.name === 'battery' ? this._openBatteryMenu(button)
                            : this._openPanel(item.name);
                else
                    item.window ? this._activateWindow(item.window) : this._activateApp(item.app);
            }, icon);
            if (item.kind === 'panel' && item.name === 'battery') {
                new BatteryIndicator(action._icon, action, theme.iconColor, info => {
                    action.label.text = info.present
                        ? `Battery: ${info.percentage === null ? 'Charge unknown' : `${info.percentage}%`} · ${info.status}`
                        : info.status;
                }, true);
            }
        }
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._overflowMenu = menu;
        menu.open();
    }

    _openQuickMenu(button) {
        if (this._quickMenu?.sourceActor === button) {
            this._quickMenu.toggle();
            return;
        }
        this._quickMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const menu = new PopupMenu.PopupMenu(button, 0.5, side);
        const theme = THEMES.find(item => item.name === this._themeName);
        menu.actor.add_style_class_name('zhyprbola-quick-menu');
        menu.actor.add_style_class_name(`zhyprbola-quick-${theme.name}`);
        const item = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false});
        const grid = new St.BoxLayout({vertical: true,
            x_align: Clutter.ActorAlign.CENTER,
            style_class: 'zhyprbola-quick-grid'});
        const names = this._dockComponents.quick;
        let columns = 1;
        if (names.length === 0) {
            grid.add_child(new St.Label({text: 'No quick components',
                style_class: 'zhyprbola-quick-empty'}));
        } else {
            const rowCount = Math.ceil(names.length / QUICK_MENU_CONFIG.maxColumns);
            columns = Math.ceil(names.length / rowCount);
            for (let start = 0; start < names.length; start += columns) {
                const row = new St.BoxLayout({
                    x_align: Clutter.ActorAlign.CENTER,
                    style_class: 'zhyprbola-quick-row',
                });
                for (const name of names.slice(start, start + columns)) {
                    const icon = new St.Icon({
                        gicon: this._panelGicon(this._connectionIconName(name)),
                        style_class: 'zhyprbola-quick-icon',
                    });
                    const buttonItem = new St.Button({
                        child: icon,
                        style_class: 'zhyprbola-quick-button',
                        reactive: true,
                        can_focus: true,
                        track_hover: true,
                        accessible_name: this._connectionAccessibleName(
                            name, new Map(DOCK_COMPONENTS).get(name)),
                    });
                    if (name === 'battery')
                        new BatteryIndicator(icon, buttonItem);
                    buttonItem.connect('clicked', () => {
                        menu.close();
                        GLib.idle_add_once(GLib.PRIORITY_DEFAULT_IDLE, () => {
                            if (!this._dock)
                                return;
                            if (name === 'power')
                                this._openPowerMenu(button);
                            else if (name === 'search')
                                this._openWindowSearch();
                            else if (name === 'input-source')
                                this._openInputSourceMenu(button);
                            else if (name === 'sound')
                                this._openSoundMenu(button);
                            else if (name === 'brightness')
                                this._openBrightnessMenu(button);
                            else if (name === 'battery')
                                this._openBatteryMenu(button);
                            else
                                this._openPanel(name);
                        });
                    });
                    row.add_child(buttonItem);
                }
                grid.add_child(row);
            }
        }
        // Let the rows determine the natural width. St adds CSS padding outside
        // a declared width, so including it here would reserve it twice.
        menu.box.set_style(`background-color: ${menuSurface(theme)}; color: ${menuAccent(theme)}; ` +
            'min-width: 0px;');
        item.set_style('min-width: 0px;');
        item.add_child(grid);
        menu.addMenuItem(item);
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._quickMenu = menu;
        menu.open();
    }

    _openSoundMenu(button) {
        if (this._soundMenu?.sourceActor === button) {
            this._soundMenu.toggle();
            return;
        }
        this._soundMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const theme = THEMES.find(item => item.name === this._themeName) ?? THEMES[0];
        const menu = new SoundMenu(button, side, menuAccent(theme), menuSurface(theme));
        menu.actor.add_style_class_name(`zhyprbola-menu-${theme.name}`);
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._soundMenu = menu;
        menu.open();
    }

    _openKeyCountMenu(button) {
        if (this._keyCountMenu?.sourceActor === button) {
            if (this._keyCountMenu.isOpen)
                this._keyCountMenu.close(BoxPointer.PopupAnimation.NONE);
            else
                this._keyCountMenu.open(BoxPointer.PopupAnimation.NONE);
            return;
        }
        this._keyCountMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const theme = THEMES.find(item => item.name === this._themeName) ?? THEMES[0];
        const menu = new PopupMenu.PopupMenu(button, 0.5, side);
        menu.actor.add_style_class_name('zhyprbola-key-count-menu');
        menu.actor.add_style_class_name(`zhyprbola-key-count-${theme.name}`);
        menu.box.set_style(`background-color: ${menuSurface(theme)}; color: ${menuAccent(theme)};`);
        const title = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false});
        title.add_style_class_name('zhyprbola-key-count-summary');
        title.add_child(new St.Label({
            text: 'Key Statistics',
            style_class: 'zhyprbola-key-count-title',
        }));
        menu.addMenuItem(title);
        const format = new Intl.NumberFormat('en-US');
        this._keyCountStatLabels = new Map();
        for (const stat of this._keyCountStats()) {
            const item = new PopupMenu.PopupBaseMenuItem({
                reactive: true,
                can_focus: true,
            });
            item.add_style_class_name('zhyprbola-key-count-choice');
            item.add_child(new St.Label({
                text: stat.label,
                style_class: 'zhyprbola-key-count-name',
                x_expand: true,
                x_align: Clutter.ActorAlign.START,
            }));
            const value = new St.Label({
                text: format.format(stat.value),
                style_class: 'zhyprbola-key-count-value',
                x_align: Clutter.ActorAlign.END,
            });
            this._keyCountStatLabels.set(stat.key, value);
            item.add_child(value);
            item.connect('activate', () => {
                this._keyCountStatKey = stat.key;
                this._refreshKeyCountLabels();
                this._saveKeyCount();
                menu.close(BoxPointer.PopupAnimation.NONE);
            });
            menu.addMenuItem(item);
        }
        const status = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false});
        const statusLabel = new St.Label({text: '', style_class: 'zhyprbola-key-count-name'});
        status.add_style_class_name('zhyprbola-key-count-choice');
        status.add_child(statusLabel);
        menu.addMenuItem(status);
        this._keyCountStatusLabel = statusLabel;
        this._setKeyCounterReady(this._keyCountReady);
        menu.actor.connect('destroy', () => {
            if (this._keyCountStatusLabel === statusLabel) {
                this._keyCountStatusLabel = null;
                this._keyCountAccessItem = null;
            }
        });
        const access = new PopupMenu.PopupBaseMenuItem({reactive: true, can_focus: true});
        access.add_style_class_name('zhyprbola-key-count-choice');
        access.add_child(new St.Label({text: 'Allow keyboard access…',
            style_class: 'zhyprbola-key-count-name'}));
        access.connect('activate', () => this._grantKeyCountAccess());
        menu.addMenuItem(access);
        this._keyCountAccessItem = access;
        this._refreshKeyCountAccess();
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._keyCountMenu = menu;
        menu.open(BoxPointer.PopupAnimation.NONE);
    }

    _openBrightnessMenu(button) {
        if (this._brightnessMenu?.sourceActor === button) {
            this._brightnessMenu.toggle();
            return;
        }
        this._brightnessMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const theme = THEMES.find(item => item.name === this._themeName) ?? THEMES[0];
        const menu = new BrightnessMenu(button, side, menuAccent(theme), menuSurface(theme));
        menu.actor.add_style_class_name(`zhyprbola-menu-${theme.name}`);
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._brightnessMenu = menu;
        menu.open();
    }

    _openBatteryMenu(button) {
        if (this._batteryMenu?.sourceActor === button) {
            this._batteryMenu.toggle();
            return;
        }
        this._batteryMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const theme = THEMES.find(item => item.name === this._themeName) ?? THEMES[0];
        const menu = new BatteryMenu(button, side, menuAccent(theme), menuSurface(theme));
        menu.actor.add_style_class_name(`zhyprbola-menu-${theme.name}`);
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._batteryMenu = menu;
        menu.open();
    }

    _openPowerMenu(button) {
        if (this._powerMenu?.sourceActor === button) {
            this._powerMenu.toggle();
            return;
        }
        this._powerMenu?.destroy();
        const side = {
            [DockPosition.LEFT]: St.Side.RIGHT,
            [DockPosition.RIGHT]: St.Side.LEFT,
            [DockPosition.TOP]: St.Side.BOTTOM,
            [DockPosition.BOTTOM]: St.Side.TOP,
        }[this._dockPosition];
        const menu = new PopupMenu.PopupMenu(button, 0.5, side);
        const theme = THEMES.find(item => item.name === this._themeName) ?? THEMES[0];
        menu.actor.add_style_class_name('zhyprbola-overflow-menu');
        menu.actor.add_style_class_name(`zhyprbola-overflow-${theme.name}`);
        menu.actor.add_style_class_name('zhyprbola-power-menu');
        menu.actor.add_style_class_name(`zhyprbola-power-${this._themeName}`);
        menu.box.set_style(`background-color: ${menuSurface(theme)}; color: ${menuAccent(theme)};`);
        const addAction = (label, callback) => {
            const item = menu.addAction(label, callback);
            this._styleOverflowAction(menu, item, menuAccent(theme));
        };
        addAction('Power Off', () => this._sessionBusCall(
            'org.gnome.SessionManager', '/org/gnome/SessionManager',
            'org.gnome.SessionManager', 'Shutdown'));
        addAction('Restart', () => this._sessionBusCall(
            'org.gnome.SessionManager', '/org/gnome/SessionManager',
            'org.gnome.SessionManager', 'Reboot'));
        addAction('Log Out', () => this._sessionBusCall(
            'org.gnome.SessionManager', '/org/gnome/SessionManager',
            'org.gnome.SessionManager', 'Logout',
            new GLib.Variant('(u)', [0])));
        Main.uiGroup.add_child(menu.actor);
        menu.actor.hide();
        this._menuManager.addMenu(menu);
        this._powerMenu = menu;
        menu.open();
    }

    _sessionBusCall(destination, path, interfaceName, method, parameters = null) {
        Gio.DBus.session.call(destination, path, interfaceName, method, parameters,
            null, Gio.DBusCallFlags.NONE, -1, null, (connection, result) => {
                try {
                    connection.call_finish(result);
                } catch (error) {
                    logError(error, `Failed to call ${interfaceName}.${method}`);
                }
            });
    }

    _openPanel(panelName, fromSettings = false) {
        if (panelName === 'screenshots') {
            this._screenshotEdge?.toggle();
            return;
        }
        if (panelName === 'sound' || panelName === 'brightness' || panelName === 'battery') {
            const buttons = this._dockButtons();
            const source = buttons.find(button => button._panelName === panelName)
                ?? buttons.find(button => button._panelName === 'components') ?? this._dock;
            if (source) {
                if (panelName === 'brightness')
                    this._openBrightnessMenu(source);
                else if (panelName === 'battery')
                    this._openBatteryMenu(source);
                else
                    this._openSoundMenu(source);
            }
            return;
        }
        const title = PANEL_TITLES[panelName];
        const existingWindow = global.display.list_all_windows()
            .find(window => window && (window.get_title() === title ||
                (panelName === 'bluetooth' && window.get_title() === 'Zhyprbola Panel')));

        if (existingWindow) {
            this._setPanelAnimationTarget(existingWindow);
            if (fromSettings && !existingWindow.minimized &&
                global.display.focus_window?.get_title() === PANEL_TITLES.settings &&
                this._windowBeforeSettings === existingWindow)
                existingWindow.minimize();
            else
                this._activateWindow(existingWindow);
            return;
        }

        if (this._pendingPanels.has(panelName))
            return;

        const launcher = Gio.File.new_for_path(
            GLib.build_filenamev([this.path, 'panel-command.sh']));

        if (!launcher.query_exists(null)) {
            logError(new Error(`Missing panel launcher: ${launcher.get_path()}`));
            return;
        }

        const pendingPanels = this._pendingPanels;
        pendingPanels.add(panelName);
        try {
            const process = Gio.Subprocess.new(
                ['bash', launcher.get_path(), panelName],
                Gio.SubprocessFlags.NONE);
            if (panelName === 'settings')
                this._placeSettingsOnFirstOpen();
            process.wait_async(null, (source, result) => {
                try {
                    source.wait_finish(result);
                } catch (error) {
                    logError(error, `Failed to wait for Zhyprbola panel: ${panelName}`);
                } finally {
                    pendingPanels.delete(panelName);
                }
            });
        } catch (error) {
            pendingPanels.delete(panelName);
            logError(error, `Failed to open Zhyprbola panel: ${panelName}`);
        }
    }

    _placeSettingsOnFirstOpen() {
        if (this._settingsPlacementId)
            GLib.source_remove(this._settingsPlacementId);

        let attempts = 0;
        this._settingsPlacementId = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 50, () => {
            const window = global.display.list_all_windows()
                .find(item => item.get_title() === PANEL_TITLES.settings);
            const frame = window?.get_frame_rect();
            const actor = window?.get_compositor_private();
            if (actor?.mapped && frame.width > 0 && frame.height > 0) {
                this._moveSettingsNearDock(window, frame);
                this._settingsPlacementId = 0;
                return GLib.SOURCE_REMOVE;
            }
            if (++attempts >= 100) {
                this._settingsPlacementId = 0;
                return GLib.SOURCE_REMOVE;
            }
            return GLib.SOURCE_CONTINUE;
        });
    }

    _moveSettingsNearDock(window, frame) {
        const monitor = Main.layoutManager.primaryMonitor;
        if (!this._dock || !monitor)
            return;

        const gap = 12;
        const margin = 12;
        const settingsRegion = this._dockLayout?.regions.findIndex(items => items.includes('settings'));
        const regionName = this._regionNames()[settingsRegion >= 0 ? settingsRegion : 2] ?? 'zhyprbola';
        const region = this._dockRegions?.get(regionName) ?? this._dock;
        const [regionX, regionY] = region.get_transformed_position();
        const [regionWidth, regionHeight] = region.get_transformed_size();
        const [dockX, dockY] = this._dock.get_transformed_position();
        const [dockWidth, dockHeight] = this._dock.get_transformed_size();
        const area = Main.layoutManager.getWorkAreaForMonitor(monitor.index);
        let x = dockX + dockWidth + gap;
        let y = regionY + regionHeight - frame.height;

        switch (this._dockPosition) {
        case DockPosition.RIGHT:
            x = dockX - frame.width - gap;
            break;
        case DockPosition.TOP:
            x = regionX + regionWidth - frame.width;
            y = dockY + dockHeight + gap;
            break;
        case DockPosition.BOTTOM:
            x = regionX + regionWidth - frame.width;
            y = dockY - frame.height - gap;
            break;
        default:
            break;
        }

        x = Math.max(area.x + margin,
            Math.min(x, area.x + area.width - frame.width - margin));
        y = Math.max(area.y + margin,
            Math.min(y, area.y + area.height - frame.height - margin));
        window.move_frame(true, x, y);
    }

    _queueLayout() {
        if (this._disabling || this._layoutIdleId)
            return;

        this._layoutIdleId = GLib.idle_add(GLib.PRIORITY_DEFAULT_IDLE, () => {
            this._layoutIdleId = 0;
            this._layoutDock();
            return GLib.SOURCE_REMOVE;
        });
    }

    _dockRegionLengths(required, available) {
        const lengths = required.map((_, index) =>
            Math.floor(available * (index + 1) / required.length) -
            Math.floor(available * index / required.length));
        // Start with equal regions, then borrow only unused space. Each donor
        // retains enough room for its own contents, including gaps and handles.
        for (let index = 0; index < required.length; index++) {
            let needed = required[index] - lengths[index];
            if (needed <= 0)
                continue;
            const donors = lengths.map((_, donor) => donor)
                .sort((a, b) => Math.abs(a - index) - Math.abs(b - index));
            for (const donor of donors) {
                const borrowed = Math.min(needed, Math.max(0, lengths[donor] - required[donor]));
                lengths[index] += borrowed;
                lengths[donor] -= borrowed;
                needed -= borrowed;
                if (needed === 0)
                    break;
            }
        }
        return lengths;
    }

    _layoutDock() {
        if (!this._dock || this._dockInteractions.size > 0)
            return;
        if (this._dockRebuildPending) {
            this._rebuildDock();
            return;
        }

        const monitor = Main.layoutManager.primaryMonitor;
        if (!monitor)
            return;

        const vertical = [DockPosition.LEFT, DockPosition.RIGHT]
            .includes(this._dockPosition);
        const thickness = DOCK_CONFIG.buttonSize;
        const width = vertical ? thickness : monitor.width;
        const height = vertical ? monitor.height : thickness;
        const available = Math.max(0, (vertical ? height : width) - 2 * DOCK_CONFIG.padding);
        const regionNames = this._regionNames();
        const reserves = regionNames.map((name, index) => index === regionNames.length - 1
            ? SHOW_DESKTOP_SIZE
            : (this._dockItems.get(name)?.length ? DOCK_CONFIG.groupSpacing : 0));
        const required = regionNames.map((name, index) => {
            const items = this._dockGroupsByName.has(name) ? this._dockItems.get(name) ?? [] : [];
            return items.reduce((sum, item) => sum + this._dockItemLength(item), 0)
                + Math.max(0, items.length - 1) * DOCK_CONFIG.groupSpacing + reserves[index];
        });
        const regionLengths = this._dockRegionLengths(required, available);
        let regionStart = 0;
        for (const [index, name] of regionNames.entries()) {
            const regionLength = regionLengths[index];
            const region = this._dockRegions.get(name);
            region.set_size(vertical ? DOCK_CONFIG.buttonSize : regionLength,
                vertical ? regionLength : DOCK_CONFIG.buttonSize);
            this._renderDockRegion(name, Math.max(0, regionLength - reserves[index]),
                vertical, index, available / 2 - regionStart);
            regionStart += regionLength;
        }
        this._dock.set_size(width, height);

        let x = monitor.x;
        let y = monitor.y;

        switch (this._dockPosition) {
        case DockPosition.LEFT:
            break;
        case DockPosition.RIGHT:
            x = monitor.x + monitor.width - width;
            break;
        case DockPosition.TOP:
            break;
        case DockPosition.BOTTOM:
            y = monitor.y + monitor.height - height;
            break;
        default:
            break;
        }

        this._dock.set_position(x, y);
        // A separate chrome actor bypasses dock padding and reaches both screen
        // edges at the final corner, regardless of the Region 3 icon contents.
        this._showDesktopButton.set_style(vertical
            ? 'border-top-width: 1px; border-left-width: 0;'
            : 'border-left-width: 1px; border-top-width: 0;');
        this._showDesktopButton.set_size(vertical ? thickness : SHOW_DESKTOP_SIZE,
            vertical ? SHOW_DESKTOP_SIZE : thickness);
        this._showDesktopButton.set_position(
            vertical ? x : monitor.x + monitor.width - SHOW_DESKTOP_SIZE,
            vertical ? monitor.y + monitor.height - SHOW_DESKTOP_SIZE : y);
        this._layoutEdgeSpectrum();
        this._updateDockBarrier();
        this._queuePanelAnimationTargets();
    }
}
