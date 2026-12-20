const UDM_API = 'http://127.0.0.1:41785';

document.addEventListener('DOMContentLoaded', async () => {
    const statusBadge = document.getElementById('status-badge');
    const statusText = document.getElementById('status-text');
    const btnDownloadTab = document.getElementById('btn-download-tab');
    const inputUrl = document.getElementById('input-url');
    const btnAddUrl = document.getElementById('btn-add-url');
    const toggleAutoCapture = document.getElementById('toggle-autocapture');
    const toggleAutoMedia = document.getElementById('toggle-automedia');
    const footerDetails = document.getElementById('footer-details');
    const mediaContainer = document.getElementById('detected-media-container');
    const mediaCount = document.getElementById('media-count');
    const mediaList = document.getElementById('media-list');

    const toggleMaster = document.getElementById('toggle-master');
    const masterSwitchCard = document.getElementById('master-switch-card');
    const masterTitle = document.getElementById('master-title');
    const masterSubtitle = document.getElementById('master-subtitle');
    const btnPauseExt = document.getElementById('btn-pause-ext');
    const pauseExtIcon = document.getElementById('pause-ext-icon');
    const pauseExtLabel = document.getElementById('pause-ext-label');
    const filesContainer = document.getElementById('detected-files-container');
    const filesCount = document.getElementById('files-count');
    const filesList = document.getElementById('files-list');

    // 1. Load extension settings
    const settings = await chrome.storage.local.get({
        extensionEnabled: true,
        autoCapture: true,
        autoMediaPanel: true
    });
    toggleAutoCapture.checked = settings.autoCapture;
    toggleAutoMedia.checked = settings.autoMediaPanel;

    function updateMasterUI(enabled) {
        toggleMaster.checked = enabled;
        if (enabled) {
            masterSwitchCard.classList.remove('disabled');
            masterTitle.innerHTML = '⚡ UDM EXTENSION: ON';
            masterSubtitle.innerText = 'Automated download capture enabled';
            if (btnPauseExt) {
                btnPauseExt.classList.remove('is-paused');
                pauseExtLabel.innerText = 'Pause';
                pauseExtIcon.innerHTML = '<rect x="6" y="4" width="4" height="16" rx="1"/><rect x="14" y="4" width="4" height="16" rx="1"/>';
            }
            if (chrome.action) {
                chrome.action.setBadgeText({ text: '' });
            }
        } else {
            masterSwitchCard.classList.add('disabled');
            masterTitle.innerHTML = '⏸ UDM EXTENSION: OFF';
            masterSubtitle.innerText = 'Extension paused — browser handles downloads';
            if (btnPauseExt) {
                btnPauseExt.classList.add('is-paused');
                pauseExtLabel.innerText = 'Resume';
                pauseExtIcon.innerHTML = '<polygon points="6,4 20,12 6,20"/>';
            }
            if (chrome.action) {
                chrome.action.setBadgeBackgroundColor({ color: '#dc2626' });
                if (chrome.action.setBadgeTextColor) {
                    chrome.action.setBadgeTextColor({ color: '#ffffff' });
                }
                chrome.action.setBadgeText({ text: 'OFF' });
            }
        }
    }
    updateMasterUI(settings.extensionEnabled !== false);

    if (btnPauseExt) {
        btnPauseExt.addEventListener('click', async () => {
            const nextEnabled = !toggleMaster.checked;
            updateMasterUI(nextEnabled);
            await chrome.storage.local.set({ extensionEnabled: nextEnabled });
        });
    }

    toggleMaster.addEventListener('change', async () => {
        const enabled = toggleMaster.checked;
        updateMasterUI(enabled);
        await chrome.storage.local.set({ extensionEnabled: enabled });
    });

    toggleAutoCapture.addEventListener('change', async () => {
        await chrome.storage.local.set({ autoCapture: toggleAutoCapture.checked });
    });

    toggleAutoMedia.addEventListener('change', async () => {
        await chrome.storage.local.set({ autoMediaPanel: toggleAutoMedia.checked });
    });

    // 2. Check UDM Desktop App Status
    async function checkStatus() {
        try {
            const res = await fetch(`${UDM_API}/health`, { signal: AbortSignal.timeout(1500) });
            const data = await res.json();
            if (data && (data.status === 'ok' || data.app === 'Universal Download Manager' || data.app === 'Universal Downloader Manager' || data.app === 'TurboBond')) {
                statusBadge.className = 'status-badge status-online';
                statusText.innerText = 'App Online';
                if (footerDetails) {
                    footerDetails.innerText = 'Connected ⚡ Multi-WAN Bonding Active';
                }
                return true;
            }
        } catch (_) {}

        statusBadge.className = 'status-badge status-offline';
        statusText.innerText = 'App Offline';
        if (footerDetails) {
            footerDetails.innerText = 'Please launch Universal Download Manager from /Applications';
        }
        return false;
    }

    await checkStatus();

    // 3. Query active tab and check for detected media & files
    const [activeTab] = await chrome.tabs.query({ active: true, currentWindow: true });

    let cachedMedia = [];
    if (activeTab && activeTab.id) {
        chrome.runtime.sendMessage({ action: 'getTabMedia', tabId: activeTab.id }, (res) => {
            if (res && res.media && res.media.length > 0) {
                cachedMedia = res.media;
                renderDetectedMedia(res.media);
            }
        });

        // Scan page for downloadable files (.zip, .rar, .7z, .dmg, .pdf, .exe, etc.)
        chrome.tabs.sendMessage(activeTab.id, { action: 'getPageDownloadLinks' }, (res) => {
            if (!chrome.runtime.lastError && res && res.files && res.files.length > 0) {
                renderDetectedFiles(res.files);
            }
        });
    }

    function renderDetectedFiles(files) {
        if (!files || files.length === 0) return;
        filesContainer.style.display = 'block';
        filesList.innerHTML = '';
        filesCount.innerText = files.length;

        files.forEach((file) => {
            const card = document.createElement('div');
            card.className = 'file-card';
            card.innerHTML = `
                <div class="file-info">
                    <span class="file-ext-badge">${file.ext || 'FILE'}</span>
                    <span class="file-title" title="${file.url}">${file.filename || file.title}</span>
                </div>
                <button class="file-download-btn">⚡ Download</button>
            `;

            const btn = card.querySelector('.file-download-btn');
            btn.addEventListener('click', async (e) => {
                e.stopPropagation();
                btn.innerText = 'Sending...';
                const res = await sendToApp(file.url, file.filename, activeTab ? activeTab.url : '');
                if (res && res.success) {
                    btn.innerText = '✓ Sent!';
                    btn.style.background = '#10b981';
                    btn.style.color = '#fff';
                    setTimeout(() => {
                        btn.innerText = '⚡ Download';
                        btn.style.background = '';
                        btn.style.color = '';
                    }, 2500);
                } else {
                    btn.innerText = 'Retry';
                }
            });

            filesList.appendChild(card);
        });
    }

    function formatBytes(bytes) {
        if (!bytes || bytes === 0) return '';
        const k = 1024;
        const sizes = ['B', 'KB', 'MB', 'GB'];
        const i = Math.floor(Math.log(bytes) / Math.log(k));
        return parseFloat((bytes / Math.pow(k, i)).toFixed(1)) + ' ' + sizes[i];
    }

    function renderDetectedMedia(items) {
        mediaContainer.style.display = 'block';
        mediaList.innerHTML = '';

        // Group detected items by video title/pageUrl into ONE unified entry per video
        const videoGroups = new Map();
        items.forEach((item) => {
            let key = (item.title || 'Video').trim().toLowerCase();
            if (!videoGroups.has(key)) {
                videoGroups.set(key, {
                    title: item.title || 'Detected Video',
                    pageUrl: item.pageUrl || (activeTab ? activeTab.url : ''),
                    type: item.type || 'video',
                    streams: []
                });
            }
            videoGroups.get(key).streams.push(item);
        });

        mediaCount.innerText = videoGroups.size;

        videoGroups.forEach((group) => {
            const card = document.createElement('div');
            card.className = 'video-card expanded'; // expanded by default so formats are instantly visible

            const isAudio = group.type === 'audio';
            const icon = isAudio ? '🎵' : '🎬';

            card.innerHTML = `
                <div class="video-card-header">
                    <div class="video-info">
                        <span class="video-icon">${icon}</span>
                        <div class="video-details">
                            <span class="video-title" title="${group.title}">${group.title}</span>
                            <span class="video-subtitle">${isAudio ? 'Audio Stream' : 'Video Detected'} • Click to toggle formats</span>
                        </div>
                    </div>
                    <button class="btn-format-toggle">Formats ▼</button>
                </div>
                <div class="format-picker-body">
                    ${!isAudio ? `
                        <div class="format-category-title">Video Resolutions</div>
                        <div class="format-row" data-quality="4320p" data-ext="mp4">
                            <div class="format-left">
                                <span class="format-chip uhd">8K</span>
                                <span class="format-row-name">4320p — 8K Ultra HD (.mp4)</span>
                            </div>
                            <span class="format-row-btn">Download</span>
                        </div>
                        <div class="format-row" data-quality="2160p" data-ext="mp4">
                            <div class="format-left">
                                <span class="format-chip uhd">4K</span>
                                <span class="format-row-name">2160p — 4K Ultra HD (.mp4)</span>
                            </div>
                            <span class="format-row-btn">Download</span>
                        </div>
                        <div class="format-row" data-quality="1440p" data-ext="mp4">
                            <div class="format-left">
                                <span class="format-chip qhd">2K</span>
                                <span class="format-row-name">1440p — 2K Quad HD (.mp4)</span>
                            </div>
                            <span class="format-row-btn">Download</span>
                        </div>
                        <div class="format-row" data-quality="1080p" data-ext="mp4">
                            <div class="format-left">
                                <span class="format-chip fhd">1080p</span>
                                <span class="format-row-name">1080p — Full HD (.mp4)</span>
                            </div>
                            <span class="format-row-btn">Download</span>
                        </div>
                        <div class="format-row" data-quality="720p" data-ext="mp4">
                            <div class="format-left">
                                <span class="format-chip fhd">720p</span>
                                <span class="format-row-name">720p — HD (.mp4)</span>
                            </div>
                            <span class="format-row-btn">Download</span>
                        </div>
                        <div class="format-row" data-quality="480p" data-ext="mp4">
                            <div class="format-left">
                                <span class="format-chip">480p</span>
                                <span class="format-row-name">480p — Standard SD (.mp4)</span>
                            </div>
                            <span class="format-row-btn">Download</span>
                        </div>
                        <div class="format-row" data-quality="360p" data-ext="mp4">
                            <div class="format-left">
                                <span class="format-chip">360p</span>
                                <span class="format-row-name">360p — Mobile (.mp4)</span>
                            </div>
                            <span class="format-row-btn">Download</span>
                        </div>
                    ` : ''}

                    <div class="format-category-title">Audio Formats</div>
                    <div class="format-row" data-quality="Lossless" data-ext="wav">
                        <div class="format-left">
                            <span class="format-chip wav">WAV</span>
                            <span class="format-row-name">Wave Lossless Audio (.wav)</span>
                        </div>
                        <span class="format-row-btn">Download</span>
                    </div>
                    <div class="format-row" data-quality="320k" data-ext="mp3">
                        <div class="format-left">
                            <span class="format-chip audio">MP3</span>
                            <span class="format-row-name">High Quality MP3 (320 kbps) (.mp3)</span>
                        </div>
                        <span class="format-row-btn">Download</span>
                    </div>
                    <div class="format-row" data-quality="Original" data-ext="m4a">
                        <div class="format-left">
                            <span class="format-chip audio">M4A</span>
                            <span class="format-row-name">Original Audio Track (.m4a)</span>
                        </div>
                        <span class="format-row-btn">Download</span>
                    </div>
                </div>
            `;

            // Toggle collapse/expand on header click
            const header = card.querySelector('.video-card-header');
            header.addEventListener('click', () => {
                card.classList.toggle('expanded');
            });

            // Wire format row clicks
            card.querySelectorAll('.format-row').forEach((row) => {
                row.addEventListener('click', async (e) => {
                    e.stopPropagation();
                    const quality = row.getAttribute('data-quality');
                    const ext = row.getAttribute('data-ext');
                    const btn = row.querySelector('.format-row-btn');
                    btn.innerText = 'Sending...';

                    let formattedName = `${group.title} [${quality}].${ext}`;
                    if (ext === 'wav') formattedName = `${group.title} [Lossless].wav`;
                    else if (ext === 'mp3') formattedName = `${group.title} [320k].mp3`;

                    // Find closest matching stream or fallback to page URL
                    let targetUrl = group.pageUrl;
                    const matchedStream = group.streams.find(s => s.qualityLabel === quality || s.ext?.toLowerCase() === ext);
                    if (matchedStream && matchedStream.url && !matchedStream.url.startsWith('blob:') && !matchedStream.url.startsWith('data:')) {
                        targetUrl = matchedStream.url;
                    }

                    const res = await sendToApp(targetUrl, formattedName, group.pageUrl);
                    if (res && res.success) {
                        btn.innerText = '✓ Sent!';
                        btn.style.background = '#10b981';
                        btn.style.color = '#fff';
                        setTimeout(() => {
                            btn.innerText = 'Download';
                            btn.style.background = '';
                            btn.style.color = '';
                        }, 2500);
                    } else {
                        btn.innerText = 'Retry';
                    }
                });
            });

            mediaList.appendChild(card);
        });
    }

    // 4. Download active tab / video button
    btnDownloadTab.addEventListener('click', async () => {
        if (activeTab && activeTab.url) {
            btnDownloadTab.innerText = 'Connecting...';
            let targetUrl = activeTab.url;
            let targetTitle = (activeTab.title || 'Video_Download').replace(/\s*[-–—|]\s*(YouTube|Vimeo).*/i, '').trim();
            if (!targetTitle.toLowerCase().endsWith('.mp4') && !targetTitle.toLowerCase().endsWith('.mkv')) {
                targetTitle += '.mp4';
            }

            if (cachedMedia && cachedMedia.length > 0) {
                targetUrl = cachedMedia[0].url;
                targetTitle = cachedMedia[0].filename || targetTitle;
            }

            const res = await sendToApp(targetUrl, targetTitle, activeTab.url);
            if (res && res.success) {
                btnDownloadTab.innerText = '✓ Sent to UDM!';
                setTimeout(() => {
                    btnDownloadTab.innerHTML = '<span>⚡</span><span>Download Active Tab / Video</span>';
                }, 2000);
            } else {
                btnDownloadTab.innerText = 'Failed';
                setTimeout(() => {
                    btnDownloadTab.innerHTML = '<span>⚡</span><span>Download Active Tab / Video</span>';
                }, 2000);
            }
        }
    });

    // 5. Add custom URL or Magnet
    btnAddUrl.addEventListener('click', async () => {
        const text = (inputUrl.value || '').trim();
        if (!text) return;
        await sendToApp(text);
        inputUrl.value = '';
    });

    inputUrl.addEventListener('keydown', (e) => {
        if (e.key === 'Enter') btnAddUrl.click();
    });

    // Helper: Send download to UDM Desktop Application via background worker (with cookie/header aggregation)
    async function sendToApp(url, title = '', pageUrl = '') {
        const isMagnet = url.startsWith('magnet:') || (!url.startsWith('http') && (url.length === 40 || url.length === 32));
        if (isMagnet) {
            return new Promise((resolve) => {
                chrome.runtime.sendMessage({ action: 'sendTorrent', magnet: url }, (res) => {
                    resolve(res || { success: true });
                });
            });
        }

        return new Promise((resolve) => {
            chrome.runtime.sendMessage({
                action: 'sendDownload',
                url: url,
                filename: title || '',
                pageUrl: pageUrl || (activeTab ? activeTab.url : '')
            }, (res) => {
                resolve(res || { success: true });
            });
        });
    }
});
