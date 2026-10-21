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

    // 1. Load extension settings
    const settings = await chrome.storage.local.get({
        autoCapture: false,
        autoMediaPanel: true
    });
    toggleAutoCapture.checked = settings.autoCapture;
    toggleAutoMedia.checked = settings.autoMediaPanel;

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

    // 3. Query active tab and check for detected media
    const [activeTab] = await chrome.tabs.query({ active: true, currentWindow: true });

    let cachedMedia = [];
    if (activeTab && activeTab.id) {
        chrome.runtime.sendMessage({ action: 'getTabMedia', tabId: activeTab.id }, (res) => {
            if (res && res.media && res.media.length > 0) {
                cachedMedia = res.media;
                renderDetectedMedia(res.media);
            }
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
        mediaCount.innerText = items.length;
        mediaList.innerHTML = '';

        items.forEach((item) => {
            const row = document.createElement('div');
            row.className = 'media-item';

            const sizeText = item.sizeBytes ? ` • ${formatBytes(item.sizeBytes)}` : '';
            const icon = item.type === 'audio' ? '🎵' : '🎬';

            row.innerHTML = `
                <div class="media-item-info">
                    <span class="media-icon">${icon}</span>
                    <div class="media-details">
                        <span class="media-title" title="${item.title}">${item.title}</span>
                        <span class="media-meta">${item.ext}${sizeText}</span>
                    </div>
                </div>
                <button class="btn-download-media">⚡ Download</button>
            `;

            const btnDownload = row.querySelector('.btn-download-media');
            btnDownload.addEventListener('click', async () => {
                btnDownload.innerText = 'Sending...';
                btnDownload.disabled = true;

                const pageUrl = item.pageUrl || (activeTab ? activeTab.url : '');
                const res = await sendToApp(item.url, item.filename, pageUrl);
                if (res && res.success) {
                    btnDownload.innerText = '✓ Sent!';
                    btnDownload.style.background = '#10b981';
                } else {
                    btnDownload.innerText = 'Retry';
                    btnDownload.disabled = false;
                }
            });

            mediaList.appendChild(row);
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

    // Helper: Send download to UDM Desktop Application
    async function sendToApp(url, title = '', pageUrl = '') {
        const isMagnet = url.startsWith('magnet:') || (!url.startsWith('http') && (url.length === 40 || url.length === 32));
        const endpoint = isMagnet ? `${UDM_API}/add-torrent` : `${UDM_API}/add-download`;
        const body = isMagnet ? { torrentId: url } : { url, filename: title, destination: null, pageUrl: pageUrl || '' };

        try {
            const res = await fetch(endpoint, {
                method: 'POST',
                headers: { 'Content-Type': 'application/json' },
                body: JSON.stringify(body)
            });
            const data = await res.json();
            if (data.id || data.success) {
                return { success: true };
            } else {
                alert('UDM: ' + (data.error || 'Failed to start download.'));
                return { success: false };
            }
        } catch (_) {
            alert('Cannot connect to Universal Download Manager. Please ensure UDM is running from /Applications.');
            return { success: false };
        }
    }
});
