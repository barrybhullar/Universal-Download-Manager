#import "DownloadConfirmationDialog.h"
#include <filesystem>
#include <algorithm>

static inline std::string toCppString(NSString* nsStr) {
    if (!nsStr) return "";
    const char* utf8 = [nsStr UTF8String];
    if (utf8) return std::string(utf8);
    const char* lossy = [nsStr cStringUsingEncoding:NSISOLatin1StringEncoding];
    return lossy ? std::string(lossy) : "";
}

static inline NSString* toNSString(const std::string& str) {
    if (str.empty()) return @"";
    NSString* ns = [NSString stringWithUTF8String:str.c_str()];
    if (!ns) {
        ns = [[NSString alloc] initWithBytes:str.data() length:str.length() encoding:NSISOLatin1StringEncoding];
    }
    return ns ? ns : @"";
}

@interface DownloadConfirmationDialog () <NSTextFieldDelegate, NSWindowDelegate>
@end

@implementation DownloadConfirmationDialog {
    std::string _downloadId;
    std::string _url;
    std::string _filename;
    std::string _destDir;
    std::shared_ptr<turbobond::Orchestrator> _orchestrator;

    NSTextField* _urlField;
    NSTextField* _filenameField;
    NSTextField* _destDirField;
    NSPopUpButton* _categoryPopUp;
    NSTextField* _sizeLabel;

    NSButton* _startBtn;
    NSButton* _laterBtn;
    NSButton* _cancelBtn;
    NSButton* _browserBtn;

    NSTimer* _pollTimer;
}

- (std::string)downloadId {
    return _downloadId;
}

- (std::string)url {
    return _url;
}

- (NSString*)detectCategoryForFilename:(const std::string&)fn url:(const std::string&)u {
    std::string s = fn;
    for (auto& c : s) c = std::tolower(c);
    std::string uLower = u;
    for (auto& c : uLower) c = std::tolower(c);

    // Extract file extension strictly
    std::string ext = "";
    size_t last_dot = s.rfind('.');
    if (last_dot != std::string::npos && last_dot + 1 < s.length()) {
        ext = s.substr(last_dot + 1);
        size_t q = ext.find_first_of("?# /\\");
        if (q != std::string::npos) ext = ext.substr(0, q);
    }

    // 1. Compressed Archives (Strictly by extension - NEVER misroute archives to Video/Audio)
    if (ext == "zip" || ext == "rar" || ext == "7z" || ext == "tar" || ext == "gz" ||
        ext == "bz2" || ext == "xz" || ext == "tgz" || ext == "iso" || ext == "zst" ||
        ext == "cab" || ext == "7zip") {
        return @"Compressed";
    }

    // 2. Programs / Installers / Binaries
    if (ext == "dmg" || ext == "pkg" || ext == "exe" || ext == "app" || ext == "msi" ||
        ext == "apk" || ext == "deb" || ext == "rpm" || ext == "jar") {
        return @"Programs";
    }

    // 3. Documents
    if (ext == "pdf" || ext == "doc" || ext == "docx" || ext == "txt" || ext == "xlsx" ||
        ext == "xls" || ext == "pptx" || ext == "ppt" || ext == "csv" || ext == "epub" ||
        ext == "rtf" || ext == "odt") {
        return @"Documents";
    }

    // 4. Audio
    if (ext == "mp3" || ext == "m4a" || ext == "flac" || ext == "wav" || ext == "aac" ||
        ext == "ogg" || ext == "opus" || ext == "wma" || ext == "alac" || ext == "aiff") {
        return @"Audio";
    }

    // 5. Video
    if (ext == "mp4" || ext == "mkv" || ext == "webm" || ext == "mov" || ext == "avi" ||
        ext == "flv" || ext == "wmv" || ext == "m4v" || ext == "ts" || ext == "3gp" ||
        ext == "mpg" || ext == "mpeg" || ext == "vob" || ext == "m2ts") {
        return @"Video";
    }

    // 6. Generic .bin: installer / program
    if (ext == "bin") {
        return @"Programs";
    }

    // 7. Streaming URL fallbacks ONLY when there is no extension
    if (ext.empty()) {
        if (uLower.find("googlevideo") != std::string::npos || uLower.find("youtube.com") != std::string::npos ||
            uLower.find("videoplayback") != std::string::npos || uLower.find("mime=video") != std::string::npos ||
            uLower.find("mime%2fvideo") != std::string::npos) {
            return @"Video";
        }
        if (uLower.find("mime=audio") != std::string::npos || uLower.find("mime%2faudio") != std::string::npos) {
            return @"Audio";
        }
    }

    return @"General";
}

- (instancetype)initWithDownloadId:(const std::string&)downloadId
                               url:(const std::string&)url
                          filename:(const std::string&)filename
                           destDir:(const std::string&)destDir
                      orchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator {
    NSRect frame = NSMakeRect(0, 0, 620, 260);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable;

    NSWindow* window = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:style
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    self = [super initWithWindow:window];
    if (self) {
        _downloadId = downloadId;
        _url = url;
        _destDir = destDir;
        _orchestrator = orchestrator;

        NSString* rawFn = toNSString(filename);
        NSString* cleanFn = [rawFn stringByRemovingPercentEncoding];
        if (cleanFn && cleanFn.length > 0) {
            _filename = toCppString(cleanFn);
        } else {
            _filename = filename;
        }

        // Auto-detect Category
        NSString* detectedCat = [self detectCategoryForFilename:_filename url:_url];

        // If filename is empty or generic .bin on a video stream, improve it
        if (_filename.empty() || _filename.ends_with(".bin")) {
            if ([detectedCat isEqualToString:@"Video"]) {
                _filename = "YouTube_Video.mp4";
            } else if ([detectedCat isEqualToString:@"Audio"]) {
                _filename = "Audio_Track.mp3";
            }
        }

        // Set destination folder based on detected category inside UDM Downloads
        NSString* homeDir = NSHomeDirectory();
        NSString* catFolder = [homeDir stringByAppendingPathComponent:[NSString stringWithFormat:@"Downloads/UDM Downloads/%@", detectedCat]];
        _destDir = toCppString(catFolder);
        try {
            std::filesystem::create_directories(_destDir);
        } catch (...) {}

        [window setTitle:@"Download File Info"];
        [window center];
        [window setLevel:NSFloatingWindowLevel];
        window.releasedWhenClosed = NO;
        window.delegate = self;

        [self setupUI:window detectedCategory:detectedCat];
        [window orderFrontRegardless];

        __weak DownloadConfirmationDialog* weakSelf = self;
        _pollTimer = [NSTimer scheduledTimerWithTimeInterval:0.25
                                                     repeats:YES
                                                       block:^(NSTimer * _Nonnull timer) {
            (void)timer;
            [weakSelf pollTaskStatus];
        }];
        [[NSRunLoop currentRunLoop] addTimer:_pollTimer forMode:NSRunLoopCommonModes];
        [self pollTaskStatus];
    }
    return self;
}

- (void)setupUI:(NSWindow*)window detectedCategory:(NSString*)detectedCat {
    NSView* cv = window.contentView;
    cv.wantsLayer = YES;

    // Header label
    NSTextField* headerLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 222, 572, 22)];
    headerLabel.stringValue = @"Enter download details or click Start Download:";
    headerLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    headerLabel.editable = NO;
    headerLabel.bezeled = NO;
    headerLabel.drawsBackground = NO;
    [cv addSubview:headerLabel];

    // File name row (Address bar hidden per user request)
    NSTextField* fnTitle = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 180, 90, 20)];
    fnTitle.stringValue = @"File Name:";
    fnTitle.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    fnTitle.editable = NO;
    fnTitle.bezeled = NO;
    fnTitle.drawsBackground = NO;
    fnTitle.alignment = NSTextAlignmentRight;
    [cv addSubview:fnTitle];

    _filenameField = [[NSTextField alloc] initWithFrame:NSMakeRect(118, 178, 478, 24)];
    _filenameField.stringValue = toNSString(_filename);
    _filenameField.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    _filenameField.textColor = [NSColor controlTextColor];
    _filenameField.backgroundColor = [NSColor textBackgroundColor];
    _filenameField.bezeled = YES;
    _filenameField.bezelStyle = NSTextFieldSquareBezel;
    _filenameField.drawsBackground = YES;
    _filenameField.editable = YES;
    _filenameField.selectable = YES;
    _filenameField.delegate = self;
    [cv addSubview:_filenameField];

    // Category row
    NSTextField* catTitle = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 142, 90, 20)];
    catTitle.stringValue = @"Category:";
    catTitle.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    catTitle.editable = NO;
    catTitle.bezeled = NO;
    catTitle.drawsBackground = NO;
    catTitle.alignment = NSTextAlignmentRight;
    [cv addSubview:catTitle];

    _categoryPopUp = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(118, 138, 220, 26) pullsDown:NO];
    [_categoryPopUp addItemsWithTitles:@[@"Video", @"Audio", @"Compressed", @"Documents", @"Programs", @"General"]];
    _categoryPopUp.target = self;
    _categoryPopUp.action = @selector(onCategoryChanged:);
    _categoryPopUp.toolTip = @"Select category for automatic folder routing inside UDM Downloads";
    [_categoryPopUp selectItemWithTitle:detectedCat];
    [cv addSubview:_categoryPopUp];

    // Save To row
    NSTextField* saveTitle = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 104, 90, 20)];
    saveTitle.stringValue = @"Save To:";
    saveTitle.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    saveTitle.editable = NO;
    saveTitle.bezeled = NO;
    saveTitle.drawsBackground = NO;
    saveTitle.alignment = NSTextAlignmentRight;
    [cv addSubview:saveTitle];

    _destDirField = [[NSTextField alloc] initWithFrame:NSMakeRect(118, 102, 378, 24)];
    _destDirField.stringValue = toNSString(_destDir);
    _destDirField.font = [NSFont systemFontOfSize:11];
    _destDirField.textColor = [NSColor controlTextColor];
    _destDirField.backgroundColor = [NSColor textBackgroundColor];
    _destDirField.bezeled = YES;
    _destDirField.bezelStyle = NSTextFieldSquareBezel;
    _destDirField.drawsBackground = YES;
    _destDirField.editable = YES;
    _destDirField.selectable = YES;
    _destDirField.toolTip = @"Target destination directory for this download";
    [cv addSubview:_destDirField];

    NSButton* browseBtn = [[NSButton alloc] initWithFrame:NSMakeRect(504, 98, 92, 30)];
    browseBtn.title = @"Browse...";
    browseBtn.bezelStyle = NSBezelStyleRounded;
    browseBtn.target = self;
    browseBtn.action = @selector(onBrowseClicked);
    browseBtn.toolTip = @"Choose a custom folder on your Mac";
    [cv addSubview:browseBtn];

    // File size row
    NSTextField* sizeTitle = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 66, 90, 20)];
    sizeTitle.stringValue = @"File Size:";
    sizeTitle.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    sizeTitle.editable = NO;
    sizeTitle.bezeled = NO;
    sizeTitle.drawsBackground = NO;
    sizeTitle.alignment = NSTextAlignmentRight;
    [cv addSubview:sizeTitle];

    _sizeLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(118, 66, 478, 20)];
    _sizeLabel.stringValue = @"Estimating size...";
    _sizeLabel.font = [NSFont systemFontOfSize:12 weight:NSFontWeightSemibold];
    _sizeLabel.editable = NO;
    _sizeLabel.bezeled = NO;
    _sizeLabel.drawsBackground = NO;
    _sizeLabel.textColor = [NSColor controlAccentColor];
    [cv addSubview:_sizeLabel];

    // Pre-buffering runs silently in background (UI box removed per user request)

    // Bottom Action Buttons
    _cancelBtn = [[NSButton alloc] initWithFrame:NSMakeRect(20, 16, 90, 32)];
    _cancelBtn.title = @"Cancel";
    _cancelBtn.bezelStyle = NSBezelStyleRounded;
    _cancelBtn.target = self;
    _cancelBtn.action = @selector(onCancelClicked);
    _cancelBtn.toolTip = @"Cancel and dismiss this download request";
    [cv addSubview:_cancelBtn];

    _browserBtn = [[NSButton alloc] initWithFrame:NSMakeRect(118, 16, 175, 32)];
    _browserBtn.title = @"Download in Browser";
    _browserBtn.bezelStyle = NSBezelStyleRounded;
    _browserBtn.target = self;
    _browserBtn.action = @selector(onDownloadInBrowserClicked);
    _browserBtn.toolTip = @"Bypass UDM and download directly through your browser";
    [cv addSubview:_browserBtn];

    _laterBtn = [[NSButton alloc] initWithFrame:NSMakeRect(335, 16, 125, 32)];
    _laterBtn.title = @"Download Later";
    _laterBtn.bezelStyle = NSBezelStyleRounded;
    _laterBtn.target = self;
    _laterBtn.action = @selector(onLaterClicked);
    _laterBtn.toolTip = @"Save to download queue without starting transfer immediately";
    [cv addSubview:_laterBtn];

    _startBtn = [[NSButton alloc] initWithFrame:NSMakeRect(468, 16, 128, 32)];
    _startBtn.title = @"Start Download";
    _startBtn.bezelStyle = NSBezelStyleRounded;
    _startBtn.keyEquivalent = @"\r";
    _startBtn.target = self;
    _startBtn.action = @selector(onStartClicked);
    _startBtn.toolTip = @"Start accelerated download immediately";
    [cv addSubview:_startBtn];
}

- (void)controlTextDidChange:(NSNotification *)obj {
    if (obj.object == _filenameField) {
        std::string newFn = toCppString(_filenameField.stringValue);
        NSString* cat = [self detectCategoryForFilename:newFn url:_url];
        [_categoryPopUp selectItemWithTitle:cat];
        
        NSString* homeDir = NSHomeDirectory();
        NSString* newDir = [homeDir stringByAppendingPathComponent:[NSString stringWithFormat:@"Downloads/UDM Downloads/%@", cat]];
        _destDirField.stringValue = newDir;
    }
}

- (void)pollTaskStatus {
    if (!_orchestrator) return;
    auto task = _orchestrator->get_task(_downloadId);
    if (!task) return;

    // Reactively update filename if task discovered true filename (via Content-Disposition or extension sync)
    auto rec = task->get_record();
    if (!rec.filename.empty() && rec.filename != _filename) {
        bool currentIsDummy = (_filename.rfind("download_", 0) == 0 || _filename.ends_with(".bin") || _filename.rfind("Document_", 0) == 0 || _filename.find('.') == std::string::npos);
        if (currentIsDummy && !rec.filename.ends_with(".bin") && rec.filename.find('.') != std::string::npos) {
            _filename = rec.filename;
            _filenameField.stringValue = toNSString(_filename);
            NSString* cat = [self detectCategoryForFilename:_filename url:_url];
            [_categoryPopUp selectItemWithTitle:cat];

            NSString* homeDir = NSHomeDirectory();
            NSString* newDir = [homeDir stringByAppendingPathComponent:[NSString stringWithFormat:@"Downloads/UDM Downloads/%@", cat]];
            _destDirField.stringValue = newDir;
            _destDir = toCppString(newDir);
        }
    }

    int64_t total = task->get_total_size();

    if (total > 0) {
        double mb = static_cast<double>(total) / (1024.0 * 1024.0);
        if (mb >= 1024.0) {
            double gb = mb / 1024.0;
            _sizeLabel.stringValue = [NSString stringWithFormat:@"%.2f GB (%lld bytes)", gb, (long long)total];
        } else {
            _sizeLabel.stringValue = [NSString stringWithFormat:@"%.2f MB (%lld bytes)", mb, (long long)total];
        }
        _sizeLabel.textColor = [NSColor labelColor];
    } else if (rec.status == "error") {
        NSString* err = toNSString(rec.error_message.empty() ? "Server returned error (Cloudflare or auth required)" : rec.error_message);
        _sizeLabel.stringValue = [NSString stringWithFormat:@"⚠️ %@", err];
        _sizeLabel.textColor = [NSColor systemRedColor];
    }
}

- (void)onBrowseClicked {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = NO;
    panel.canChooseDirectories = YES;
    panel.allowsMultipleSelection = NO;
    panel.prompt = @"Select";

    if ([panel runModal] == NSModalResponseOK) {
        NSURL* url = [[panel URLs] firstObject];
        if (url) {
            _destDirField.stringValue = [url path];
        }
    }
}

- (void)onCategoryChanged:(id)sender {
    (void)sender;
    NSString* selectedCat = [_categoryPopUp titleOfSelectedItem];
    if (!selectedCat) return;

    NSString* homeDir = NSHomeDirectory();
    NSString* newDir = [homeDir stringByAppendingPathComponent:[NSString stringWithFormat:@"Downloads/UDM Downloads/%@", selectedCat]];
    _destDirField.stringValue = newDir;
    try {
        std::filesystem::create_directories(toCppString(newDir));
    } catch (...) {}
}

- (void)stopTimer {
    if (_pollTimer) {
        [_pollTimer invalidate];
        _pollTimer = nil;
    }
}

- (void)windowWillClose:(NSNotification *)notification {
    (void)notification;
    [self stopTimer];
    std::string idToDiscard = _downloadId;
    _downloadId.clear();
    if (_orchestrator && !idToDiscard.empty()) {
        _orchestrator->discard_download(idToDiscard);
    }
    if (_delegate && [_delegate respondsToSelector:@selector(downloadDidCancelWithId:)]) {
        [_delegate downloadDidCancelWithId:toNSString(idToDiscard)];
    }
}

- (void)onStartClicked {
    [self stopTimer];
    std::string finalName = toCppString(_filenameField.stringValue);
    std::string finalDir = toCppString(_destDirField.stringValue);
    if (finalName.empty()) finalName = _filename;
    if (finalDir.empty()) {
        finalDir = toCppString([NSHomeDirectory() stringByAppendingPathComponent:@"Downloads/General"]);
    }

    try {
        std::filesystem::create_directories(finalDir);
    } catch (...) {}

    // Check if a file with the same name already exists on disk
    std::string full_path = finalDir + "/" + finalName;
    std::error_code ec;

    bool isOwnFile = false;
    if (_orchestrator) {
        isOwnFile = _orchestrator->is_own_download_file(_downloadId, full_path);
    }

    if (!isOwnFile && std::filesystem::exists(full_path, ec)) {
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"File Already Exists";
        alert.informativeText = [NSString stringWithFormat:
            @"A file named \"%s\" already exists in:\n%s\n\nWhat would you like to do?",
            finalName.c_str(), finalDir.c_str()];
        [alert addButtonWithTitle:@"Auto-Rename"];
        [alert addButtonWithTitle:@"Replace / Overwrite"];
        [alert addButtonWithTitle:@"Cancel"];

        NSModalResponse resp = [alert runModal];
        if (resp == NSAlertFirstButtonReturn) {
            // Auto-Rename: generate candidate like 'file (1).ext'
            std::filesystem::path p(finalName);
            std::string stem = p.stem().string();
            std::string ext = p.extension().string();
            int counter = 1;
            while (true) {
                std::string candidate = stem + " (" + std::to_string(counter) + ")" + ext;
                if (!std::filesystem::exists(finalDir + "/" + candidate)) {
                    finalName = candidate;
                    break;
                }
                counter++;
            }
            _filenameField.stringValue = toNSString(finalName);
        } else if (resp == NSAlertThirdButtonReturn) {
            [self onCancelClicked];
            return;
        }
        // Second button: Replace / Overwrite continues
    }

    if (_orchestrator) {
        _orchestrator->commit_download(_downloadId, finalName, finalDir);
    }

    NSString* dlId = toNSString(_downloadId);
    _downloadId.clear();
    [self close];

    if (_delegate && [_delegate respondsToSelector:@selector(downloadDidStartWithId:)]) {
        [_delegate downloadDidStartWithId:dlId];
    }
}

- (void)onLaterClicked {
    [self stopTimer];
    std::string finalName = toCppString(_filenameField.stringValue);
    std::string finalDir = toCppString(_destDirField.stringValue);
    if (finalName.empty()) finalName = _filename;
    if (finalDir.empty()) {
        finalDir = toCppString([NSHomeDirectory() stringByAppendingPathComponent:@"Downloads/General"]);
    }

    try {
        std::filesystem::create_directories(finalDir);
    } catch (...) {}

    if (_orchestrator) {
        _orchestrator->download_later(_downloadId, finalName, finalDir);
    }

    NSString* dlId = toNSString(_downloadId);
    _downloadId.clear();
    [self close];

    if (_delegate && [_delegate respondsToSelector:@selector(downloadDidSaveLaterWithId:)]) {
        [_delegate downloadDidSaveLaterWithId:dlId];
    }
}

- (void)onCancelClicked {
    [self stopTimer];
    if (_orchestrator) {
        _orchestrator->discard_download(_downloadId);
    }

    NSString* dlId = toNSString(_downloadId);
    _downloadId.clear();
    [self close];

    if (_delegate && [_delegate respondsToSelector:@selector(downloadDidCancelWithId:)]) {
        [_delegate downloadDidCancelWithId:dlId];
    }
}

- (void)onDownloadInBrowserClicked {
    [self stopTimer];
    if (_orchestrator && !_url.empty()) {
        _orchestrator->add_bypassed_url(_url);
        std::string clean = _url.substr(0, _url.find_first_of("?#"));
        if (!clean.empty() && clean != _url) {
            _orchestrator->add_bypassed_url(clean);
        }
    }
    if (_orchestrator && !_downloadId.empty()) {
        _orchestrator->discard_download(_downloadId);
    }

    NSString* targetUrl = toNSString(_url);
    NSString* dlId = toNSString(_downloadId);
    _downloadId.clear();
    [self close];

    if (_delegate && [_delegate respondsToSelector:@selector(downloadDidCancelWithId:)]) {
        [_delegate downloadDidCancelWithId:dlId];
    }

    if (targetUrl && targetUrl.length > 0) {
        [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:targetUrl]];
    }
}

- (void)dealloc {
    [self stopTimer];
}

@end
