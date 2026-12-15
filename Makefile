.PHONY: run-panel install-app dock dock-override-settings dock-restore-settings dock-enable dock-disable dock-remove check build

QMLLINT := $(shell command -v qmllint || command -v /usr/lib/qt6/bin/qmllint)

build: build/key-capture-evdev
	@mkdir -p build
	@cd build && qmake6 ../zhyprbola.pro && $(MAKE)

build/key-capture-evdev: scripts/key-capture-evdev.cpp
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra -DQT_NO_KEYWORDS $(shell pkg-config --cflags Qt6Core gio-2.0 xkbcommon) $< -o $@ $(shell pkg-config --libs Qt6Core gio-2.0 xkbcommon)

install-app: build
	./scripts/install-app

run-panel: install-app
	./scripts/run-panel bluetooth

dock: build
	./scripts/install-app
	./scripts/install-extension
	./scripts/dock-settings $(if $(filter dock-override-settings,$(MAKECMDGOALS)),override,install)
	./scripts/enable-dock

dock-override-settings: dock

dock-restore-settings:
	./scripts/dock-settings restore
	@if gnome-extensions list --active 2>/dev/null | grep -Fxq 'zhyprbola@znnn.local'; then \
		./scripts/enable-dock; \
	fi

dock-enable:
	./scripts/enable-dock

dock-disable:
	gnome-extensions disable zhyprbola@znnn.local

dock-remove:
	gnome-extensions uninstall zhyprbola@znnn.local

check:
	@for file in Main.qml PanelHost.qml EdgeSpectrum.qml ScreenshotHost.qml components/*.qml; do $(QMLLINT) "$$file" || exit 1; done
