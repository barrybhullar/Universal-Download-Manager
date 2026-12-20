const UDM_API = 'http://127.0.0.1:41785';

function syncExtensionBadge(enabled) {
    if (!chrome.action) return;
    try {
        if (enabled) {
            chrome.action.setBadgeText({ text: '' });
        } else {
            chrome.action.setBadgeBackgroundColor({ color: '#dc2626' });
            if (chrome.action.setBadgeTextColor) {
                chrome.action.setBadgeTextColor({ color: '#ffffff' });
            }
            chrome.action.setBadgeText({ text: 'OFF' });
        }
    } catch (_) {}
}

chrome.storage.local.get({ extensionEnabled: true }, (res) => {
    syncExtensionBadge(res.extensionEnabled !== false);
});

chrome.storage.onChanged.addListener((changes, area) => {
    if (area === 'local' && changes.extensionEnabled) {
        syncExtensionBadge(changes.extensionEnabled.newValue !== false);
    }
});

if (chrome.runtime && chrome.runtime.onStartup) {
    chrome.runtime.onStartup.addListener(() => {
        chrome.storage.local.get({ extensionEnabled: true }, (res) => {
            syncExtensionBadge(res.extensionEnabled !== false);
        });
    });
}

// In-memory media registry: tabId -> Array of MediaItems
const tabMedia = new Map();

// Known video & audio extensions
const MEDIA_EXTENSIONS = [
    '.mp4', '.m4v', '.webm', '.mkv', '.flv', '.avi', '.mov', '.wmv',
    '.m3u8', '.ts',
    '.mp3', '.m4a', '.aac', '.flac', '.wav', '.ogg', '.opus'
];

function cleanStreamUrl(rawUrl) {
    if (!rawUrl || typeof rawUrl !== 'string') return '';
    try {
        const u = new URL(rawUrl);
        u.searchParams.delete('range');
        u.searchParams.delete('rn');
        u.searchParams.delete('sq');
        return u.toString();
    } catch (_) {
        return rawUrl.replace(/&range=[^&]*/g, '').replace(/&rn=[^&]*/g, '').replace(/&sq=[^&]*/g, '');
    }
}

// ─── YouTube-specific URL patterns ──────────────────────────────────────────
// YouTube serves video via googlevideo.com with videoplayback endpoint
function isYouTubeVideoUrl(url) {
    if (!url) return false;
    return (
        url.includes('googlevideo.com/videoplayback') ||
        url.includes('youtube.com/videoplayback') ||
        url.includes('chillflix.lol') ||
        url.includes('net77.cc') ||
        (url.includes('videoplayback') && (url.includes('mime=video') || url.includes('mime=audio')))
    );
}

function extractYouTubeWatchUrl(pageUrl) {
    if (!pageUrl) return '';
    try {
        const u = new URL(pageUrl);
        if (u.hostname.includes('youtube.com')) {
            if (u.pathname === '/watch') {
                const v = u.searchParams.get('v');
                if (v) return `https://www.youtube.com/watch?v=${v}`;
            } else if (u.pathname.startsWith('/shorts/')) {
                const id = u.pathname.split('/shorts/')[1].split('/')[0].split('?')[0];
                if (id) return `https://www.youtube.com/watch?v=${id}`;
            } else if (u.pathname.startsWith('/embed/')) {
                const id = u.pathname.split('/embed/')[1].split('/')[0].split('?')[0];
                if (id) return `https://www.youtube.com/watch?v=${id}`;
            }
        } else if (u.hostname === 'youtu.be') {
            const id = u.pathname.replace(/^\//, '').split('?')[0];
            if (id) return `https://www.youtube.com/watch?v=${id}`;
        }
    } catch (_) { }
    return pageUrl;
}

function isMediaUrl(url) {
    if (!url || typeof url !== 'string') return false;
    // IMPORTANT: skip blob:/data: – these are internal MSE wrapper URLs, NOT the actual stream
    if (url.startsWith('blob:') || url.startsWith('data:') || url.startsWith('chrome-extension:')) return false;
    const cleanUrl = url.split('?')[0].toLowerCase();
    return MEDIA_EXTENSIONS.some(ext => cleanUrl.endsWith(ext)) ||
        isYouTubeVideoUrl(url) ||
        url.includes('mime=video') ||
        url.includes('mime=audio') ||
        url.includes('.m3u8') ||
        url.includes('.mpd');
}

function getMediaExtension(url, contentType = '') {
    const cleanUrl = url.split('?')[0].toLowerCase();
    for (const ext of MEDIA_EXTENSIONS) {
        if (cleanUrl.endsWith(ext)) return ext.slice(1);
    }
    if (contentType.includes('mpegurl') || url.includes('.m3u8')) return 'm3u8';
    if (contentType.includes('video/mp4')) return 'mp4';
    if (contentType.includes('video/webm')) return 'webm';
    if (contentType.includes('audio/mp3') || contentType.includes('audio/mpeg')) return 'mp3';
    if (contentType.includes('audio/mp4') || contentType.includes('audio/m4a')) return 'm4a';
    if (contentType.includes('video/')) return 'mp4';
    if (contentType.includes('audio/')) return 'mp3';
    // YouTube-specific: determine format from mime= param
    if (url.includes('mime=video%2Fmp4') || url.includes('mime=video/mp4')) return 'mp4';
    if (url.includes('mime=video%2Fwebm') || url.includes('mime=video/webm')) return 'webm';
    if (url.includes('mime=audio%2Fmp4') || url.includes('mime=audio/mp4')) return 'm4a';
    if (url.includes('mime=audio%2Fwebm') || url.includes('mime=audio/webm')) return 'webm';
    return 'mp4';
}

function cleanMediaTitle(rawTitle, fallback = 'Media_Download') {
    if (!rawTitle || typeof rawTitle !== 'string') return fallback;
    let title = rawTitle.trim();
    // Strip common website brand suffixes
    title = title.replace(/\s*[-–—|]\s*(YouTube|Vimeo|Dailymotion|TikTok|Instagram|Facebook|Twitter|X|SoundCloud|Reddit).*/i, '');
    // Strip illegal filename characters: \ / : * ? " < > |
    title = title.replace(/[\\/:*?"<>|]+/g, ' ').replace(/\s+/g, ' ').trim();
    return title || fallback;
}

// ─── Resolve quality label from YouTube URL params ───────────────────────────
function getYouTubeQualityLabel(url) {
    try {
        const u = new URL(url);
        const itag = u.searchParams.get('itag') || '';
        const quality = u.searchParams.get('quality') || u.searchParams.get('quality_label') || '';
        const mime = decodeURIComponent(u.searchParams.get('mime') || u.searchParams.get('mime_type') || '');

        // Common itag -> quality map
        const itagMap = {
            '22': '720p', '137': '1080p', '248': '1080p_webm',
            '136': '720p', '247': '720p_webm', '135': '480p',
            '244': '480p_webm', '134': '360p', '243': '360p_webm',
            '133': '240p', '242': '240p_webm', '160': '144p',
            '278': '144p_webm', '140': '128kbps_aac', '251': '160kbps_opus',
            '18': '360p_mp4', '43': '360p_webm', '36': '240p_3gp',
            '17': '144p_3gp', '139': '48kbps', '141': '256kbps'
        };

        if (itag && itagMap[itag]) return itagMap[itag];
        if (quality) return quality;
        if (mime.includes('audio')) return 'audio';
        return 'video';
    } catch (_) {
        return 'video';
    }
}

// ─── Track best (highest quality) YouTube streams per tab ────────────────────
// Maps tabId -> Map<videoId, { video: item, audio: item }>
const youtubeStreams = new Map();

function getYouTubeVideoId(url) {
    try {
        const u = new URL(url);
        return u.searchParams.get('id') || u.searchParams.get('video_id') || '';
    } catch (_) { return ''; }
}

function getItagNumber(url) {
    try {
        return parseInt(new URL(url).searchParams.get('itag') || '0', 10);
    } catch (_) { return 0; }
}

// High-quality video itags (no audio stream — DASH)
const DASH_VIDEO_ITAGS = new Set([137, 248, 399, 136, 247, 398, 135, 244, 397, 134, 243, 396, 133, 242, 395, 160, 278, 394]);
// Audio itags
const DASH_AUDIO_ITAGS = new Set([140, 141, 171, 251, 250, 249, 256, 258, 139]);
// Muxed (video+audio) itags
const MUXED_ITAGS = new Set([22, 18, 43, 36, 17]);

// 1. Setup Context Menus on install
chrome.runtime.onInstalled.addListener(() => {
    chrome.contextMenus.create({
        id: 'udm-link',
        title: '⚡ Download Link with UDM',
        contexts: ['link']
    });

    chrome.contextMenus.create({
        id: 'udm-media',
        title: '⚡ Download Media with UDM',
        contexts: ['video', 'audio']
    });

    chrome.contextMenus.create({
        id: 'udm-selection',
        title: '🧲 Download Magnet / Torrent with UDM',
        contexts: ['selection']
    });

    chrome.contextMenus.create({
        id: 'udm-page',
        title: '⚡ Download Page Media with UDM',
        contexts: ['page']
    });
});

// Handle Context Menu clicks
chrome.runtime.onMessage.addListener((req, sender, sendResponse) => {
    if (req.action === 'bypassUrl' || req.action === 'bypassDownload') {
        if (req.url) recordBypassedUrl(req.url);
        sendResponse({ bypassed: true });
        return true;
    }
    if (req.action === 'sendDownload') {
        const pageUrl = req.pageUrl || sender.tab?.url || '';
        getComprehensiveCookies(req.url, pageUrl).then((cookies) => {
            sendDownloadToApp(req.url, req.filename || '', req.sizeBytes || 0, pageUrl, cookies, navigator.userAgent, pageUrl).then(res => sendResponse(res));
        }).catch(() => {
            sendDownloadToApp(req.url, req.filename || '', req.sizeBytes || 0, pageUrl).then(res => sendResponse(res));
        });
        return true;
    }
    if (req.action === 'sendTorrent') {
        sendTorrentToApp(req.magnet || '').then(res => sendResponse(res));
        return true;
    }
    if (req.action === 'getTabMedia') {
        const tabId = req.tabId ?? sender.tab?.id;
        sendResponse({ media: tabMedia.get(tabId) || [] });
        return true;
    }
    if (req.action === 'mediaDetectedFromDOM') {
        if (sender.tab?.id != null && req.media) {
            registerDetectedMedia(sender.tab.id, req.media);
        }
        sendResponse({ received: true });
        return true;
    }
    return false;
});

chrome.contextMenus.onClicked.addListener(async (info, tab) => {
    if (info.menuItemId === 'udm-link' && info.linkUrl) {
        if (info.linkUrl.startsWith('magnet:')) {
            await sendTorrentToApp(info.linkUrl);
        } else {
            await sendDownloadToApp(info.linkUrl);
        }
    } else if (info.menuItemId === 'udm-media' && info.srcUrl) {
        await sendDownloadToApp(info.srcUrl);
    } else if (info.menuItemId === 'udm-selection' && info.selectionText) {
        const text = info.selectionText.trim();
        if (text.startsWith('magnet:') || text.length === 40 || text.length === 32) {
            await sendTorrentToApp(text.startsWith('magnet:') ? text : `magnet:?xt=urn:btih:${text}`);
        } else if (text.startsWith('http://') || text.startsWith('https://')) {
            await sendDownloadToApp(text);
        }
    } else if (info.menuItemId === 'udm-page' && tab && tab.url) {
        await sendDownloadToApp(tab.url, tab.title || '');
    }
});

// 2. Network-level Sniffer & Header Parser (IDM-style stream detection & Content-Disposition tracking)
const capturedHeaderMap = new Map();
const requestHeaderCache = new Map();

// Universal Real-Time Request Header Capture (replicates exact browser network stack headers)
if (chrome.webRequest && chrome.webRequest.onBeforeSendHeaders) {
    chrome.webRequest.onBeforeSendHeaders.addListener(
        (details) => {
            if (!details.url || details.tabId < 0) return;
            const headers = {};
            for (const h of details.requestHeaders || []) {
                if (h && h.name) {
                    headers[h.name.toLowerCase()] = h.value || '';
                }
            }
            const record = {
                cookie: headers['cookie'] || '',
                userAgent: headers['user-agent'] || navigator.userAgent,
                referer: headers['referer'] || '',
                origin: headers['origin'] || '',
                secChUa: headers['sec-ch-ua'] || ''
            };
            requestHeaderCache.set(details.url, record);
            const clean = details.url.split('?')[0].split('#')[0];
            if (clean !== details.url) {
                requestHeaderCache.set(clean, record);
            }
        },
        { urls: ['<all_urls>'] },
        ['requestHeaders', 'extraHeaders']
    );
}

function parseContentDispositionFilename(headerVal) {
    if (!headerVal || typeof headerVal !== 'string') return '';
    // 1. RFC 5987 / RFC 6266 filename*=UTF-8''...
    const starMatch = headerVal.match(/filename\*=(?:UTF-8|utf-8)''([^;\r\n]+)/i);
    if (starMatch && starMatch[1]) {
        try {
            return decodeURIComponent(starMatch[1].trim().replace(/^["']|["']$/g, ''));
        } catch (_) {
            return starMatch[1].trim().replace(/^["']|["']$/g, '');
        }
    }
    // 2. filename="quoted name"
    const quoteMatch = headerVal.match(/filename="([^"]+)"/i);
    if (quoteMatch && quoteMatch[1]) {
        try {
            return decodeURIComponent(quoteMatch[1].trim());
        } catch (_) {
            return quoteMatch[1].trim();
        }
    }
    // 3. filename=unquoted
    const bareMatch = headerVal.match(/filename=([^;\r\n]+)/i);
    if (bareMatch && bareMatch[1]) {
        let fn = bareMatch[1].trim().replace(/^["']|["']$/g, '');
        try {
            return decodeURIComponent(fn);
        } catch (_) {
            return fn;
        }
    }
    return '';
}

chrome.webRequest.onHeadersReceived.addListener(
    (details) => {
        if (details.tabId <= 0) return;
        const url = details.url;
        if (!url || url.startsWith('blob:') || url.startsWith('data:') || url.startsWith('chrome-extension:')) return;

        let isMedia = isMediaUrl(url);
        let contentType = '';
        let contentLength = 0;
        let dispositionFilename = '';

        if (details.responseHeaders) {
            for (const h of details.responseHeaders) {
                const name = h.name.toLowerCase();
                if (name === 'content-disposition') {
                    dispositionFilename = parseContentDispositionFilename(h.value);
                } else if (name === 'content-type') {
                    contentType = h.value ? h.value.toLowerCase() : '';
                    if (contentType.startsWith('video/') || contentType.startsWith('audio/') || contentType.includes('mpegurl')) {
                        isMedia = true;
                    }
                } else if (name === 'content-length') {
                    contentLength = parseInt(h.value, 10) || 0;
                }
            }
        }

        // Cache server-resolved headers for any potential download (e.g. PDF, Office docs, archives)
        if (dispositionFilename || contentType.includes('pdf') || contentType.includes('application/')) {
            capturedHeaderMap.set(url, {
                filename: dispositionFilename,
                contentType: contentType,
                contentLength: contentLength,
                timestamp: Date.now()
            });
            if (capturedHeaderMap.size > 200) {
                const now = Date.now();
                for (const [k, v] of capturedHeaderMap.entries()) {
                    if (now - v.timestamp > 60000) capturedHeaderMap.delete(k);
                }
            }
        }

        if (!isMedia) return;

        // Skip tiny analytics/ad fragments (< 128KB, except m3u8 playlists)
        const ext = getMediaExtension(url, contentType);
        if (contentLength > 0 && contentLength < 131072 && ext !== 'm3u8') return;

        chrome.tabs.get(details.tabId, (tab) => {
            if (chrome.runtime.lastError || !tab) return;

            const isAudio = contentType.startsWith('audio/') ||
                url.includes('mime=audio') ||
                ['mp3', 'm4a', 'aac', 'flac', 'wav', 'ogg', 'opus'].includes(ext);
            const mediaType = isAudio ? 'audio' : 'video';
            const cleanTitle = cleanMediaTitle(tab.title, isAudio ? 'Audio_Download' : 'Video_Download');
            const sanitizedUrl = cleanStreamUrl(url);

            // ── YouTube: collect DASH streams and expose best quality ──────────
            if (isYouTubeVideoUrl(url)) {
                const itag = getItagNumber(url);
                const qualLabel = getYouTubeQualityLabel(url);
                const isDashVideo = DASH_VIDEO_ITAGS.has(itag);
                const isDashAudio = DASH_AUDIO_ITAGS.has(itag);
                const isMuxed = MUXED_ITAGS.has(itag) || (!isDashVideo && !isDashAudio);

                const ytWatchUrl = extractYouTubeWatchUrl(tab.url);
                const targetDownloadUrl = (ytWatchUrl && (ytWatchUrl.includes('youtube.com') || ytWatchUrl.includes('youtu.be')))
                    ? ytWatchUrl
                    : sanitizedUrl;

                const streamItem = {
                    id: 'yt_' + Math.random().toString(36).substring(2, 9),
                    url: targetDownloadUrl,
                    streamUrl: sanitizedUrl,
                    pageUrl: tab.url,
                    title: cleanTitle,
                    filename: `${cleanTitle} [${qualLabel}].${ext}`,
                    ext: ext.toUpperCase(),
                    type: mediaType,
                    sizeBytes: contentLength,
                    qualityLabel: qualLabel,
                    itag: itag,
                    detectedAt: Date.now(),
                    isYouTube: true,
                    isDashVideo,
                    isDashAudio,
                    isMuxed
                };

                registerDetectedMedia(details.tabId, streamItem);
                return;
            }

            // ── Generic media ──────────────────────────────────────────────────
            const filename = `${cleanTitle}.${ext}`;
            registerDetectedMedia(details.tabId, {
                id: 'm_' + Math.random().toString(36).substring(2, 9),
                url: sanitizedUrl,
                streamUrl: sanitizedUrl,
                pageUrl: tab.url,
                title: cleanTitle,
                filename: filename,
                ext: ext.toUpperCase(),
                type: mediaType,
                sizeBytes: contentLength,
                detectedAt: Date.now()
            });
        });
    },
    { urls: ['<all_urls>'] },
    ['responseHeaders']
);

function registerDetectedMedia(tabId, item) {
    if (!tabMedia.has(tabId)) {
        tabMedia.set(tabId, []);
    }
    const list = tabMedia.get(tabId);

    // Deduplicate identical or query-variant URLs
    if (item.isYouTube) {
        const key = `${item.type}_${item.itag || item.qualityLabel || item.url.split('?')[0]}`;
        if (list.some(m => m.isYouTube && `${m.type}_${m.itag || m.qualityLabel || m.url.split('?')[0]}` === key)) return;
    } else {
        const baseNew = item.url.split('?')[0];
        if (list.some(m => m.url === item.url || (!m.isYouTube && m.url.split('?')[0] === baseNew))) return;
    }

    list.push(item);

    // Update action badge with total count
    chrome.action.setBadgeText({ text: String(list.length), tabId: tabId });
    chrome.action.setBadgeBackgroundColor({ color: '#06b6d4', tabId: tabId });

    // Notify content script in active tab to show the floating UDM panel
    chrome.tabs.sendMessage(tabId, {
        action: 'mediaDetected',
        media: item,
        totalCount: list.length
    }).catch(() => {
        // Tab might be still loading or restricted
    });
}

// 3. Clear detected media when tab refreshes / closes
chrome.tabs.onUpdated.addListener((tabId, changeInfo) => {
    if (changeInfo.status === 'loading') {
        tabMedia.delete(tabId);
        youtubeStreams.delete(tabId);
        chrome.action.setBadgeText({ text: '', tabId: tabId });
    }
});

chrome.tabs.onRemoved.addListener((tabId) => {
    tabMedia.delete(tabId);
    youtubeStreams.delete(tabId);
});

// Track session launch time to strictly reject historical/restored downloads on browser restart
const sessionStartTime = Date.now();

// Set of downloads cancelled by UDM to prevent duplicate browser save prompts
// Persisted across extension worker restarts in chrome.storage.local
const cancelledDownloadIds = new Set();
try {
    chrome.storage.local.get(['udm_cancelled_ids'], (res) => {
        if (res && Array.isArray(res.udm_cancelled_ids)) {
            for (const id of res.udm_cancelled_ids) {
                cancelledDownloadIds.add(id);
            }
        }
    });
} catch (_) {}

function recordCancelledDownloadId(id) {
    if (id === null || id === undefined) return;
    cancelledDownloadIds.add(id);
    try {
        const arr = Array.from(cancelledDownloadIds).slice(-1000);
        chrome.storage.local.set({ udm_cancelled_ids: arr });
    } catch (_) {}
}

const activeUdmUrls = new Map();

const DEFAULT_CAPTURE_EXTS = 'EXE ZIP RAR 7Z DMG ISO TAR GZ PKG BIN APK MSI PDF DOC DOCX XLS XLSX PPT PPTX TORRENT MKV MP4 AVI MOV WEBM FLV M4V MP3 FLAC WAV AAC OGG M4A';

// Master Extension Enabled State
let isExtensionMasterActive = true;

async function checkExtensionActive() {
    const { extensionEnabled } = await chrome.storage.local.get({ extensionEnabled: true });
    isExtensionMasterActive = (extensionEnabled !== false);
    updateExtensionBadge(isExtensionMasterActive);
    return isExtensionMasterActive;
}

function updateExtensionBadge(enabled) {
    if (!enabled) {
        chrome.action.setBadgeText({ text: 'OFF' });
        chrome.action.setBadgeBackgroundColor({ color: '#ef4444' }); // Red
    } else {
        chrome.action.setBadgeText({ text: '' });
    }
}

// Initialize master badge state
checkExtensionActive();

chrome.storage.onChanged.addListener((changes) => {
    if (changes.extensionEnabled !== undefined) {
        isExtensionMasterActive = (changes.extensionEnabled.newValue !== false);
        updateExtensionBadge(isExtensionMasterActive);
        console.log('[UDM] Master Extension state changed:', isExtensionMasterActive ? 'ENABLED' : 'DISABLED');
    }
});

// Bypassed URLs (users holding Alt key or clicking 'Download in Browser')
const bypassedUrls = new Map();

function recordBypassedUrl(url) {
    if (!url) return;
    const now = Date.now();
    bypassedUrls.set(url, now);
    const clean = url.split('?')[0].split('#')[0];
    if (clean && clean !== url) bypassedUrls.set(clean, now);

    // Sync with UDM backend if running
    fetch(`${UDM_API}/bypass-url`, {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ url })
    }).catch(() => {});
}

function isBypassed(url) {
    if (!url) return false;
    const cleanUrl = url.split('?')[0].split('#')[0].toLowerCase();
    const now = Date.now();
    for (const [u, ts] of bypassedUrls.entries()) {
        if (now - ts > 60000) {
            bypassedUrls.delete(u);
        } else {
            const cleanU = u.split('?')[0].split('#')[0].toLowerCase();
            if (cleanUrl === cleanU || url === u) {
                // Consume single-use bypass so future downloads can be captured!
                bypassedUrls.delete(u);
                return true;
            }
        }
    }
    return false;
}

// Comprehensive multi-origin and domain cookie collector
async function getComprehensiveCookies(downloadUrl, referrerUrl) {
    const cookieMap = new Map();

    const GOOGLE_AUTH_NAMES = new Set([
        'OSID', '__Secure-OSID',
        'SID', 'HSID', 'SSID', 'APISID', 'SAPISID',
        '__Secure-1PSID', '__Secure-3PSID',
        '__Secure-1PAPISID', '__Secure-3PAPISID',
        '__Secure-1PSIDTS', '__Secure-3PSIDTS',
        '__Secure-1PSIDCC', '__Secure-3PSIDCC',
        'SIDCC', 'ACCOUNT_CHOOSER', 'DRIVE_STREAM', 'COMPASS',
        'SACSID', 'CSID', '__Host-GAPS'
    ]);

    const isGoogleRelated = (urlStr) => {
        if (!urlStr) return false;
        try {
            const h = new URL(urlStr).hostname.toLowerCase();
            return h.includes('google.com') || h.includes('googleusercontent.com');
        } catch (_) {
            return false;
        }
    };

    const isGoogle = isGoogleRelated(downloadUrl) || isGoogleRelated(referrerUrl);

    // 1. Direct queries for download URL and referrer URL (highest priority)
    if (downloadUrl) {
        try {
            const list = await chrome.cookies.getAll({ url: downloadUrl });
            for (const c of list || []) {
                if (c && c.name && c.value !== undefined) {
                    if (!isGoogle || GOOGLE_AUTH_NAMES.has(c.name) || c.name.startsWith('__Secure-') || c.name.includes('SID') || c.name.includes('OSID')) {
                        cookieMap.set(c.name, c.value);
                    }
                }
            }
        } catch (_) {}
    }

    if (referrerUrl && referrerUrl.startsWith('http')) {
        try {
            const list = await chrome.cookies.getAll({ url: referrerUrl });
            for (const c of list || []) {
                if (c && c.name && c.value !== undefined) {
                    if (!cookieMap.has(c.name)) {
                        if (!isGoogle || GOOGLE_AUTH_NAMES.has(c.name) || c.name.startsWith('__Secure-') || c.name.includes('SID') || c.name.includes('OSID')) {
                            cookieMap.set(c.name, c.value);
                        }
                    }
                }
            }
        } catch (_) {}
    }

    // 2. Query for exact hostnames and their immediate parent domains
    const hosts = new Set();
    try {
        if (downloadUrl) hosts.add(new URL(downloadUrl).hostname);
    } catch (_) {}
    try {
        if (referrerUrl && referrerUrl.startsWith('http')) hosts.add(new URL(referrerUrl).hostname);
    } catch (_) {}

    for (const host of hosts) {
        const cleanHost = host.replace(/^\.+/, '');
        if (!cleanHost) continue;

        try {
            const list = await chrome.cookies.getAll({ domain: cleanHost });
            for (const c of list || []) {
                if (c && c.name && c.value !== undefined && !cookieMap.has(c.name)) {
                    if (!isGoogle || GOOGLE_AUTH_NAMES.has(c.name) || c.name.startsWith('__Secure-') || c.name.includes('SID') || c.name.includes('OSID')) {
                        cookieMap.set(c.name, c.value);
                    }
                }
            }
        } catch (_) {}

        const parts = cleanHost.split('.');
        if (parts.length >= 3) {
            const parentDomain = parts.slice(1).join('.');
            try {
                const list = await chrome.cookies.getAll({ domain: parentDomain });
                for (const c of list || []) {
                    if (c && c.name && c.value !== undefined && !cookieMap.has(c.name)) {
                        if (!isGoogle || GOOGLE_AUTH_NAMES.has(c.name) || c.name.startsWith('__Secure-') || c.name.includes('SID') || c.name.includes('OSID')) {
                            cookieMap.set(c.name, c.value);
                        }
                    }
                }
            } catch (_) {}
        }
    }

    // 3. For Google-related hosts, explicitly grab the essential Google session cookies from .google.com
    if (isGoogle) {
        try {
            const googleCookies = await chrome.cookies.getAll({ domain: 'google.com' });
            for (const c of googleCookies || []) {
                if (c && c.name && c.value !== undefined && !cookieMap.has(c.name)) {
                    if (GOOGLE_AUTH_NAMES.has(c.name) || c.name.startsWith('__Secure-') || c.name.includes('SID') || c.name.includes('OSID')) {
                        cookieMap.set(c.name, c.value);
                    }
                }
            }
        } catch (_) {}
    } else {
        // For non-Google sites (e.g. Cloudflare cf_clearance across root domain)
        try {
            let rootDomain = '';
            if (downloadUrl) {
                const parts = new URL(downloadUrl).hostname.split('.');
                if (parts.length >= 2) rootDomain = parts.slice(-2).join('.').toLowerCase();
            }
            const megaDomains = ['microsoft.com', 'live.com', 'apple.com', 'amazon.com'];
            if (rootDomain && !megaDomains.includes(rootDomain)) {
                const domainCookies = await chrome.cookies.getAll({ domain: rootDomain });
                for (const c of domainCookies || []) {
                    if (c && c.name && c.value !== undefined && !cookieMap.has(c.name)) {
                        cookieMap.set(c.name, c.value);
                    }
                }
            }
        } catch (_) {}
    }

    if (cookieMap.size === 0) return '';
    let result = '';
    for (const [k, v] of cookieMap.entries()) {
        const piece = `${k}=${v}; `;
        if (result.length + piece.length > 4000) break;
        result += piece;
    }
    return result.replace(/;\s*$/, '');
}

// Check if URL is a browser-local virtual route (ServiceWorker, StreamSaver, WebRTC P2P DataChannels)
function isBrowserVirtualStream(url) {
    if (!url) return false;
    const lower = url.toLowerCase();
    if (lower.startsWith('blob:') || lower.startsWith('data:') || lower.startsWith('filesystem:')) {
        return true;
    }
    // StreamSaver.js virtual streaming routes (used by ToffeeShare, Mega in-browser, WebTorrent, etc.)
    if (lower.includes('/streamsaver/') || lower.includes('streamsaver') || lower.includes('/mitm.html')) {
        return true;
    }
    // In-browser peer-to-peer WebRTC file transfer services
    if (lower.includes('toffeeshare.com') || lower.includes('snapdrop.net') || lower.includes('sharedrop.io') || lower.includes('wormhole.app')) {
        return true;
    }
    return false;
}

// Helper to determine if a downloadItem matches UDM capture criteria
function shouldCaptureDownload(downloadItem, autoCapture, captureFileTypes) {
    if (!downloadItem) return false;

    // -1. Master Extension ON / OFF check: if disabled, bypass ALL capture
    if (!isExtensionMasterActive) {
        return false;
    }

    // 0. Check if user bypassed this download (Alt key held or Download in Browser clicked)
    const url = downloadItem.finalUrl || downloadItem.url || '';
    if (isBypassed(url)) {
        console.log('[UDM] Bypassing UDM interception for URL (user requested browser download):', url);
        return false;
    }

    // 1. Strictly ignore completed, interrupted, or errored items
    if (downloadItem.state && downloadItem.state !== 'in_progress') {
        return false;
    }
    if (downloadItem.error) {
        return false;
    }
    if (downloadItem.endTime) {
        return false;
    }

    // 2. Prevent historical / restored downloads upon browser restart
    const now = Date.now();
    if (downloadItem.startTime) {
        const itemStartTime = new Date(downloadItem.startTime).getTime();
        // If download was started before the current browser/extension session started
        if (itemStartTime < (sessionStartTime - 3000)) {
            console.log('[UDM] Ignored restored historical download item from previous browser session:', downloadItem.id, downloadItem.filename, downloadItem.startTime);
            return false;
        }
        // If download item is older than 15 seconds
        if (now - itemStartTime > 15000) {
            console.log('[UDM] Ignored stale download item (>15s):', downloadItem.id, downloadItem.filename);
            return false;
        }
    }

    // 3. Ignore non-HTTP/HTTPS URLs and browser-local virtual streams (StreamSaver, WebRTC, blob, data)
    if (!url || isBrowserVirtualStream(url) || url.startsWith('chrome-extension:') || url.startsWith('chrome:') || url.startsWith('edge:')) {
        return false;
    }

    // 4. Ignore downloads initiated by UDM extension itself (prevent self-interception loop)
    if (downloadItem.byExtensionId && downloadItem.byExtensionId === chrome.runtime.id) {
        return false;
    }

    // 5. Already known cancelled or processed download
    if (cancelledDownloadIds.has(downloadItem.id)) {
        return false;
    }

    // Check if this URL was recently sent to UDM within last 15s
    for (const [u, ts] of activeUdmUrls.entries()) {
        if (now - ts > 15000) activeUdmUrls.delete(u);
        else if (u === url || url.startsWith(u) || u.startsWith(url)) {
            return true;
        }
    }

    if (autoCapture) return true;

    let fn = (downloadItem.filename || '').split(/[/\\\\]/).pop().toLowerCase();
    let urlPath = url.split('?')[0].toLowerCase();
    const exts = (captureFileTypes || DEFAULT_CAPTURE_EXTS).toLowerCase().split(/\s+/).filter(Boolean);
    return exts.some(ext => fn.endsWith('.' + ext) || urlPath.endsWith('.' + ext));
}

// 4a. Intercept in onDeterminingFilename: this PREVENTS Chrome from showing the native "Save As" dialog!
if (chrome.downloads && chrome.downloads.onDeterminingFilename) {
    chrome.downloads.onDeterminingFilename.addListener((downloadItem, suggest) => {
        // Master switch check: if user disabled UDM extension, let Chrome handle everything natively
        if (!isExtensionMasterActive) {
            suggest();
            return false;
        }

        const url = downloadItem.finalUrl || downloadItem.url || '';
        if (!url || isBrowserVirtualStream(url) || url.startsWith('chrome-extension:') || url.startsWith('chrome:')) {
            suggest();
            return false;
        }

        // If this item was already handled or cancelled by UDM, suppress immediately
        if (cancelledDownloadIds.has(downloadItem.id)) {
            try {
                chrome.downloads.cancel(downloadItem.id, () => {
                    chrome.downloads.erase({ id: downloadItem.id }, () => {});
                });
            } catch (_) {}
            try { suggest(); } catch (_) {}
            return false;
        }

        // Fast rejection for historical restored downloads or non-in-progress downloads
        if (downloadItem.startTime) {
            const itemStartTime = new Date(downloadItem.startTime).getTime();
            if (itemStartTime < (sessionStartTime - 3000) || (Date.now() - itemStartTime > 15000)) {
                suggest();
                return false;
            }
        }
        if (downloadItem.state && downloadItem.state !== 'in_progress') {
            suggest();
            return false;
        }
        if (downloadItem.error) {
            suggest();
            return false;
        }

        // Must run asynchronous handling and return true synchronously to prevent Chrome from opening "Save As"
        (async () => {
            try {
                const { autoCapture, capture_file_types } = await chrome.storage.local.get({
                    autoCapture: true,
                    capture_file_types: DEFAULT_CAPTURE_EXTS
                });

                if (!shouldCaptureDownload(downloadItem, autoCapture, capture_file_types)) {
                    suggest();
                    return;
                }

                let isAppRunning = await checkAppHealth();
                if (!isAppRunning) {
                    isAppRunning = await ensureAppRunning();
                }
                if (!isAppRunning) {
                    suggest();
                    return;
                }

                // 1. Extract the server-resolved filename (Content-Disposition parsed by Chrome) BEFORE cancelling
                let origFn = downloadItem.filename || '';
                if (origFn.includes('/') || origFn.includes('\\')) {
                    origFn = origFn.split(/[/\\]/).pop();
                }
                try {
                    origFn = decodeURIComponent(origFn);
                } catch (_) {}

                // 2. Check captured headers if downloadItem.filename was empty or generic
                const cached = capturedHeaderMap.get(url) || capturedHeaderMap.get(downloadItem.finalUrl);
                if ((!origFn || origFn === 'download' || origFn.endsWith('.bin') || !origFn.includes('.')) && cached && cached.filename) {
                    origFn = cached.filename;
                }

                // 3. Fallback: Check format / export parameter in URL (e.g. Google Sheets / Docs export?format=pdf)
                if (!origFn || origFn === 'download' || origFn.endsWith('.bin') || !origFn.includes('.')) {
                    try {
                        const parsedUrl = new URL(url);
                        const fmt = parsedUrl.searchParams.get('format') || parsedUrl.searchParams.get('export') || parsedUrl.searchParams.get('type');
                        if (fmt && ['pdf', 'csv', 'xlsx', 'docx', 'zip', 'tsv', 'ods', 'odt'].includes(fmt.toLowerCase())) {
                            let docName = '';
                            try {
                                const tabs = await chrome.tabs.query({ active: true, currentWindow: true });
                                if (tabs && tabs[0] && tabs[0].title) {
                                    docName = cleanMediaTitle(tabs[0].title, '');
                                }
                            } catch (_) {}
                            if (!docName) docName = 'Document';
                            origFn = `${docName}.${fmt.toLowerCase()}`;
                        }
                    } catch (_) {}
                }

                const sizeBytes = downloadItem.fileSize || downloadItem.totalBytes || downloadItem.sizeBytes || (cached ? cached.contentLength : 0);

                // Fallback effective referrer to active tab URL or any matching domain tab
                let effectiveReferrer = downloadItem.referrer || '';
                if (!effectiveReferrer) {
                    try {
                        let tabs = await chrome.tabs.query({ active: true, lastFocusedWindow: true });
                        if (!tabs || tabs.length === 0) tabs = await chrome.tabs.query({ active: true });
                        if (!tabs || tabs.length === 0) {
                            const allTabs = await chrome.tabs.query({});
                            const root = new URL(url).hostname.split('.').slice(-2).join('.').toLowerCase();
                            const matching = allTabs.find(t => t.url && t.url.toLowerCase().includes(root));
                            if (matching) effectiveReferrer = matching.url;
                        } else if (tabs[0] && tabs[0].url && tabs[0].url.startsWith('http')) {
                            effectiveReferrer = tabs[0].url;
                        }
                    } catch (_) {}
                }
                if (!effectiveReferrer) {
                    try {
                        effectiveReferrer = new URL(url).origin + '/';
                    } catch (_) {}
                }

                // Check real-time verbatim request header cache (exact headers sent by browser network stack)
                const cachedReq = requestHeaderCache.get(url) || requestHeaderCache.get(url.split('?')[0]);
                let cookies = (cachedReq && cachedReq.cookie) ? cachedReq.cookie : '';
                let userAgent = (cachedReq && cachedReq.userAgent) ? cachedReq.userAgent : navigator.userAgent;
                let finalReferrer = (cachedReq && cachedReq.referer) ? cachedReq.referer : (effectiveReferrer || url.split('?')[0]);

                if (!cookies) {
                    cookies = await getComprehensiveCookies(url, effectiveReferrer);
                }

                const isTunnel = isEphemeralOrBrowserBound(url);

                // Send download to UDM desktop application
                const res = await sendDownloadToApp(url, origFn, sizeBytes, finalReferrer, cookies, userAgent, finalReferrer, isTunnel);

                if (res && res.success && (res.data?.id || !res.error)) {
                    // Confirmed accepted by UDM! Safely cancel and erase the native Chrome download
                    recordCancelledDownloadId(downloadItem.id);
                    try {
                        chrome.downloads.cancel(downloadItem.id, () => {
                            chrome.downloads.erase({ id: downloadItem.id }, () => {});
                        });
                    } catch (_) {}

                    // If ephemeral session stream (e.g. Google Takeout / dynamic doc export), initiate in-browser stream pipe!
                    if (isTunnel || res.data?.stream_tunnel) {
                        pipeBrowserStreamToUdm(res.data.id, url, sizeBytes);
                    }
                } else {
                    // UDM desktop app is offline or refused: safely fallback to native Chrome download!
                    console.warn('[UDM] Fallback to native Chrome download (UDM transfer failed or offline):', res);
                    suggest({ filename: origFn || downloadItem.filename || 'download' });
                }
            } catch (err) {
                console.warn('[UDM] Error during onDeterminingFilename, falling back to browser:', err);
                try { suggest(); } catch (_) {}
            }
        })();

        // Return true synchronously to tell Chrome to wait for async resolution
        return true;
    });
}

// 4b. Cleanup and fallback in onCreated
chrome.downloads.onCreated.addListener(async (downloadItem) => {
    if (!isExtensionMasterActive) return;
    if (cancelledDownloadIds.has(downloadItem.id)) {
        try {
            chrome.downloads.cancel(downloadItem.id);
            chrome.downloads.erase({ id: downloadItem.id });
        } catch (_) {}
        return;
    }

    // Ignore historical / restored items from earlier sessions on browser startup
    const now = Date.now();
    if (downloadItem.startTime) {
        const itemStartTime = new Date(downloadItem.startTime).getTime();
        if (itemStartTime < (sessionStartTime - 3000) || (now - itemStartTime > 15000)) {
            return;
        }
    }
    if (downloadItem.state && downloadItem.state !== 'in_progress') return;
    if (downloadItem.error) return;

    // Only if onDeterminingFilename is not supported (e.g. non-Chromium fallback)
    if (!chrome.downloads.onDeterminingFilename) {
        const { autoCapture, capture_file_types } = await chrome.storage.local.get({
            autoCapture: true,
            capture_file_types: DEFAULT_CAPTURE_EXTS
        });

        if (!shouldCaptureDownload(downloadItem, autoCapture, capture_file_types)) return;
        let isAppRunning = await checkAppHealth();
        if (!isAppRunning) {
            isAppRunning = await ensureAppRunning();
        }
        if (!isAppRunning) return;

        const url = downloadItem.finalUrl || downloadItem.url;
        if (!url || isBrowserVirtualStream(url)) return;
        let origFn = downloadItem.filename || '';
        if (origFn.includes('/') || origFn.includes('\\')) {
            origFn = origFn.split(/[/\\]/).pop();
        }
        try {
            origFn = decodeURIComponent(origFn);
        } catch (_) {}

        const cached = capturedHeaderMap.get(url) || capturedHeaderMap.get(downloadItem.finalUrl);
        if ((!origFn || origFn === 'download' || origFn.endsWith('.bin') || !origFn.includes('.')) && cached && cached.filename) {
            origFn = cached.filename;
        }

        const sizeBytes = downloadItem.fileSize || downloadItem.totalBytes || downloadItem.sizeBytes || (cached ? cached.contentLength : 0);

        // Fallback effective referrer to active tab URL or any matching domain tab
        let effectiveReferrer = downloadItem.referrer || '';
        if (!effectiveReferrer) {
            try {
                let tabs = await chrome.tabs.query({ active: true, lastFocusedWindow: true });
                if (!tabs || tabs.length === 0) tabs = await chrome.tabs.query({ active: true });
                if (!tabs || tabs.length === 0) {
                    const allTabs = await chrome.tabs.query({});
                    const root = new URL(url).hostname.split('.').slice(-2).join('.').toLowerCase();
                    const matching = allTabs.find(t => t.url && t.url.toLowerCase().includes(root));
                    if (matching) effectiveReferrer = matching.url;
                } else if (tabs[0] && tabs[0].url && tabs[0].url.startsWith('http')) {
                    effectiveReferrer = tabs[0].url;
                }
            } catch (_) {}
        }
        if (!effectiveReferrer) {
            try {
                effectiveReferrer = new URL(url).origin + '/';
            } catch (_) {}
        }

        const cookies = await getComprehensiveCookies(url, effectiveReferrer);

        const res = await sendDownloadToApp(url, origFn, sizeBytes, effectiveReferrer || url.split('?')[0], cookies, navigator.userAgent, effectiveReferrer);
        if (res && res.success && (res.data?.id || !res.error)) {
            recordCancelledDownloadId(downloadItem.id);
            try {
                await chrome.downloads.cancel(downloadItem.id);
                await chrome.downloads.erase({ id: downloadItem.id });
            } catch (_) {}
        }
    }
});

// Check if a URL uses single-use or browser-bound ephemeral session tokens (e.g. Google Takeout / Scotty zips)
function isEphemeralOrBrowserBound(url) {
    if (!url) return false;
    const lower = url.toLowerCase();
    if (lower.includes('takeout-download-drive') || 
        (lower.includes('usercontent.google.com/download/') && lower.includes('j='))) {
        return true;
    }
    if (lower.includes('docs.google.com') && lower.includes('/export?')) {
        return true;
    }
    return false;
}

// In-Browser Stream Tunnel: Streams authenticated bytes directly to the local UDM bridge
async function pipeBrowserStreamToUdm(downloadId, url, expectedSize) {
    console.log('[UDM Tunnel] Initiating in-browser stream pipe for task:', downloadId, url);
    try {
        const response = await fetch(url, {
            credentials: 'include',
            mode: 'cors',
            cache: 'no-cache'
        });

        if (!response.ok && response.status !== 206) {
            console.error('[UDM Tunnel] Stream fetch returned status:', response.status);
            await fetch(`${UDM_API}/stream-chunk?id=${encodeURIComponent(downloadId)}&eof=1&error=1`, {
                method: 'POST'
            }).catch(() => {});
            return;
        }

        const reader = response.body.getReader();
        let totalPiped = 0;
        let totalSize = expectedSize || parseInt(response.headers.get('content-length') || '0', 10);

        while (true) {
            const { done, value } = await reader.read();
            if (done) {
                await fetch(`${UDM_API}/stream-chunk?id=${encodeURIComponent(downloadId)}&eof=1&total=${totalPiped}`, {
                    method: 'POST'
                }).catch(() => {});
                console.log('[UDM Tunnel] Stream pipe successfully finished for task:', downloadId, 'Bytes:', totalPiped);
                break;
            }

            totalPiped += value.length;
            await fetch(`${UDM_API}/stream-chunk?id=${encodeURIComponent(downloadId)}&eof=0&total=${totalSize}`, {
                method: 'POST',
                headers: { 'Content-Type': 'application/octet-stream' },
                body: value
            });

            // If we know the exact total size and have piped all bytes, complete immediately without waiting for server to drop keep-alive!
            if (totalSize > 0 && totalPiped >= totalSize) {
                try { await reader.cancel(); } catch (_) {}
                await fetch(`${UDM_API}/stream-chunk?id=${encodeURIComponent(downloadId)}&eof=1&total=${totalPiped}`, {
                    method: 'POST'
                }).catch(() => {});
                console.log('[UDM Tunnel] All bytes piped, stream completed immediately:', downloadId, 'Bytes:', totalPiped);
                break;
            }
        }
    } catch (err) {
        console.error('[UDM Tunnel] Stream pipe error:', err);
        await fetch(`${UDM_API}/stream-chunk?id=${encodeURIComponent(downloadId)}&eof=1&error=1`, {
            method: 'POST'
        }).catch(() => {});
    }
}

// URL debounce cache with filename intelligence
const recentSentUrls = new Map();

// 5. Send direct download to UDM Desktop Application
async function sendDownloadToApp(url, filename = '', sizeBytes = 0, pageUrl = '', cookies = '', userAgent = '', referer = '', streamTunnel = false) {
    if (!url) return { success: false, error: 'Empty URL' };
    try {
        if (filename) filename = decodeURIComponent(filename);
    } catch (_) {}
    const now = Date.now();
    activeUdmUrls.set(url, now);

    // If cookies were not supplied, attempt to fetch comprehensive cookies
    if (!cookies) {
        try {
            cookies = await getComprehensiveCookies(url, referer || pageUrl);
        } catch (_) {}
    }
    if (!userAgent) userAgent = navigator.userAgent;
    if (!referer) referer = pageUrl;

    const prev = recentSentUrls.get(url);
    const hasMeaningfulFilename = filename && filename.includes('.') && !filename.toLowerCase().endsWith('.bin');
    if (prev && (now - prev.timestamp) < 5000) {
        // If previous call had a dummy name (.bin or none) and this one has a real name, allow update!
        if (!hasMeaningfulFilename || (prev.hasMeaningfulFilename && prev.filename === filename)) {
            console.log('[UDM] Debounced duplicate download request within 5s:', url);
            return { success: true, debounced: true };
        }
    }
    recentSentUrls.set(url, { timestamp: now, filename, hasMeaningfulFilename });
    for (const [u, entry] of recentSentUrls.entries()) {
        if (now - entry.timestamp > 20000) recentSentUrls.delete(u);
    }

    const postDownload = async () => {
        const res = await fetch(`${UDM_API}/add-download`, {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({
                url,
                filename: filename || '',
                destination: null,
                sizeBytes: sizeBytes || 0,
                pageUrl: pageUrl || '',
                cookies: cookies || '',
                userAgent: userAgent || '',
                referer: referer || '',
                stream_tunnel: streamTunnel
            })
        });
        const data = await res.json();
        if (data.id || data.filename) {
            notifyUser('Download Started!', `Added \"${data.filename || filename || 'File'}\" to UDM.`);
            return { success: true, data };
        } else if (data.fallback_to_browser) {
            notifyUser('Cloudflare Protected', 'Downloading natively in browser to bypass bot verification.');
            return { success: false, fallback_to_browser: true, data };
        } else {
            notifyUser('UDM Error', data.error || 'Failed to start download.');
            return { success: false, error: data.error };
        }
    };

    try {
        return await postDownload();
    } catch (err) {
        const launched = await ensureAppRunning();
        if (launched) {
            try {
                return await postDownload();
            } catch (_) {}
        }
        notifyUser('UDM Offline', 'Please launch Universal Download Manager from /Applications.');
        return { success: false, error: 'App not running' };
    }
}

// 6. Send torrent / magnet to UDM Desktop Application
async function sendTorrentToApp(magnetUrl) {
    const postTorrent = async () => {
        const res = await fetch(`${UDM_API}/add-torrent`, {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ torrentId: magnetUrl })
        });
        const data = await res.json();
        if (data.id || data.success) {
            notifyUser('Torrent Added!', `Added to UDM download queue.`);
            return { success: true };
        } else {
            notifyUser('UDM Error', data.error || 'Failed to add torrent.');
            return { success: false, error: data.error };
        }
    };

    try {
        return await postTorrent();
    } catch (err) {
        const launched = await ensureAppRunning();
        if (launched) {
            try {
                return await postTorrent();
            } catch (_) {}
        }
        notifyUser('UDM Offline', 'Please launch Universal Download Manager first.');
        return { success: false, error: 'App not running' };
    }
}

// 7. Check app health and sync settings
async function checkAppHealth() {
    try {
        const res = await fetch(`${UDM_API}/health`, { signal: AbortSignal.timeout(1500) });
        const data = await res.json();
        const isOk = data && (
            data.status === 'ok' ||
            data.app === 'Universal Download Manager' ||
            data.short_name === 'UDM' ||
            data.app === 'TurboBond'   // backward compat
        );
        if (isOk && data.capture_file_types) {
            chrome.storage.local.set({ capture_file_types: data.capture_file_types });
        }
        if (isOk && data.bypassed_urls && Array.isArray(data.bypassed_urls)) {
            const now = Date.now();
            for (const u of data.bypassed_urls) {
                bypassedUrls.set(u, now);
            }
        }
        if (isOk && data.version && chrome.runtime && chrome.runtime.getManifest) {
            const extVer = chrome.runtime.getManifest().version || '0.0.0';
            if (data.version !== extVer) {
                const { lastAutoReloadVersion } = await chrome.storage.local.get({ lastAutoReloadVersion: '' });
                if (lastAutoReloadVersion !== data.version) {
                    await chrome.storage.local.set({ lastAutoReloadVersion: data.version });
                    setTimeout(() => {
                        try { chrome.runtime.reload(); } catch (_) {}
                    }, 1500);
                }
            }
        }
        return isOk;
    } catch (_) { return false; }
}

const NATIVE_HOST_NAME = 'com.sirradudes.udm.host';
let appLaunchPromise = null;

async function ensureAppRunning(timeoutMs = 5000) {
    if (await checkAppHealth()) return true;
    if (appLaunchPromise) return appLaunchPromise;

    appLaunchPromise = (async () => {
        if (!chrome.runtime || !chrome.runtime.sendNativeMessage) {
            return false;
        }
        const nativeRes = await new Promise((resolve) => {
            try {
                chrome.runtime.sendNativeMessage(NATIVE_HOST_NAME, { action: 'launch' }, (resp) => {
                    if (chrome.runtime.lastError) {
                        console.warn('[UDM] Native host launch unavailable:', chrome.runtime.lastError.message);
                        resolve(null);
                    } else {
                        resolve(resp || null);
                    }
                });
            } catch (e) {
                console.warn('[UDM] Native host invocation failed:', e);
                resolve(null);
            }
        });

        if (!nativeRes || !nativeRes.ok) {
            return false;
        }

        const deadline = Date.now() + timeoutMs;
        while (Date.now() < deadline) {
            if (await checkAppHealth()) return true;
            await new Promise((r) => setTimeout(r, 250));
        }
        return await checkAppHealth();
    })();

    try {
        return await appLaunchPromise;
    } finally {
        appLaunchPromise = null;
    }
}

// Periodically sync settings from desktop app
checkAppHealth();
setInterval(checkAppHealth, 15000);

function notifyUser(title, message) {
    chrome.notifications.create({
        type: 'basic',
        iconUrl: 'icons/icon128.png',
        title: `UDM: ${title}`,
        message: message
    });
}
