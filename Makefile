CXX = clang++
CXXFLAGS = -std=c++20 -g -O3 -Wall -Wextra -Wpedantic -MMD -MP \
           -I/opt/homebrew/include -I./src \
           -D_DARWIN_C_SOURCE \
           -DTORRENT_LINKING_SHARED \
           -DBOOST_ASIO_NO_DEPRECATED \
           -DBOOST_SYSTEM_USE_UTF8 \
           -DTORRENT_ABI_VERSION=2 \
           -DTORRENT_USE_OPENSSL \
           -DTORRENT_USE_LIBCRYPTO \
           -DTORRENT_SSL_PEERS

LDFLAGS = -L/opt/homebrew/lib \
          -framework Cocoa \
          -framework AppKit \
          -framework QuartzCore \
          -framework Network \
          -lcurl \
          -lsqlite3 \
          -ltorrent-rasterbar \
          -lssl \
          -lcrypto

SRCS = src/core/NetworkInterface.cpp \
       src/core/DownloadTask.cpp \
       src/core/TorrentEngine.cpp \
       src/core/Orchestrator.cpp \
       src/core/Updater.cpp \
       src/storage/Database.cpp \
       src/net/ExtensionBridge.cpp \
       src/ui/DownloadConfirmationDialog.mm \
       src/ui/PopoutDownloader.mm \
       src/ui/PreferencesWindow.mm \
       src/ui/MainWindow.mm \
       src/main.mm

OBJ_DIR = build/obj
OBJS = $(patsubst src/%.cpp,$(OBJ_DIR)/%.o,$(filter %.cpp,$(SRCS))) \
       $(patsubst src/%.mm,$(OBJ_DIR)/%.o,$(filter %.mm,$(SRCS)))

TARGET = build/UDM
NATIVE_HOST = build/udm_native_host

APP_BUNDLE ?= build/Universal Download Manager.app
APP_CONTENTS = $(APP_BUNDLE)/Contents
APP_MACOS = $(APP_CONTENTS)/MacOS
APP_RESOURCES = $(APP_CONTENTS)/Resources

all: $(TARGET) $(NATIVE_HOST) bundle

-include $(OBJS:.o=.d)

$(OBJ_DIR)/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJ_DIR)/%.o: src/%.mm
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -fobjc-arc -c $< -o $@

$(TARGET): $(OBJS)
	@mkdir -p build
	$(CXX) $(OBJS) -o $(TARGET) $(LDFLAGS)
	@echo "Build successful: $(TARGET)"

$(NATIVE_HOST): src/net/udm_native_host.cpp
	@mkdir -p build
	$(CXX) -std=c++20 -O2 -Wall -Wextra -Wpedantic src/net/udm_native_host.cpp -o $(NATIVE_HOST)
	@echo "Build successful: $(NATIVE_HOST)"

bundle: $(TARGET) $(NATIVE_HOST)
	@mkdir -p "$(APP_MACOS)"
	@mkdir -p "$(APP_RESOURCES)"
	cp $(TARGET) "$(APP_MACOS)/UDM"
	cp $(NATIVE_HOST) "$(APP_MACOS)/udm_native_host"
	chmod +x "$(APP_MACOS)/udm_native_host"
	@if [ -f "assets/AppIcon.icns" ]; then \
		cp "assets/AppIcon.icns" "$(APP_RESOURCES)/AppIcon.icns"; \
	elif [ -d "assets/UDM.iconset" ]; then \
		iconutil -c icns assets/UDM.iconset -o "$(APP_RESOURCES)/AppIcon.icns"; \
	fi
	@echo '<?xml version="1.0" encoding="UTF-8"?>' > "$(APP_CONTENTS)/Info.plist"
	@echo '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' >> "$(APP_CONTENTS)/Info.plist"
	@echo '<plist version="1.0"><dict>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleExecutable</key><string>UDM</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleIconFile</key><string>AppIcon</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleIdentifier</key><string>com.sirradudes.udm</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleName</key><string>Universal Download Manager</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleDisplayName</key><string>Universal Download Manager</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundlePackageType</key><string>APPL</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleShortVersionString</key><string>2.2.9</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>LSMinimumSystemVersion</key><string>14.0</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>NSHighResolutionCapable</key><true/>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>NSDownloadsFolderUsageDescription</key><string>Universal Download Manager requires access to your Downloads folder to save downloaded files.</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>NSDocumentsFolderUsageDescription</key><string>Universal Download Manager requires access to your Documents folder to save downloaded files.</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleDocumentTypes</key>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <array>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '    <dict>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>CFBundleTypeName</key><string>BitTorrent Document</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>CFBundleTypeRole</key><string>Editor</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>LSHandlerRank</key><string>Owner</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>CFBundleTypeExtensions</key><array><string>torrent</string></array>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>CFBundleTypeMIMETypes</key><array><string>application/x-bittorrent</string></array>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '    </dict>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  </array>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleURLTypes</key>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <array>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '    <dict>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>CFBundleURLName</key><string>BitTorrent Magnet Link</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>CFBundleURLSchemes</key><array><string>magnet</string></array>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '      <key>LSHandlerRank</key><string>Owner</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '    </dict>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  </array>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '</dict></plist>' >> "$(APP_CONTENTS)/Info.plist"
	@codesign --force --deep --sign - "$(APP_BUNDLE)"
	@echo "Packaged and codesigned: $(APP_BUNDLE)"

dmg: bundle
	@mkdir -p build/dmg_root
	@rm -rf build/dmg_root/*
	@cp -R "$(APP_BUNDLE)" "build/dmg_root/"
	@ln -sf /Applications "build/dmg_root/Applications"
	@hdiutil create -volname "Universal Download Manager" -srcfolder "build/dmg_root" -ov -format UDZO "build/UniversalDownloaderManager.dmg"
	@rm -rf "build/dmg_root"
	@echo "Created DMG: build/UniversalDownloaderManager.dmg"

install: bundle
	@mkdir -p "/Applications"
	@rm -rf "/Applications/Universal Download Manager.app"
	@cp -R "$(APP_BUNDLE)" "/Applications/"
	@echo "Installed to /Applications/Universal Download Manager.app"
	@./scripts/install_native_host.sh || true

clean:
	rm -f $(OBJS) $(OBJS:.o=.d) $(TARGET)
	find src -type f \( -name '*.o' -o -name '*.d' \) -delete
	rm -rf build

TEST_CORE_SRCS = src/storage/Database.cpp \
                 src/core/NetworkInterface.cpp \
                 src/core/TorrentEngine.cpp \
                 src/core/DownloadTask.cpp \
                 src/core/Orchestrator.cpp \
                 src/core/Updater.cpp \
                 src/net/ExtensionBridge.cpp

test: $(NATIVE_HOST)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) $(TEST_CORE_SRCS) tests/test_suite.cpp -o build/test_suite $(LDFLAGS)
	$(CXX) $(CXXFLAGS) $(TEST_CORE_SRCS) tests/test_audit_suite.cpp -o build/test_audit_suite $(LDFLAGS)
	$(CXX) $(CXXFLAGS) $(TEST_CORE_SRCS) tests/test_download_bonding.cpp -o build/test_download_bonding $(LDFLAGS)
	@echo "=== Running UDM Unit Tests ==="
	./build/test_suite
	@echo "=== Running UDM Audit & Regression Suite ==="
	./build/test_audit_suite
	@echo "=== Validating Extension Manifest & Scripts ==="
	python3 -c "import json; m=json.load(open('extension/manifest.json')); assert m['manifest_version']==3; print('[PASS] extension/manifest.json v' + m['version'] + ' valid')"
	@if command -v node >/dev/null 2>&1; then \
		node --check extension/background.js && \
		node --check extension/content.js && \
		node --check extension/document_sniffer.js && \
		node --check extension/popup.js && \
		echo "[PASS] Extension JS syntax verified"; \
	fi
	@echo "=== All Tests Passed Successfully! ==="
