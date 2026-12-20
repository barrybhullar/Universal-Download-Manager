# Universal Download Manager (UDM)

High-speed multi-interface download manager for macOS with browser extension integration, video/audio stream capture, and BitTorrent/magnet support.

## Download & Install (macOS 14+)

1. Download **`UniversalDownloaderManager.dmg`** and **`udm-extension.zip`** from the [Latest Release](https://github.com/barrybhullar/Universal-Download-Manager/releases/latest).
2. Open `UniversalDownloaderManager.dmg` and drag **Universal Download Manager.app** into **Applications**.
3. Launch **Universal Download Manager** from Applications (runs in the macOS top menu bar when closed).

### Browser Extension Setup (Chrome, Brave, Edge, Vivaldi, Opera)
1. Unzip `udm-extension.zip` into a permanent folder.
2. Open `chrome://extensions` (or `brave://extensions` / `edge://extensions`), enable **Developer mode**, and click **Load unpacked** → select the unzipped extension folder.
3. To enable automatic app launch when UDM is closed, run `install_native_host.sh` from the release assets (or pass your extension ID: `./install_native_host.sh <EXTENSION_ID>`).

## Features
- Multi-connection & multi-interface network bonding for maximum download speed
- Unified browser extension video card (8K to 360p, WAV, MP3) + floating video download button
- Auto-launch desktop app from browser extension via Native Messaging
- Background menu bar mode (hides from Dock when window is closed)
- Categorized downloads (`Video`, `Audio`, `Compressed`, `Documents`, `Programs`, `Torrents`)
- Duplicate & on-disk file conflict resolution (`Replace`, `Auto-Rename`, `Reveal in Finder`)

## Checksums
Verify downloads against `checksums.sha256` included in each release.
