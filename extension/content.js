// UDM Content Script: Media detection, sleek icon-only floating download trigger, and download interceptor

(function () {
    if (window.__udm_injected) return;
    window.__udm_injected = true;

    // Track detected media items on this page
    const detectedStreams = new Map();
    let latestYouTubeFormats = null;
    let isAutoCaptureEnabled = true;
    let activeVideoStream = null;
    let activeAudioStream = null;
    const streamByQuality = new Map();

    function recordStream(mediaItem) {
        if (!mediaItem || !mediaItem.url) return;
        if (mediaItem.url.startsWith('blob:') || mediaItem.url.startsWith('data:')) return;

        detectedStreams.set(mediaItem.url, mediaItem);
        if (mediaItem.type === 'audio') {
            activeAudioStream = mediaItem;
        } else {
            activeVideoStream = mediaItem;
        }
        if (mediaItem.qualityLabel) {
            streamByQuality.set(mediaItem.qualityLabel, mediaItem);
        }
    }

    // Load user settings with full media and document extensions
    let isExtensionMasterActive = true;
    let cachedCaptureTypes = ['exe', 'zip', 'rar', '7z', 'dmg', 'iso', 'tar', 'gz', 'pkg', 'bin', 'apk', 'msi', 'pdf', 'doc', 'docx', 'xls', 'xlsx', 'ppt', 'pptx', 'torrent', 'mkv', 'mp4', 'avi', 'mov', 'webm', 'flv', 'm4v', 'mp3', 'flac', 'wav', 'aac', 'ogg', 'm4a'];
    chrome.storage.local.get({
        extensionEnabled: true,
        autoMediaPanel: true,
        capture_file_types: 'EXE ZIP RAR 7Z DMG ISO TAR GZ PKG BIN APK MSI PDF DOC DOCX XLS XLSX PPT PPTX TORRENT MKV MP4 AVI MOV WEBM FLV M4V MP3 FLAC WAV AAC OGG M4A'
    }, (res) => {
        isExtensionMasterActive = res.extensionEnabled !== false;
        isAutoCaptureEnabled = res.autoMediaPanel !== false;
        if (res.capture_file_types) {
            cachedCaptureTypes = res.capture_file_types.toLowerCase().split(/\s+/).filter(Boolean);
        }
        if (!isExtensionMasterActive) {
            removeExistingFloatingBars();
        }
    });
    chrome.storage.onChanged.addListener((changes) => {
        if (changes.extensionEnabled !== undefined) {
            isExtensionMasterActive = changes.extensionEnabled.newValue !== false;
            if (!isExtensionMasterActive) {
                removeExistingFloatingBars();
            } else {
                scanAndHookMediaElements();
            }
        }
        if (changes.capture_file_types) {
            cachedCaptureTypes = (changes.capture_file_types.newValue || '').toLowerCase().split(/\s+/).filter(Boolean);
        }
        if (changes.autoMediaPanel !== undefined) {
            isAutoCaptureEnabled = changes.autoMediaPanel.newValue !== false;
        }
    });

    // Inject document_sniffer.js into webpage context for direct YouTube player & stream hooking
    try {
        const s = document.createElement('script');
        s.src = chrome.runtime.getURL('document_sniffer.js');
        s.onload = () => s.remove();
        (document.head || document.documentElement).appendChild(s);
    } catch (_) {}

    function formatBytes(bytes) {
        if (!bytes || bytes <= 0) return '';
        if (bytes >= 1073741824) return (bytes / 1073741824).toFixed(1) + ' GB';
        if (bytes >= 1048576) return (bytes / 1048576).toFixed(1) + ' MB';
        if (bytes >= 1024) return (bytes / 1024).toFixed(0) + ' KB';
        return bytes + ' B';
    }

    // Clean page title for proper media filename
    function getCleanPageTitle(mediaType = 'video') {
        let title = '';

        // 1. YouTube specific
        const ytTitle = document.querySelector('h1.ytd-watch-metadata yt-formatted-string') ||
                        document.querySelector('#title h1') ||
                        document.querySelector('.ytp-title-link');
        if (ytTitle && ytTitle.innerText) {
            title = ytTitle.innerText.trim();
        }

        // 2. OpenGraph or Twitter meta
        if (!title) {
            const ogTitle = document.querySelector('meta[property="og:title"]') ||
                            document.querySelector('meta[name="twitter:title"]');
            if (ogTitle && ogTitle.content) {
                title = ogTitle.content.trim();
            }
        }

        // 3. Document title fallback
        if (!title && document.title) {
            title = document.title.trim();
        }

        if (!title) {
            title = mediaType === 'audio' ? 'Audio_Download' : 'Video_Download';
        }

        // Strip common site brand suffixes
        title = title.replace(/\s*[-–—|]\s*(YouTube|Vimeo|Dailymotion|TikTok|Instagram|Facebook|Twitter|X|SoundCloud|Reddit).*/i, '');
        // Strip illegal filename characters
        title = title.replace(/[\\/:*?"<>|]+/g, ' ').replace(/\s+/g, ' ').trim();
        return title;
    }

    // Listen for media detected from page-level document_sniffer.js
    window.addEventListener('message', (event) => {
        if (!event.data || event.data.source !== 'UDM_SNIFFER') return;

        if (event.data.type === 'YOUTUBE_FORMATS_DETECTED') {
            latestYouTubeFormats = event.data;
            if (event.data.formats) {
                event.data.formats.forEach((f) => {
                    if (f.url && !f.url.startsWith('blob:') && !f.url.startsWith('data:')) {
                        recordStream({
                            url: f.url,
                            type: f.type,
                            qualityLabel: f.quality,
                            sizeBytes: f.sizeBytes
                        });
                    }
                });
            }
            const activePlayer = document.querySelector('video#movie_player, .html5-video-player video, video');
            if (activePlayer) {
                showFloatingDownloadBar(activePlayer, null, false);
            }
            return;
        }

        if (event.data.type === 'MEDIA_DETECTED') {
            const { url, mediaType, quality } = event.data;
            if (!url || url.startsWith('blob:') || url.startsWith('data:') || detectedStreams.has(url)) return;

            const cleanTitle = getCleanPageTitle(mediaType);
            const ext = mediaType === 'audio' ? 'mp3' : 'mp4';
            const mediaItem = {
                id: 'sniff_' + Math.random().toString(36).substring(2, 9),
                url: url,
                title: cleanTitle,
                filename: quality ? `${cleanTitle} [${quality}].${ext}` : `${cleanTitle}.${ext}`,
                ext: ext.toUpperCase(),
                type: mediaType,
                qualityLabel: quality,
                sizeBytes: 0,
                detectedAt: Date.now()
            };

            recordStream(mediaItem);

            try {
                chrome.runtime.sendMessage({
                    action: 'mediaDetectedFromDOM',
                    media: mediaItem
                });
            } catch (_) {}

            const activeMedia = document.querySelector('video:not([paused]), audio:not([paused])') || currentTargetMedia;
            if (activeMedia) {
                showFloatingDownloadBar(activeMedia, mediaItem, mediaType === 'audio');
            }
        }
    });

    // 1. DOM Video & Audio Observer (Strictly ignore images and non-media)
    function scanAndHookMediaElements() {
        const mediaElements = document.querySelectorAll('video, audio');
        mediaElements.forEach((el) => hookMediaElement(el));
    }

    // Global state for Singleton Floating Download Trigger
    let singletonFloatingBar = null;
    let currentTargetMedia = null;
    let currentTargetItem = null;
    let currentTargetIsAudio = false;

    function hookMediaElement(mediaEl) {
        if (mediaEl.dataset.udmHooked) return;
        mediaEl.dataset.udmHooked = 'true';

        const isAudio = mediaEl.tagName.toLowerCase() === 'audio';

        const triggerActivation = () => {
            if (mediaEl._udmDismissed) return;
            const rect = mediaEl.getBoundingClientRect();
            // Strictly ignore tiny elements (tracking beacons, invisible audio tags, thumbnail previews)
            if (rect.width > 0 && rect.height > 0 && (rect.width < 160 || rect.height < 90)) {
                return;
            }

            const src = mediaEl.currentSrc || mediaEl.src || (mediaEl.querySelector('source') ? mediaEl.querySelector('source').src : '');
            let mediaItem = null;
            if (src && !src.startsWith('blob:') && !src.startsWith('data:')) {
                const cleanTitle = getCleanPageTitle(isAudio ? 'audio' : 'video');
                const ext = isAudio ? 'mp3' : 'mp4';
                mediaItem = {
                    id: 'dom_' + Math.random().toString(36).substring(2, 9),
                    url: src,
                    title: cleanTitle,
                    filename: `${cleanTitle}.${ext}`,
                    ext: ext.toUpperCase(),
                    type: isAudio ? 'audio' : 'video',
                    sizeBytes: 0,
                    detectedAt: Date.now()
                };
                recordStream(mediaItem);

                try {
                    chrome.runtime.sendMessage({
                        action: 'mediaDetectedFromDOM',
                        media: mediaItem
                    });
                } catch (_) {}
            }

            showFloatingDownloadBar(mediaEl, mediaItem, isAudio);
        };

        // Activate when user plays the media
        mediaEl.addEventListener('play', triggerActivation);

        // Activate when user hovers over media player
        const playerContainer = mediaEl.closest('.html5-video-player, [class*="player"], .video-container, [data-player]') || mediaEl;
        playerContainer.addEventListener('mouseenter', triggerActivation, { passive: true });

        // If media is already actively playing right now, activate it
        if (!mediaEl.paused && mediaEl.readyState >= 2 && mediaEl.currentTime > 0) {
            triggerActivation();
        }
    }

    // 2. Strict Singleton Floating Download Trigger Manager
    function getOrCreateFloatingBar() {
        // Prune any duplicate or orphan trigger bars in the DOM
        const existingBars = document.querySelectorAll('.udm-video-trigger-container');
        for (let i = 0; i < existingBars.length; i++) {
            if (existingBars[i].id !== 'udm-singleton-bar') {
                existingBars[i].remove();
            }
        }

        let bar = document.getElementById('udm-singleton-bar');
        if (bar) {
            singletonFloatingBar = bar;
            return bar;
        }

        bar = document.createElement('div');
        bar.id = 'udm-singleton-bar';
        bar.className = 'udm-video-trigger-container';
        singletonFloatingBar = bar;

        bar.innerHTML = `
            <div class="udm-pill-wrapper" title="UDM Download (Drag to reposition, click to choose format)">
                <div class="udm-drag-grip" title="Click & hold to drag">
                    <svg viewBox="0 0 6 14" width="6" height="14" fill="rgba(255,255,255,0.45)">
                        <circle cx="1.5" cy="2" r="1.2"/>
                        <circle cx="4.5" cy="2" r="1.2"/>
                        <circle cx="1.5" cy="7" r="1.2"/>
                        <circle cx="4.5" cy="7" r="1.2"/>
                        <circle cx="1.5" cy="12" r="1.2"/>
                        <circle cx="4.5" cy="12" r="1.2"/>
                    </svg>
                </div>
                <div class="udm-icon-pill" title="UDM: Click to view available download resolutions & formats">
                    <svg viewBox="0 0 24 24" width="18" height="18" fill="none">
                        <circle cx="12" cy="12" r="11" fill="url(#udm_pill_grad)" stroke="rgba(255,255,255,0.3)" stroke-width="1.2"/>
                        <path d="M12 6v8m0 0l-3.5-3.5M12 14l3.5-3.5M6 17.5h12" stroke="#ffffff" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/>
                        <defs>
                            <linearGradient id="udm_pill_grad" x1="0%" y1="0%" x2="100%" y2="100%">
                                <stop offset="0%" stop-color="#0284c7"/>
                                <stop offset="100%" stop-color="#0369a1"/>
                            </linearGradient>
                        </defs>
                    </svg>
                    <span class="udm-pill-badge">UDM</span>
                </div>
                <div class="udm-pill-close" title="Hide download button for this video">✕</div>
            </div>

            <div class="udm-dropdown-menu">
                <div class="udm-menu-header">
                    <div class="udm-menu-title" title="Download Media">
                        Download Media
                    </div>
                    <div class="udm-menu-close" title="Close">✕</div>
                </div>
                <div class="udm-format-list">
                    <!-- Formats rendered dynamically -->
                </div>
            </div>
        `;

        bar.style.cssText = `
            position: fixed;
            z-index: 2147483647;
            display: flex;
            flex-direction: column;
            align-items: flex-end;
            user-select: none;
            font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
            line-height: 1.3;
        `;

        // Inject Styles once
        if (!document.getElementById('udm-trigger-styles')) {
            const styleTag = document.createElement('style');
            styleTag.id = 'udm-trigger-styles';
            styleTag.innerHTML = `
                .udm-video-trigger-container {
                    opacity: 0.20 !important;
                    transition: opacity 0.25s ease !important;
                }
                .udm-video-trigger-container:hover,
                .udm-video-trigger-container.dropdown-open,
                .udm-video-trigger-container.udm-dragging {
                    opacity: 1.0 !important;
                }
                .udm-pill-wrapper {
                    display: inline-flex;
                    align-items: center;
                    background: rgba(15, 23, 42, 0.92);
                    -webkit-backdrop-filter: blur(14px);
                    backdrop-filter: blur(14px);
                    border: 1px solid rgba(56, 189, 248, 0.45);
                    border-radius: 20px;
                    padding: 3px 6px 3px 6px;
                    box-shadow: 0 4px 16px rgba(0, 0, 0, 0.55);
                    cursor: grab;
                    user-select: none;
                    gap: 5px;
                    transition: transform 0.15s ease, background 0.15s ease, border-color 0.15s ease, box-shadow 0.15s ease;
                }
                .udm-pill-wrapper:hover {
                    transform: scale(1.05);
                    border-color: #38bdf8;
                    background: rgba(15, 23, 42, 0.98);
                    box-shadow: 0 6px 20px rgba(2, 132, 199, 0.55);
                }
                .udm-pill-wrapper:active,
                .udm-video-trigger-container.udm-dragging .udm-pill-wrapper {
                    cursor: grabbing !important;
                }
                .udm-drag-grip {
                    display: flex;
                    align-items: center;
                    justify-content: center;
                    cursor: grab;
                    padding: 2px 2px 2px 3px;
                }
                .udm-drag-grip:active,
                .udm-video-trigger-container.udm-dragging .udm-drag-grip {
                    cursor: grabbing !important;
                }
                .udm-icon-pill {
                    display: flex;
                    align-items: center;
                    gap: 5px;
                    cursor: pointer;
                    padding: 2px 4px;
                    border-radius: 12px;
                }
                .udm-pill-badge {
                    font-size: 10.5px;
                    font-weight: 700;
                    color: #38bdf8;
                    letter-spacing: 0.5px;
                    text-transform: uppercase;
                }
                .udm-pill-close {
                    width: 18px;
                    height: 18px;
                    border-radius: 50%;
                    display: flex;
                    align-items: center;
                    justify-content: center;
                    font-size: 11px;
                    font-weight: bold;
                    color: #94a3b8;
                    cursor: pointer;
                    transition: background 0.15s ease, color 0.15s ease;
                }
                .udm-pill-close:hover {
                    background: rgba(239, 68, 68, 0.3);
                    color: #f87171;
                }
                .udm-dropdown-menu {
                    display: none;
                    margin-top: 6px;
                    width: 380px;
                    background: #111827;
                    border: 1px solid rgba(56, 189, 248, 0.35);
                    border-radius: 10px;
                    box-shadow: 0 12px 32px rgba(0, 0, 0, 0.65), 0 0 15px rgba(2, 132, 199, 0.2);
                    padding: 8px 0;
                    color: #e2e8f0;
                    font-size: 12px;
                    text-align: left;
                    box-sizing: border-box;
                    max-height: 420px;
                    overflow-y: auto;
                }
                .udm-video-trigger-container.dropdown-open .udm-dropdown-menu {
                    display: block;
                    animation: udmFadeIn 0.18s ease-out;
                }
                .udm-video-trigger-container.open-up .udm-dropdown-menu {
                    position: absolute;
                    bottom: calc(100% + 6px);
                    margin-top: 0;
                    margin-bottom: 6px;
                    animation: udmFadeInUp 0.18s ease-out;
                }
                @keyframes udmFadeIn {
                    from { opacity: 0; transform: translateY(-6px); }
                    to { opacity: 1; transform: translateY(0); }
                }
                @keyframes udmFadeInUp {
                    from { opacity: 0; transform: translateY(6px); }
                    to { opacity: 1; transform: translateY(0); }
                }
                .udm-video-trigger-container.align-left {
                    align-items: flex-start;
                }
                .udm-menu-header {
                    display: flex;
                    align-items: center;
                    justify-content: space-between;
                    padding: 4px 12px 8px 12px;
                    border-bottom: 1px solid rgba(255, 255, 255, 0.1);
                    cursor: grab;
                }
                .udm-menu-header:active,
                .udm-video-trigger-container.udm-dragging .udm-menu-header {
                    cursor: grabbing !important;
                }
                .udm-menu-title {
                    font-weight: 600;
                    font-size: 11.5px;
                    color: #94a3b8;
                    white-space: nowrap;
                    overflow: hidden;
                    text-overflow: ellipsis;
                    max-width: 320px;
                }
                .udm-menu-close {
                    font-size: 12px;
                    color: #64748b;
                    cursor: pointer;
                    padding: 2px 4px;
                    border-radius: 4px;
                }
                .udm-menu-close:hover {
                    color: #ef4444;
                    background: rgba(239, 68, 68, 0.15);
                }
                .udm-menu-category {
                    font-size: 10px;
                    font-weight: 700;
                    color: #38bdf8;
                    letter-spacing: 0.5px;
                    padding: 6px 12px 2px 12px;
                    text-transform: uppercase;
                }
                .udm-format-item {
                    display: flex;
                    align-items: center;
                    justify-content: space-between;
                    padding: 7px 12px;
                    cursor: pointer;
                    transition: background 0.12s ease;
                }
                .udm-format-item:hover {
                    background: rgba(2, 132, 199, 0.22);
                    color: #ffffff;
                }
                .udm-format-left {
                    display: flex;
                    align-items: center;
                    gap: 8px;
                }
                .udm-format-badge {
                    font-size: 9.5px;
                    font-weight: 700;
                    padding: 2px 6px;
                    border-radius: 4px;
                    background: #1e293b;
                    color: #38bdf8;
                    border: 1px solid rgba(56, 189, 248, 0.3);
                }
                .udm-format-badge.uhd {
                    color: #f59e0b;
                    border-color: rgba(245, 158, 11, 0.4);
                    background: rgba(245, 158, 11, 0.15);
                }
                .udm-format-badge.qhd {
                    color: #eab308;
                    border-color: rgba(234, 179, 8, 0.4);
                    background: rgba(234, 179, 8, 0.15);
                }
                .udm-format-badge.fhd {
                    color: #38bdf8;
                    border-color: rgba(56, 189, 248, 0.4);
                    background: rgba(56, 189, 248, 0.15);
                }
                .udm-format-badge.audio {
                    color: #a855f7;
                    border-color: rgba(168, 85, 247, 0.4);
                    background: rgba(168, 85, 247, 0.15);
                }
                .udm-format-badge.m4a {
                    color: #06b6d4;
                    border-color: rgba(6, 182, 212, 0.4);
                    background: rgba(6, 182, 212, 0.15);
                }
                .udm-format-badge.wav {
                    color: #10b981;
                    border-color: rgba(16, 185, 129, 0.4);
                    background: rgba(16, 185, 129, 0.15);
                }
                .udm-format-name {
                    font-weight: 500;
                    font-size: 12px;
                }
                .udm-format-size {
                    font-size: 11px;
                    color: #64748b;
                    font-family: monospace;
                }
                .udm-menu-sep {
                    height: 1px;
                    background: rgba(255, 255, 255, 0.08);
                    margin: 4px 0;
                }
            `;
            document.head.appendChild(styleTag);
        }

        // POSITIONING: Anchor at the side of currentTargetMedia (middle-lower, never top of the video)
        function updatePosition() {
            if (!bar.isConnected) return;
            const mediaEl = currentTargetMedia;
            if (!mediaEl || !document.contains(mediaEl) || mediaEl._udmDismissed) {
                bar.style.display = 'none';
                return;
            }

            const rect = mediaEl.getBoundingClientRect();
            // Stricter minimum size: ignore invisible or tiny tracking tags / preview thumbnails
            if (rect.width < 160 || rect.height < 90 || rect.bottom < 0 || rect.top > window.innerHeight) {
                bar.style.display = 'none';
                return;
            }

            bar.style.display = 'flex';

            // If user has dragged this button, keep their custom relative offset
            if (bar._customOffset) {
                let leftPos = rect.left + bar._customOffset.offsetX;
                let topPos = rect.top + bar._customOffset.offsetY;

                // Clamp to screen viewport
                const barWidth = bar.offsetWidth || 120;
                const barHeight = bar.offsetHeight || 36;
                leftPos = Math.max(10, Math.min(window.innerWidth - barWidth - 10, leftPos));
                topPos = Math.max(10, Math.min(window.innerHeight - barHeight - 10, topPos));

                bar.style.left = `${leftPos}px`;
                bar.style.top = `${topPos}px`;
                bar.style.right = 'auto';
                bar.style.bottom = 'auto';

                if (topPos > window.innerHeight - 440) {
                    bar.classList.add('open-up');
                } else {
                    bar.classList.remove('open-up');
                }
                if (leftPos < 400) {
                    bar.classList.add('align-left');
                } else {
                    bar.classList.remove('align-left');
                }
                return;
            }

            // Check if there is a saved ratio in session storage
            let savedRatio = null;
            try {
                const raw = sessionStorage.getItem('udm_widget_pos_ratio');
                if (raw) savedRatio = JSON.parse(raw);
            } catch (_) {}

            if (savedRatio && typeof savedRatio.xRatio === 'number' && typeof savedRatio.yRatio === 'number') {
                bar._customOffset = {
                    offsetX: rect.width * savedRatio.xRatio,
                    offsetY: rect.height * savedRatio.yRatio
                };
                updatePosition();
                return;
            }

            // Default: position on the RIGHT SIDE (middle / lower-middle, strictly avoiding the top of the video)
            // Minimum 20% down or 65px below top to prevent blocking video title / channel bar
            // Maximum 80% down or 60px above bottom to prevent blocking playback controls
            const minSafeTop = rect.top + Math.max(65, rect.height * 0.20);
            const maxSafeTop = rect.bottom - Math.max(60, rect.height * 0.15);
            let topPos = rect.top + (rect.height * 0.55) - 18;
            topPos = Math.max(minSafeTop, Math.min(maxSafeTop, topPos));

            const rightPos = Math.max(14, window.innerWidth - rect.right + 14);

            bar.style.top = `${topPos}px`;
            bar.style.right = `${rightPos}px`;
            bar.style.left = 'auto';
            bar.style.bottom = 'auto';

            if (topPos > window.innerHeight - 440) {
                bar.classList.add('open-up');
            } else {
                bar.classList.remove('open-up');
            }
        }
        bar._updatePosition = updatePosition;

        window.addEventListener('scroll', updatePosition, { passive: true });
        window.addEventListener('resize', updatePosition, { passive: true });

        // DRAG AND DROP CAPABILITY
        let isMouseDown = false;
        let isDragging = false;
        let startClientX = 0;
        let startClientY = 0;
        let initialLeft = 0;
        let initialTop = 0;
        let suppressNextClick = false;

        const pillWrapper = bar.querySelector('.udm-pill-wrapper');
        const menuHeader = bar.querySelector('.udm-menu-header');

        function onDragStart(e) {
            // Don't drag if clicking close button
            if (e.target.closest('.udm-pill-close') || e.target.closest('.udm-menu-close')) {
                return;
            }
            if (e.button !== 0) return; // Left click only

            isMouseDown = true;
            isDragging = false;
            startClientX = e.clientX;
            startClientY = e.clientY;

            const rect = bar.getBoundingClientRect();
            initialLeft = rect.left;
            initialTop = rect.top;

            window.addEventListener('mousemove', onDragMove, { passive: false });
            window.addEventListener('mouseup', onDragEnd, { passive: false });
        }

        function onDragMove(e) {
            if (!isMouseDown) return;
            const dx = e.clientX - startClientX;
            const dy = e.clientY - startClientY;

            if (!isDragging && Math.hypot(dx, dy) > 4) {
                isDragging = true;
                bar.classList.add('udm-dragging');
                document.body.style.userSelect = 'none';
            }

            if (isDragging) {
                e.preventDefault();
                let newLeft = initialLeft + dx;
                let newTop = initialTop + dy;

                const barWidth = bar.offsetWidth || 120;
                const barHeight = bar.offsetHeight || 36;

                newLeft = Math.max(8, Math.min(window.innerWidth - barWidth - 8, newLeft));
                newTop = Math.max(8, Math.min(window.innerHeight - barHeight - 8, newTop));

                bar.style.left = `${newLeft}px`;
                bar.style.top = `${newTop}px`;
                bar.style.right = 'auto';
                bar.style.bottom = 'auto';

                if (newTop > window.innerHeight - 440) {
                    bar.classList.add('open-up');
                } else {
                    bar.classList.remove('open-up');
                }
                if (newLeft < 400) {
                    bar.classList.add('align-left');
                } else {
                    bar.classList.remove('align-left');
                }
            }
        }

        function onDragEnd(e) {
            if (!isMouseDown) return;
            isMouseDown = false;
            window.removeEventListener('mousemove', onDragMove);
            window.removeEventListener('mouseup', onDragEnd);
            document.body.style.userSelect = '';

            setTimeout(() => {
                bar.classList.remove('udm-dragging');
            }, 50);

            if (isDragging) {
                suppressNextClick = true;
                e.stopPropagation();
                e.preventDefault();

                // Compute and store relative offset to active media element
                if (currentTargetMedia && currentTargetMedia.getBoundingClientRect) {
                    const mRect = currentTargetMedia.getBoundingClientRect();
                    const bRect = bar.getBoundingClientRect();
                    bar._customOffset = {
                        offsetX: bRect.left - mRect.left,
                        offsetY: bRect.top - mRect.top
                    };
                    try {
                        const ratio = {
                            xRatio: (bRect.left - mRect.left) / Math.max(1, mRect.width),
                            yRatio: (bRect.top - mRect.top) / Math.max(1, mRect.height)
                        };
                        sessionStorage.setItem('udm_widget_pos_ratio', JSON.stringify(ratio));
                    } catch (_) {}
                }
            }
        }

        pillWrapper.addEventListener('mousedown', onDragStart);
        menuHeader.addEventListener('mousedown', onDragStart);

        // Click on icon toggles dropdown (unless finishing a drag gesture)
        const pill = bar.querySelector('.udm-icon-pill');
        pill.addEventListener('click', (e) => {
            e.stopPropagation();
            if (suppressNextClick) {
                suppressNextClick = false;
                return;
            }
            refreshDropdownFormats(bar, currentTargetMedia, currentTargetItem, currentTargetIsAudio);
            bar.classList.toggle('dropdown-open');
        });

        // Close button inside the floating pill dismisses widget for this video
        const pillClose = bar.querySelector('.udm-pill-close');
        pillClose.addEventListener('click', (e) => {
            e.stopPropagation();
            bar.style.display = 'none';
            if (currentTargetMedia) {
                currentTargetMedia._udmDismissed = true;
            }
        });

        // Close button inside dropdown menu
        bar.querySelector('.udm-menu-close').addEventListener('click', (e) => {
            e.stopPropagation();
            bar.classList.remove('dropdown-open');
        });

        // Click outside closes dropdown
        document.addEventListener('click', (e) => {
            if (!bar.contains(e.target)) {
                bar.classList.remove('dropdown-open');
            }
        });

        document.body.appendChild(bar);
        return bar;
    }

    // 3. Show or Update the Singleton Floating Download Bar
    function showFloatingDownloadBar(mediaEl, mediaItem, isAudio) {
        if (!isExtensionMasterActive || !isAutoCaptureEnabled) return;
        if (!document.body) return;
        if (!mediaEl || !document.contains(mediaEl) || mediaEl._udmDismissed) return;

        // Verify dimensions: ignore invisible or tiny tracking tags / preview thumbnails
        const rect = mediaEl.getBoundingClientRect();
        if (rect.width > 0 && rect.height > 0 && (rect.width < 160 || rect.height < 90)) {
            return;
        }

        currentTargetMedia = mediaEl;
        currentTargetItem = mediaItem;
        currentTargetIsAudio = isAudio;

        const bar = getOrCreateFloatingBar();
        refreshDropdownFormats(bar, currentTargetMedia, currentTargetItem, currentTargetIsAudio);
        if (typeof bar._updatePosition === 'function') {
            bar._updatePosition();
        }
    }

    // Populate or update the list of available resolutions & audio formats
    function refreshDropdownFormats(bar, mediaEl, mediaItem, isAudio) {
        const listContainer = bar.querySelector('.udm-format-list');
        if (!listContainer) return;

        const title = getCleanPageTitle(isAudio ? 'audio' : 'video');
        const titleEl = bar.querySelector('.udm-menu-title');
        if (titleEl) {
            titleEl.innerText = title;
            titleEl.title = title;
        }

        let html = '';

        // Determine download source URLs
        const defaultStreamUrl = (mediaItem && mediaItem.url && !mediaItem.url.startsWith('blob:') && !mediaItem.url.startsWith('data:')) ? mediaItem.url :
                                (activeVideoStream ? activeVideoStream.url : '');
        const defaultAudioUrl = (activeAudioStream && activeAudioStream.url) ? activeAudioStream.url : defaultStreamUrl;

        // ── 1. Video Resolutions ─────────────────────────────────────────────
        if (!isAudio) {
            html += `<div class="udm-menu-category">Video Resolutions</div>`;

            if (latestYouTubeFormats && latestYouTubeFormats.formats && latestYouTubeFormats.formats.length > 0) {
                // Real YouTube resolutions extracted directly from player response
                const videoFormats = latestYouTubeFormats.formats.filter(f => f.type === 'video');
                // Standard quality order supporting up to 8K
                const qualityWeight = {
                    '4320p': 1, '8K': 1, '8k': 1,
                    '2160p': 2, '4K': 2, '4k': 2,
                    '1440p': 3, '2K': 3, '2k': 3,
                    '1080p': 4,
                    '720p': 5,
                    '480p': 6,
                    '360p': 7,
                    '240p': 8,
                    '144p': 9
                };
                videoFormats.sort((a, b) => (qualityWeight[a.quality] || 99) - (qualityWeight[b.quality] || 99));

                if (videoFormats.length > 0) {
                    videoFormats.forEach((f) => {
                        const matchedStream = streamByQuality.get(f.quality);
                        const streamUrl = (f.url && !f.url.startsWith('blob:') && !f.url.startsWith('data:')) ? f.url :
                                          (matchedStream ? matchedStream.url : defaultStreamUrl);
                        const streamSize = f.sizeBytes || (matchedStream ? matchedStream.sizeBytes : 0);
                        const sizeStr = formatBytes(streamSize);

                        let badgeClass = '';
                        const qUpper = (f.quality || '').toUpperCase();
                        if (qUpper.includes('4320') || qUpper.includes('8K')) badgeClass = 'uhd';
                        else if (qUpper.includes('2160') || qUpper.includes('4K')) badgeClass = 'uhd';
                        else if (qUpper.includes('1440') || qUpper.includes('2K')) badgeClass = 'qhd';
                        else if (qUpper.includes('1080')) badgeClass = 'fhd';

                        html += `
                            <div class="udm-format-item" data-type="video" data-url="${streamUrl}" data-size="${streamSize}" data-quality="${f.quality}" data-ext="${f.ext || 'mp4'}">
                                <div class="udm-format-left">
                                    <span class="udm-format-badge ${badgeClass}">${f.quality}</span>
                                    <span class="udm-format-name">${f.quality} (${(f.ext || 'mp4').toUpperCase()})</span>
                                </div>
                                <span class="udm-format-size">${sizeStr}</span>
                            </div>
                        `;
                    });
                } else {
                    html += getGenericVideoFormatsHtml(defaultStreamUrl);
                }
            } else {
                html += getGenericVideoFormatsHtml(defaultStreamUrl);
            }

            html += `<div class="udm-menu-sep"></div>`;
        }

        // ── 2. Audio Formats (Including WAV Lossless & MP3 320k) ───────────────────
        html += `<div class="udm-menu-category">Audio & Music Formats</div>`;
        let dur = 0;
        if (latestYouTubeFormats && latestYouTubeFormats.durationSec) {
            dur = latestYouTubeFormats.durationSec;
        } else if (mediaEl && !isNaN(mediaEl.duration) && mediaEl.duration > 0) {
            dur = mediaEl.duration;
        }

        const baseAudioBytes = activeAudioStream ? (activeAudioStream.sizeBytes || 0) : (dur > 0 ? Math.round(dur * 16000) : 0);
        const wavBytes = dur > 0 ? Math.round(dur * 176400) : (baseAudioBytes > 0 ? baseAudioBytes * 10 : 0);
        const mp3Bytes = dur > 0 ? Math.round(dur * 40000) : (baseAudioBytes > 0 ? Math.round(baseAudioBytes * 2.5) : 0);
        const m4aBytes = baseAudioBytes;

        const wavSizeStr = formatBytes(wavBytes);
        const mp3SizeStr = formatBytes(mp3Bytes);
        const m4aSizeStr = formatBytes(m4aBytes);

        // Lossless WAV Option (Explicit user request)
        html += `
            <div class="udm-format-item" data-type="audio" data-url="${defaultAudioUrl}" data-size="${wavBytes}" data-quality="Lossless" data-ext="wav">
                <div class="udm-format-left">
                    <span class="udm-format-badge wav">WAV</span>
                    <span class="udm-format-name">Wave Lossless Audio (.wav)</span>
                </div>
                <span class="udm-format-size">${wavSizeStr || 'Lossless / Studio'}</span>
            </div>
        `;

        // High Quality MP3 (320kbps)
        html += `
            <div class="udm-format-item" data-type="audio" data-url="${defaultAudioUrl}" data-size="${mp3Bytes}" data-quality="320k" data-ext="mp3">
                <div class="udm-format-left">
                    <span class="udm-format-badge audio">MP3</span>
                    <span class="udm-format-name">High Quality MP3 (320 kbps) (.mp3)</span>
                </div>
                <span class="udm-format-size">${mp3SizeStr || '320 kbps High'}</span>
            </div>
        `;

        // Original Audio Track (.m4a)
        html += `
            <div class="udm-format-item" data-type="audio" data-url="${defaultAudioUrl}" data-size="${m4aBytes}" data-quality="Original" data-ext="m4a">
                <div class="udm-format-left">
                    <span class="udm-format-badge m4a">M4A</span>
                    <span class="udm-format-name">Original Audio Track (.m4a)</span>
                </div>
                <span class="udm-format-size">${m4aSizeStr || 'Source Track'}</span>
            </div>
        `;

        listContainer.innerHTML = html;

        // Wire item clicks
        listContainer.querySelectorAll('.udm-format-item').forEach((item) => {
            item.addEventListener('click', (e) => {
                e.stopPropagation();
                let url = item.getAttribute('data-url') || '';
                const itemType = item.getAttribute('data-type') || 'video';
                const quality = item.getAttribute('data-quality') || '';
                const ext = (item.getAttribute('data-ext') || 'mp4').toLowerCase();
                let sizeBytes = parseInt(item.getAttribute('data-size') || '0', 10);

                if (!url || url.startsWith('blob:') || url.startsWith('data:')) {
                    if (itemType === 'audio') {
                        if (activeAudioStream && activeAudioStream.url) {
                            url = activeAudioStream.url;
                            if (!sizeBytes) sizeBytes = activeAudioStream.sizeBytes || 0;
                        } else if (activeVideoStream && activeVideoStream.url) {
                            url = activeVideoStream.url;
                            if (!sizeBytes) sizeBytes = activeVideoStream.sizeBytes || 0;
                        }
                    } else {
                        const qStream = streamByQuality.get(quality);
                        if (qStream && qStream.url) {
                            url = qStream.url;
                            if (!sizeBytes) sizeBytes = qStream.sizeBytes || 0;
                        } else if (activeVideoStream && activeVideoStream.url) {
                            url = activeVideoStream.url;
                            if (!sizeBytes) sizeBytes = activeVideoStream.sizeBytes || 0;
                        }
                    }
                }

                const isYouTubePage = window.location.hostname.includes('youtube.com') || window.location.hostname.includes('youtu.be');
                const streamingDomains = ['youtube.com', 'youtu.be', 'vimeo.com', 'dailymotion.com', 'twitch.tv', 'tiktok.com', 'twitter.com', 'x.com', 'instagram.com', 'facebook.com', 'fb.watch', 'soundcloud.com', 'bilibili.com', 'rumble.com', 'kick.com', 'reddit.com', 'streamable.com'];
                const isStreamingPage = streamingDomains.some(d => window.location.hostname.includes(d));

                if (isYouTubePage) {
                    try {
                        const u = new URL(window.location.href);
                        const v = u.searchParams.get('v');
                        if (v) {
                            url = `https://www.youtube.com/watch?v=${v}`;
                        } else {
                            url = window.location.href.split('&')[0];
                        }
                    } catch (_) {
                        url = window.location.href;
                    }
                } else if (isStreamingPage) {
                    // For streaming services, ensure clean page URL is sent if detected stream is a blob or fragment
                    if (!url || url.startsWith('blob:') || url.startsWith('data:')) {
                        url = window.location.href;
                    }
                } else if (!url || url.startsWith('blob:') || url.startsWith('data:')) {
                    showNotificationToast('⚠️ Please play the video for 1 second to detect stream.');
                    return;
                }

                let formattedFilename;
                if (ext === 'wav') {
                    formattedFilename = `${title} [Lossless].wav`;
                } else if (ext === 'mp3') {
                    formattedFilename = `${title} [320k].mp3`;
                } else if (quality) {
                    formattedFilename = `${title} [${quality}].${ext}`;
                } else {
                    formattedFilename = `${title}.${ext}`;
                }

                bar.classList.remove('dropdown-open');

                chrome.runtime.sendMessage({
                    action: 'sendDownload',
                    url: url,
                    pageUrl: window.location.href,
                    filename: formattedFilename,
                    sizeBytes: sizeBytes
                }, (res) => {
                    if (res && res.success) {
                        showNotificationToast(`⬇️ UDM: Downloading "${formattedFilename}"`);
                    } else {
                        showNotificationToast('⚠️ UDM is offline. Please launch Universal Download Manager.');
                    }
                });
            });
        });
    }

    function getGenericVideoFormatsHtml(defaultUrl) {
        const presets = [
            { q: '4320p', desc: '8K Ultra HD', ext: 'mp4', badgeClass: 'uhd' },
            { q: '2160p', desc: '4K Ultra HD', ext: 'mp4', badgeClass: 'uhd' },
            { q: '1440p', desc: '2K Quad HD',  ext: 'mp4', badgeClass: 'qhd' },
            { q: '1080p', desc: 'Full HD',     ext: 'mp4', badgeClass: 'fhd' },
            { q: '720p',  desc: 'HD',          ext: 'mp4', badgeClass: 'fhd' },
            { q: '480p',  desc: 'SD',          ext: 'mp4', badgeClass: '' },
            { q: '360p',  desc: 'Mobile',      ext: 'mp4', badgeClass: '' }
        ];
        const defaultSize = activeVideoStream ? (activeVideoStream.sizeBytes || 0) : 0;
        return presets.map(p => `
            <div class="udm-format-item" data-type="video" data-url="${defaultUrl}" data-size="${defaultSize}" data-quality="${p.q}" data-ext="${p.ext}">
                <div class="udm-format-left">
                    <span class="udm-format-badge ${p.badgeClass}">${p.q}</span>
                    <span class="udm-format-name">${p.q} — ${p.desc} (${p.ext.toUpperCase()})</span>
                </div>
                <span class="udm-format-size">${formatBytes(defaultSize) || 'Direct / Best'}</span>
            </div>
        `).join('');
    }

    // 3. Listen to network-sniffed media from background.js & popup queries
    chrome.runtime.onMessage.addListener((req, sender, sendResponse) => {
        if (req.action === 'getPageDownloadLinks') {
            const files = [];
            const seenUrls = new Set();
            const downloadExts = new Set([
                'zip', 'rar', '7z', 'dmg', 'iso', 'tar', 'gz', 'bz2', 'xz', 'zst',
                'pkg', 'bin', 'apk', 'msi', 'exe', 'pdf', 'doc', 'docx', 'xls', 'xlsx',
                'ppt', 'pptx', 'mkv', 'mp4', 'avi', 'mov', 'mp3', 'wav', 'flac', 'aac'
            ]);

            const links = document.querySelectorAll('a[href]');
            links.forEach((a) => {
                const href = a.href;
                if (!href || href.startsWith('javascript:') || href.startsWith('mailto:') || href.startsWith('#')) return;
                const clean = href.split('?')[0].split('#')[0].toLowerCase();
                const ext = clean.split('.').pop();
                if (ext && downloadExts.has(ext)) {
                    if (!seenUrls.has(href)) {
                        seenUrls.add(href);
                        let text = (a.innerText || a.getAttribute('title') || a.getAttribute('aria-label') || '').trim();
                        let filename = clean.split('/').pop();
                        try { filename = decodeURIComponent(filename); } catch (_) {}
                        files.push({
                            url: href,
                            filename: filename || 'download.' + ext,
                            title: text || filename,
                            ext: ext.toUpperCase()
                        });
                    }
                }
            });
            sendResponse({ files: files.slice(0, 30) });
            return true;
        }

        if (req.action === 'mediaDetected' && req.media) {
            recordStream(req.media);
            const player = document.querySelector('video:not([paused]), audio:not([paused])') || currentTargetMedia;
            if (player) {
                showFloatingDownloadBar(player, req.media, req.media.type === 'audio');
            }
            sendResponse({ received: true });
        }
    });

    // 4. Magnet & File Extension Link Click Interceptor
    document.addEventListener('mousedown', (e) => {
        if (!isExtensionMasterActive) return;
        if (e.altKey) {
            const link = e.target.closest('a');
            if (link && link.href) {
                chrome.runtime.sendMessage({ action: 'bypassUrl', url: link.href });
            }
        }
    }, true);

    document.addEventListener('click', (e) => {
        if (!isExtensionMasterActive) return;
        const link = e.target.closest('a');
        if (!link || !link.href) return;

        const href = link.href;

        // Holding Alt / Option key bypasses UDM to download natively in the browser!
        if (e.altKey) {
            chrome.runtime.sendMessage({ action: 'bypassUrl', url: href });
            showNotificationToast('⚡ Bypassing UDM: Downloading in browser (Alt key held)');
            return;
        }

        // Magnet Link click capture
        if (href.startsWith('magnet:?xt=')) {
            e.preventDefault();
            e.stopPropagation();
            chrome.runtime.sendMessage({ action: 'sendTorrent', magnet: href });
            showNotificationToast('🧲 Sent Magnet to UDM!');
            return;
        }

        // Direct .torrent file click capture
        if (href.endsWith('.torrent') || href.includes('.torrent?')) {
            e.preventDefault();
            e.stopPropagation();
            chrome.runtime.sendMessage({ action: 'sendTorrent', magnet: href });
            showNotificationToast('⚡ Sent Torrent file to UDM!');
            return;
        }

        // Intercept user-specified file extensions from preferences (e.g. .exe, .zip, .dmg, etc.)
        if (href.startsWith('http://') || href.startsWith('https://')) {
            const rawPath = href.split('?')[0].split('#')[0];
            const cleanUrl = rawPath.toLowerCase();
            const isMatch = cachedCaptureTypes.some(ext => cleanUrl.endsWith('.' + ext));
            if (isMatch) {
                e.preventDefault();
                e.stopPropagation();
                let fn = rawPath.split('/').pop() || 'download';
                try { fn = decodeURIComponent(fn); } catch (_) {}
                chrome.runtime.sendMessage({
                    action: 'sendDownload',
                    url: href,
                    filename: fn,
                    pageUrl: window.location.href
                }, () => {
                    showNotificationToast(`⚡ Intercepted & sent to UDM: ${fn}`);
                });
                return;
            }
        }
    }, true);

    function showNotificationToast(text) {
        let toast = document.getElementById('udm-floating-toast');
        if (!toast) {
            toast = document.createElement('div');
            toast.id = 'udm-floating-toast';
            toast.style.cssText = `
                position: fixed;
                bottom: 24px;
                right: 24px;
                z-index: 2147483647;
                background: rgba(15, 23, 42, 0.95);
                -webkit-backdrop-filter: blur(16px);
                backdrop-filter: blur(16px);
                color: #fff;
                padding: 12px 18px;
                border-radius: 10px;
                border: 1px solid #38bdf8;
                box-shadow: 0 10px 25px rgba(0,0,0,0.5), 0 0 15px rgba(2,132,199,0.3);
                font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
                font-size: 13px;
                font-weight: 600;
                display: flex;
                align-items: center;
                gap: 10px;
                transition: all 0.3s cubic-bezier(0.16, 1, 0.3, 1);
                transform: translateY(20px);
                opacity: 0;
                pointer-events: none;
            `;
            document.body.appendChild(toast);
        }

        toast.innerText = text;
        toast.style.transform = 'translateY(0)';
        toast.style.opacity = '1';

        setTimeout(() => {
            toast.style.transform = 'translateY(20px)';
            toast.style.opacity = '0';
        }, 2800);
    }

    // Run DOM scanner on page load
    scanAndHookMediaElements();

    // Observe dynamically created media players (YouTube SPA navigation, modal players)
    const observer = new MutationObserver(() => {
        scanAndHookMediaElements();
    });
    observer.observe(document.documentElement, {
        childList: true,
        subtree: true
    });
})();
