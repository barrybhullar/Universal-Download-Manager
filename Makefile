CXX = clang++
CXXFLAGS = -std=c++20 -O3 -Wall -Wextra -Wpedantic \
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
       src/storage/Database.cpp \
       src/net/ExtensionBridge.cpp \
       src/ui/DownloadConfirmationDialog.mm \
       src/ui/PopoutDownloader.mm \
       src/ui/PreferencesWindow.mm \
       src/ui/MainWindow.mm \
       src/main.mm

OBJS = $(SRCS:.cpp=.o)
OBJS := $(OBJS:.mm=.o)

TARGET = build/UDM

APP_BUNDLE ?= build/Universal Downloader Manager.app
APP_CONTENTS = $(APP_BUNDLE)/Contents
APP_MACOS = $(APP_CONTENTS)/MacOS
APP_RESOURCES = $(APP_CONTENTS)/Resources

all: $(TARGET) bundle

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

%.o: %.mm
	$(CXX) $(CXXFLAGS) -fobjc-arc -c $< -o $@

$(TARGET): $(OBJS)
	@mkdir -p build
	$(CXX) $(OBJS) $(LDFLAGS) -o $(TARGET)
	@echo "Build successful: $(TARGET)"

bundle: $(TARGET)
	@mkdir -p "$(APP_MACOS)"
	@mkdir -p "$(APP_RESOURCES)"
	@cp $(TARGET) "$(APP_MACOS)/UDM"
	@if [ -f "assets/AppIcon.icns" ]; then \
		cp "assets/AppIcon.icns" "$(APP_RESOURCES)/AppIcon.icns"; \
	elif [ -f "../turbobond/assets/icon.icns" ]; then \
		cp "../turbobond/assets/icon.icns" "$(APP_RESOURCES)/AppIcon.icns"; \
	fi
	@echo '<?xml version="1.0" encoding="UTF-8"?>' > "$(APP_CONTENTS)/Info.plist"
	@echo '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' >> "$(APP_CONTENTS)/Info.plist"
	@echo '<plist version="1.0"><dict>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleExecutable</key><string>UDM</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleIconFile</key><string>AppIcon</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleIdentifier</key><string>com.udm.universaldownloader</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleName</key><string>Universal Downloader Manager</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundlePackageType</key><string>APPL</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>CFBundleShortVersionString</key><string>2.0</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>LSMinimumSystemVersion</key><string>14.0</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>NSHighResolutionCapable</key><true/>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>NSDownloadsFolderUsageDescription</key><string>Universal Downloader Manager requires access to your Downloads folder to save downloaded files.</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '  <key>NSDocumentsFolderUsageDescription</key><string>Universal Downloader Manager requires access to your Documents folder to save downloaded files.</string>' >> "$(APP_CONTENTS)/Info.plist"
	@echo '</dict></plist>' >> "$(APP_CONTENTS)/Info.plist"
	@codesign --force --deep --sign - "$(APP_BUNDLE)"
	@echo "Packaged and codesigned: $(APP_BUNDLE)"

dmg: bundle
	@mkdir -p build/dmg_root
	@rm -rf build/dmg_root/*
	@cp -R "$(APP_BUNDLE)" "build/dmg_root/"
	@ln -sf /Applications "build/dmg_root/Applications"
	@hdiutil create -volname "Universal Downloader Manager" -srcfolder "build/dmg_root" -ov -format UDZO "build/UniversalDownloaderManager.dmg"
	@rm -rf "build/dmg_root"
	@echo "Created DMG: build/UniversalDownloaderManager.dmg"

install: bundle
	@mkdir -p "/Applications"
	@rm -rf "/Applications/Universal Downloader Manager.app"
	@cp -R "$(APP_BUNDLE)" "/Applications/"
	@echo "Installed to /Applications/Universal Downloader Manager.app"

clean:
	rm -f $(OBJS) $(TARGET)
	rm -rf build
