// UDM Document Sniffer (IDM-style Page-Level Fetch & XHR Interceptor)
// Injected into the page context to capture streaming media URLs before page scripts process them.
// CRITICAL: Catches real googlevideo.com URLs without range chunking and extracts all available qualities.

(function () {
    if (window.__udm_sniffer_injected) return;
    window.__udm_sniffer_injected = true;

    const MEDIA_EXTS = ['.mp4', '.m4v', '.webm', '.mkv', '.flv', '.avi', '.mov', '.m3u8', '.ts', '.mp3', '.m4a', '.aac', '.flac', '.wav', '.ogg', '.opus'];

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

    function isMediaUrl(url) {
        if (!url || typeof url !== 'string') return false;
        if (url.startsWith('data:') || url.startsWith('chrome-extension:') || url.startsWith('blob:')) return false;
        const lower = url.toLowerCase().split('?')[0];
        if (MEDIA_EXTS.some(ext => lower.endsWith(ext))) return true;
        if (url.includes('googlevideo.com/videoplayback')) return true;
        if (url.includes('videoplayback') && (url.includes('mime=video') || url.includes('mime=audio'))) return true;
        if (url.includes('mime=video') || url.includes('mime=audio') || url.includes('.m3u8') || url.includes('/manifest/')) return true;
        return false;
    }

    function notifyMediaFound(url, type = 'video', quality = '') {
        try {
            const cleanUrl = cleanStreamUrl(url);
            window.postMessage({
                source: 'UDM_SNIFFER',
                type: 'MEDIA_DETECTED',
                url: cleanUrl,
                mediaType: type,
                quality: quality,
                pageTitle: document.title || '',
                timestamp: Date.now()
            }, '*');
        } catch (_) {}
    }

    function getYTMediaType(url) {
        if (url.includes('mime=audio') || url.includes('mime%3Daudio')) return 'audio';
        return 'video';
    }

    function getYTQualityLabel(url) {
        try {
            const u = new URL(url);
            const itag = u.searchParams.get('itag') || '';
            const itagMap = {
                '22': '720p', '137': '1080p', '248': '1080p',
                '136': '720p', '247': '720p', '135': '480p',
                '244': '480p', '134': '360p', '243': '360p',
                '133': '240p', '242': '240p', '160': '144p',
                '278': '144p', '140': '128k', '251': '160k',
                '18': '360p'
            };
            return itagMap[itag] || u.searchParams.get('quality_label') || '';
        } catch (_) { return ''; }
    }

    // 1. YouTube streamingData extractor: grabs ALL available resolutions & audio tracks
    function scanYouTubePlayerResponse() {
        try {
            let pr = window.ytInitialPlayerResponse;
            if (!pr) {
                const player = document.getElementById('movie_player');
                if (player && typeof player.getPlayerResponse === 'function') {
                    pr = player.getPlayerResponse();
                }
            }
            if (!pr || !pr.streamingData) return;

            const videoDetails = pr.videoDetails || {};
            const title = videoDetails.title || document.title;
            const adaptive = pr.streamingData.adaptiveFormats || [];
            const formats = pr.streamingData.formats || [];
            const allStreams = [...formats, ...adaptive];

            // Find best audio track size and duration for accurate size estimation
            let bestAudioBytes = 0;
            let videoDurationSec = 0;
            if (videoDetails.lengthSeconds) {
                videoDurationSec = parseInt(videoDetails.lengthSeconds, 10);
            }

            for (const f of adaptive) {
                if (f && f.mimeType && f.mimeType.startsWith('audio/')) {
                    let aBytes = parseInt(f.contentLength || '0', 10);
                    if (!aBytes && f.approxDurationMs && f.bitrate) {
                        aBytes = Math.round((parseInt(f.approxDurationMs, 10) / 1000) * (f.bitrate / 8));
                    }
                    if (aBytes > bestAudioBytes) {
                        bestAudioBytes = aBytes;
                    }
                }
            }
            if (bestAudioBytes === 0 && videoDurationSec > 0) {
                bestAudioBytes = Math.round(videoDurationSec * 16000);
            }

            const availableFormats = [];
            const seenQualities = new Set();

            for (const f of allStreams) {
                if (!f) continue;
                let streamUrl = f.url || '';
                let hasCipher = false;
                if (!streamUrl && (f.signatureCipher || f.cipher)) {
                    hasCipher = true;
                    streamUrl = '';
                }

                const mime = f.mimeType || '';
                const isAudio = mime.startsWith('audio/');
                const isVideo = mime.startsWith('video/');

                if (isVideo) {
                    const quality = f.qualityLabel || `${f.height || ''}p` || 'Video';
                    let vBytes = parseInt(f.contentLength || '0', 10);
                    if (!vBytes && f.approxDurationMs && f.bitrate) {
                        vBytes = Math.round((parseInt(f.approxDurationMs, 10) / 1000) * (f.bitrate / 8));
                    } else if (!vBytes && videoDurationSec > 0 && f.bitrate) {
                        vBytes = Math.round(videoDurationSec * (f.bitrate / 8));
                    }

                    // On YouTube, adaptive formats are video-only; UDM downloads and merges audio with best audio track
                    const isMuxed = (f.itag === 18 || f.itag === 22);
                    const totalEstimatedBytes = isMuxed ? vBytes : (vBytes > 0 ? (vBytes + bestAudioBytes) : 0);

                    // Prefer MP4/AVC or modern AV01 codec when picking format to match what downloader uses
                    if (!seenQualities.has(quality)) {
                        seenQualities.add(quality);
                        availableFormats.push({
                            type: 'video',
                            quality: quality,
                            ext: mime.includes('mp4') ? 'mp4' : 'webm',
                            sizeBytes: totalEstimatedBytes,
                            bitrate: f.bitrate || 0,
                            url: cleanStreamUrl(streamUrl),
                            itag: f.itag
                        });
                    }
                } else if (isAudio && !seenQualities.has('audio_' + (f.audioQuality || f.bitrate))) {
                    seenQualities.add('audio_' + (f.audioQuality || f.bitrate));
                    let aBytes = parseInt(f.contentLength || '0', 10);
                    if (!aBytes && f.approxDurationMs && f.bitrate) {
                        aBytes = Math.round((parseInt(f.approxDurationMs, 10) / 1000) * (f.bitrate / 8));
                    }
                    availableFormats.push({
                        type: 'audio',
                        quality: f.audioQuality ? f.audioQuality.replace('AUDIO_QUALITY_', '').toLowerCase() : `${Math.round((f.bitrate||128000)/1000)}k`,
                        ext: mime.includes('mp4') ? 'm4a' : 'opus',
                        sizeBytes: aBytes || bestAudioBytes,
                        bitrate: f.bitrate || 0,
                        url: cleanStreamUrl(streamUrl),
                        itag: f.itag
                    });
                }
            }

            if (availableFormats.length > 0) {
                window.postMessage({
                    source: 'UDM_SNIFFER',
                    type: 'YOUTUBE_FORMATS_DETECTED',
                    title: title,
                    formats: availableFormats,
                    videoId: videoDetails.videoId || '',
                    durationSec: videoDurationSec,
                    timestamp: Date.now()
                }, '*');
            }
        } catch (_) {}
    }

    // Run YouTube player inspector periodically and on navigation
    setInterval(scanYouTubePlayerResponse, 2000);
    window.addEventListener('yt-navigate-finish', () => setTimeout(scanYouTubePlayerResponse, 500));
    window.addEventListener('spfdone', () => setTimeout(scanYouTubePlayerResponse, 500));

    // 2. Hook window.fetch
    const originalFetch = window.fetch;
    if (originalFetch) {
        window.fetch = function (input, init) {
            try {
                let url = '';
                if (typeof input === 'string') {
                    url = input;
                } else if (input instanceof Request) {
                    url = input.url;
                } else if (input && input.href) {
                    url = input.href;
                }

                if (url && isMediaUrl(url)) {
                    const isAudio = url.includes('mime=audio') ||
                                    ['.mp3', '.m4a', '.aac', '.flac', '.wav'].some(e => url.toLowerCase().includes(e));
                    const quality = getYTQualityLabel(url);
                    notifyMediaFound(url, isAudio ? 'audio' : getYTMediaType(url), quality);
                }
            } catch (_) {}

            return originalFetch.apply(this, arguments);
        };
    }

    // 3. Hook XMLHttpRequest
    const originalOpen = XMLHttpRequest.prototype.open;
    if (originalOpen) {
        XMLHttpRequest.prototype.open = function (method, url) {
            try {
                if (url && isMediaUrl(url)) {
                    const isAudio = url.includes('mime=audio') ||
                                    ['.mp3', '.m4a', '.aac', '.flac', '.wav'].some(e => url.toLowerCase().includes(e));
                    const quality = getYTQualityLabel(url);
                    notifyMediaFound(url, isAudio ? 'audio' : getYTMediaType(url), quality);
                }
            } catch (_) {}

            return originalOpen.apply(this, arguments);
        };
    }

    // 4. Hook MediaSource.addSourceBuffer
    const originalAddSourceBuffer = MediaSource && MediaSource.prototype.addSourceBuffer;
    if (originalAddSourceBuffer) {
        MediaSource.prototype.addSourceBuffer = function (mimeType) {
            try {
                if (mimeType && (mimeType.includes('video/') || mimeType.includes('audio/'))) {
                    scanYouTubePlayerResponse();
                }
            } catch (_) {}
            return originalAddSourceBuffer.apply(this, arguments);
        };
    }
})();
