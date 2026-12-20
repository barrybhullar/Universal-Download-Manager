# Universal Download Manager (UDM)

High-speed multi-interface download manager for macOS with browser extension integration, video/audio stream capture, BitTorrent/magnet support, and built-in GitHub Releases auto-updates.

## Download & Install (macOS 14+)

1. Download **`UniversalDownloaderManager.dmg`** and **`udm-extension.zip`** from the [Latest Release](https://github.com/barrybhullar/Universal-Download-Manager/releases/latest).
2. Open `UniversalDownloaderManager.dmg` and drag **Universal Download Manager.app** into **Applications**.
3. Launch **Universal Download Manager** from Applications (runs in the macOS top menu bar when closed).

### Browser Extension Setup

#### Chrome, Brave, Edge, Vivaldi, Opera
1. Unzip `udm-extension.zip` into a permanent folder.
2. Open `chrome://extensions` (or `brave://extensions` / `edge://extensions`), enable **Developer mode**, and click **Load unpacked** → select the unzipped extension folder.
3. Run `install_native_host.sh` from the release assets to enable automatic app launch when UDM is closed.

#### Mozilla Firefox (121+)
1. Unzip `udm-extension.zip` into a permanent folder.
2. Open `about:debugging#/runtime/this-firefox` → click **Load Temporary Add-on...** → select `manifest.json` (or install signed `.xpi` when published).
3. Run `install_native_host.sh` to register `~/Library/Application Support/Mozilla/NativeMessagingHosts/com.sirradudes.udm.host.json`.

## Features
- Multi-connection & multi-interface network bonding for maximum download speed
- Built-in **Auto-Updater** (checks GitHub Releases, verifies SHA-256 checksum, and installs updates automatically)
- Unified browser extension video card (8K to 360p, WAV, MP3) + floating video download button
- Auto-launch desktop app from browser extension via Native Messaging
- Background menu bar mode (hides from Dock when window is closed)
- Categorized downloads (`Video`, `Audio`, `Compressed`, `Documents`, `Programs`, `Torrents`)
- Duplicate & on-disk file conflict resolution (`Replace`, `Auto-Rename`, `Reveal in Finder`)

## Checksums
Verify downloads against `checksums.sha256` included in each release.
