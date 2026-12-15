# zhyprbola

<p>
  <img src="assets/zhyprbola-logo.png" alt="Zhyprbola logo" width="49%">
</p>

<p>
  <img src="assets/zhyprbola-preview-v0_1_0.png" alt="Zhyprbola v0.1.0" width="49%">
  <img src="assets/zhyprbola-preview_01.png" alt="Zhyprbola desktop preview" width="49%">
  <img src="assets/zhyprbola-preview_02.png" alt="Zhyprbola desktop preview" width="49%">
  <img src="assets/zhyprbola-preview_03.png" alt="Zhyprbola desktop preview" width="49%">
</p>

## Stack

```text
Shell:   GNOME Shell Extension (GJS)
Panels:  Qt Quick / QML
Backend: C++ / Qt
Build:   qmake6 + make
```

## Setup

```bash
# Debian/Ubuntu base tools
sudo apt install qt6-base-dev qt6-declarative-dev qmake6 gnome-shell-extensions \
    libxkbcommon-dev libglib2.0-dev acl python3

# Optional runtime helpers
sudo apt install qml6-module-qtquick-controls playerctl cava network-manager bluez

# Optional brightness control for external monitors with DDC/CI enabled
sudo apt install ddcutil

# Optional AT-SPI support for Key Visualizer
# GNOME may deny global keyboard monitoring
sudo apt install gjs gir1.2-atspi-2.0 gir1.2-gtk-4.0
```

## Run

```bash
# ---------- bash ---------- #

# Build, install, and enable the dock; if it doesn't update, log out and back in
make dock

# `make dock` copies the default settings on a fresh install and keeps any
# existing configuration.
```

[Default settings](defaults/dock-settings)

## Optional

```bash
# ---------- bash ---------- #

# Run these commands from the project directory.

# Install the dock and apply the defaults after backing up the current settings
make dock-override-settings

# Restore the settings from the latest override backup
make dock-restore-settings

# Disable the dock while keeping the extension installed
make dock-disable

# Enable the installed dock again
make dock-enable

# Uninstall the local GNOME extension
# Removing the dock keeps the project files and settings in ~/.config/zhyprbola.
# Run `make dock` to build, reinstall, and enable it again.
make dock-remove
```

## Documentation

- [Documentation](docs/README.md)
- [Development](docs/development.md)
- [Key Capture and Security](docs/key-capture.md)
- [v0.1.0](docs/release/v0.1.0.md)

## MIT [License](LICENSE)
