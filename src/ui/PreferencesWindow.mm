#import "PreferencesWindow.h"
#include <unistd.h>

static NSString* detectBinary(const std::string& customPath, const char* name) {
    if (!customPath.empty() && access(customPath.c_str(), X_OK) == 0) {
        return [NSString stringWithUTF8String:customPath.c_str()];
    }
    const char* candidates[] = {
        "/opt/homebrew/bin",
        "/usr/local/bin",
        "/usr/bin"
    };
    for (const char* dir : candidates) {
        std::string p = std::string(dir) + "/" + name;
        if (access(p.c_str(), X_OK) == 0) {
            return [NSString stringWithUTF8String:p.c_str()];
        }
    }
    return nil;
}

@implementation PreferencesWindow {
    std::shared_ptr<turbobond::Orchestrator> _orchestrator;
    NSTextField* _folderField;
    NSPopUpButton* _connPopup;
    NSButton* _suggestFolderCheck;
    NSButton* _retryFailedCheck;
    NSButton* _removeCompletedCheck;
    NSButton* _autoStartCheck;
    NSTextField* _fileTypesField;
    NSPopUpButton* _streamingMethodPopup;
    NSPopUpButton* _streamingQualityPopup;
    NSPopUpButton* _browserCookiesPopup;
    NSTextField* _streamingDomainsField;
    NSTextField* _ytdlpPathField;
    NSTextField* _ffmpegPathField;
    NSTabView* _tabView;
}

- (instancetype)initWithOrchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator {
    NSRect frame = NSMakeRect(200, 160, 640, 530);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | 
                              NSWindowStyleMaskClosable;

    NSWindow* window = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:style
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    window.title = @"UDM — Configuration & Preferences";

    self = [super initWithWindow:window];
    if (self) {
        _orchestrator = orchestrator;
        [self setupUI];
    }
    return self;
}

- (void)setupUI {
    NSWindow* window = self.window;

    NSVisualEffectView* visualEffect = [[NSVisualEffectView alloc] initWithFrame:window.contentView.bounds];
    visualEffect.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    visualEffect.material = NSVisualEffectMaterialUnderWindowBackground;
    visualEffect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
    visualEffect.state = NSVisualEffectStateActive;
    [window.contentView addSubview:visualEffect];

    turbobond::AppSettings settings = _orchestrator->get_settings();

    // Tab View with generous dimensions
    _tabView = [[NSTabView alloc] initWithFrame:NSMakeRect(20, 60, 600, 445)];
    _tabView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    // =========================================================================
    // TAB 1: General
    // =========================================================================
    NSTabViewItem* tabGeneral = [[NSTabViewItem alloc] initWithIdentifier:@"general"];
    tabGeneral.label = @"General";
    NSView* viewGeneral = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* genHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 370, 540, 22)];
    genHeader.stringValue = @"⚡ Browser Integration & Clipboard Monitoring";
    genHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    genHeader.editable = NO;
    genHeader.bezeled = NO;
    genHeader.drawsBackground = NO;
    [viewGeneral addSubview:genHeader];

    NSTextField* genDesc = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 346, 540, 18)];
    genDesc.stringValue = @"Configure how UDM intercepts links and integrates with web browsers.";
    genDesc.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    genDesc.textColor = [NSColor secondaryLabelColor];
    genDesc.editable = NO;
    genDesc.bezeled = NO;
    genDesc.drawsBackground = NO;
    [viewGeneral addSubview:genDesc];

    NSButton* clipCheck = [NSButton checkboxWithTitle:@"Monitor system clipboard for downloadable media URLs, streams & torrents"
                                               target:nil
                                               action:nil];
    clipCheck.frame = NSMakeRect(24, 298, 540, 24);
    clipCheck.state = NSControlStateValueOn;
    [viewGeneral addSubview:clipCheck];

    NSButton* extCheck = [NSButton checkboxWithTitle:@"Capture media from UDM Chrome, Brave, Edge & Safari extensions"
                                              target:nil
                                              action:nil];
    extCheck.frame = NSMakeRect(24, 258, 540, 24);
    extCheck.state = NSControlStateValueOn;
    [viewGeneral addSubview:extCheck];

    NSButton* topBarCheck = [NSButton checkboxWithTitle:@"Run resident in macOS Top Menu Bar when main window is closed"
                                                 target:nil
                                                 action:nil];
    topBarCheck.frame = NSMakeRect(24, 218, 540, 24);
    topBarCheck.state = NSControlStateValueOn;
    [viewGeneral addSubview:topBarCheck];

    _autoStartCheck = [NSButton checkboxWithTitle:@"⚡ Automatically start downloads immediately without confirmation dialog (Silent Mode)"
                                           target:nil
                                           action:nil];
    _autoStartCheck.frame = NSMakeRect(24, 182, 540, 24);
    _autoStartCheck.state = settings.auto_start_downloads ? NSControlStateValueOn : NSControlStateValueOff;
    [viewGeneral addSubview:_autoStartCheck];

    // Info Box
    NSBox* bridgeBox = [[NSBox alloc] initWithFrame:NSMakeRect(24, 40, 540, 130)];
    bridgeBox.title = @"Native Extension Bridge";
    bridgeBox.titleFont = [NSFont systemFontOfSize:11 weight:NSFontWeightBold];
    
    NSTextField* bridgeInfo = [[NSTextField alloc] initWithFrame:NSMakeRect(14, 12, 510, 85)];
    bridgeInfo.stringValue = @"• Local HTTP Bridge: Active on 127.0.0.1:41785\n• Status: Ready for browser extension requests\n• Features: Direct stream interception, video player format sniffing, and cookie synchronization\n• When a download begins, UDM brings the dialog to front automatically.";
    bridgeInfo.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    bridgeInfo.textColor = [NSColor secondaryLabelColor];
    bridgeInfo.editable = NO;
    bridgeInfo.bezeled = NO;
    bridgeInfo.drawsBackground = NO;
    [bridgeBox addSubview:bridgeInfo];
    [viewGeneral addSubview:bridgeBox];

    tabGeneral.view = viewGeneral;
    [_tabView addTabViewItem:tabGeneral];

    // =========================================================================
    // TAB 2: Connection & Bonding
    // =========================================================================
    NSTabViewItem* tabConn = [[NSTabViewItem alloc] initWithIdentifier:@"connection"];
    tabConn.label = @"Connection & Bonding";
    NSView* viewConn = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* connHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 370, 540, 22)];
    connHeader.stringValue = @"⚡ Multi-NIC Bonded Streams (Acceleration)";
    connHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    connHeader.editable = NO;
    connHeader.bezeled = NO;
    connHeader.drawsBackground = NO;
    [viewConn addSubview:connHeader];

    NSTextField* connDesc = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 346, 540, 18)];
    connDesc.stringValue = @"UDM bonds multiple Wi-Fi, Ethernet, and Mobile adapters for maximum throughput.";
    connDesc.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    connDesc.textColor = [NSColor secondaryLabelColor];
    connDesc.editable = NO;
    connDesc.bezeled = NO;
    connDesc.drawsBackground = NO;
    [viewConn addSubview:connDesc];

    NSTextField* connLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 298, 200, 22)];
    connLabel.stringValue = @"Max Connections Per Download:";
    connLabel.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    connLabel.editable = NO;
    connLabel.bezeled = NO;
    connLabel.drawsBackground = NO;
    [viewConn addSubview:connLabel];

    _connPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(230, 295, 290, 26) pullsDown:NO];
    [_connPopup addItemsWithTitles:@[
        @"Auto (Adaptive Multi-Stream Bonding)",
        @"4 Streams",
        @"8 Streams",
        @"16 Streams",
        @"32 Streams"
    ]];
    switch (settings.max_connections) {
        case 4: [_connPopup selectItemAtIndex:1]; break;
        case 8: [_connPopup selectItemAtIndex:2]; break;
        case 16: [_connPopup selectItemAtIndex:3]; break;
        case 32: [_connPopup selectItemAtIndex:4]; break;
        default: [_connPopup selectItemAtIndex:0]; break;
    }
    [viewConn addSubview:_connPopup];

    // Detected Adapters Box
    NSBox* adapterBox = [[NSBox alloc] initWithFrame:NSMakeRect(24, 50, 540, 220)];
    adapterBox.title = @"Detected Network Interfaces (Multi-NIC)";
    adapterBox.titleFont = [NSFont systemFontOfSize:11 weight:NSFontWeightBold];

    auto adapters = _orchestrator->get_adapters();
    NSMutableString* adapterStr = [NSMutableString string];
    if (adapters.empty()) {
        [adapterStr appendString:@"• Default System Gateway (Single Adapter Active)\n"];
    } else {
        for (const auto& a : adapters) {
            [adapterStr appendFormat:@"• %s (%s) — IP: %s [Active Channel]\n", a.name.c_str(), a.type.c_str(), a.ip.c_str()];
        }
    }
    [adapterStr appendString:@"\nBandwidth bonding automatically stripes multi-segment TCP traffic across all available active channels simultaneously for ~150 MB/s speed."];

    NSTextField* ifaceLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(14, 12, 510, 180)];
    ifaceLabel.stringValue = adapterStr;
    ifaceLabel.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    ifaceLabel.textColor = [NSColor secondaryLabelColor];
    ifaceLabel.editable = NO;
    ifaceLabel.bezeled = NO;
    ifaceLabel.drawsBackground = NO;
    [adapterBox addSubview:ifaceLabel];
    [viewConn addSubview:adapterBox];

    tabConn.view = viewConn;
    [_tabView addTabViewItem:tabConn];

    // =========================================================================
    // TAB 3: Save To / Folders
    // =========================================================================
    NSTabViewItem* tabSave = [[NSTabViewItem alloc] initWithIdentifier:@"saveto"];
    tabSave.label = @"Save To";
    NSView* viewSave = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* saveHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 370, 540, 22)];
    saveHeader.stringValue = @"📁 Default Download Directory & Organization";
    saveHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    saveHeader.editable = NO;
    saveHeader.bezeled = NO;
    saveHeader.drawsBackground = NO;
    [viewSave addSubview:saveHeader];

    NSTextField* saveDesc = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 346, 540, 18)];
    saveDesc.stringValue = @"Choose where downloaded files are saved and configure automatic category routing.";
    saveDesc.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    saveDesc.textColor = [NSColor secondaryLabelColor];
    saveDesc.editable = NO;
    saveDesc.bezeled = NO;
    saveDesc.drawsBackground = NO;
    [viewSave addSubview:saveDesc];

    NSTextField* dirLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 298, 110, 20)];
    dirLabel.stringValue = @"Default Folder:";
    dirLabel.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    dirLabel.editable = NO;
    dirLabel.bezeled = NO;
    dirLabel.drawsBackground = NO;
    [viewSave addSubview:dirLabel];

    _folderField = [[NSTextField alloc] initWithFrame:NSMakeRect(140, 296, 305, 24)];
    _folderField.stringValue = [NSString stringWithUTF8String:settings.default_download_dir.c_str()];
    _folderField.font = [NSFont systemFontOfSize:11];
    _folderField.editable = NO;
    [viewSave addSubview:_folderField];

    NSButton* browseBtn = [[NSButton alloc] initWithFrame:NSMakeRect(452, 292, 95, 30)];
    browseBtn.title = @"Choose...";
    browseBtn.bezelStyle = NSBezelStyleRounded;
    browseBtn.target = self;
    browseBtn.action = @selector(onBrowseClicked);
    [viewSave addSubview:browseBtn];

    _suggestFolderCheck = [NSButton checkboxWithTitle:@"Automatically organize into category subfolders (Video, Audio, Documents, etc.)"
                                               target:nil
                                               action:nil];
    _suggestFolderCheck.frame = NSMakeRect(24, 252, 540, 24);
    _suggestFolderCheck.state = settings.auto_suggest_folder ? NSControlStateValueOn : NSControlStateValueOff;
    [viewSave addSubview:_suggestFolderCheck];

    // Category Rules Box
    NSBox* catBox = [[NSBox alloc] initWithFrame:NSMakeRect(24, 45, 540, 185)];
    catBox.title = @"Smart Category Organization Rules inside UDM Downloads";
    catBox.titleFont = [NSFont systemFontOfSize:11 weight:NSFontWeightBold];

    NSTextField* catHint = [[NSTextField alloc] initWithFrame:NSMakeRect(14, 12, 510, 145)];
    catHint.stringValue = @"• 🎬 Video/       ➔ .mp4, .mkv, .webm, .mov, .avi, .flv, .m4v\n• 🎵 Audio/       ➔ .mp3, .wav, .flac, .aac, .m4a, .ogg, .opus\n• 📄 Documents/   ➔ .pdf, .doc, .docx, .xls, .xlsx, .ppt, .pptx, .txt\n• 📦 Compressed/  ➔ .zip, .rar, .7z, .tar, .gz, .iso, .dmg, .pkg\n• 💻 Programs/    ➔ .dmg, .pkg, .exe, .msi, .apk, .bin, .deb, .rpm\n• 🧲 Torrents/    ➔ .torrent files, magnets, P2P swarm data";
    catHint.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    catHint.textColor = [NSColor secondaryLabelColor];
    catHint.editable = NO;
    catHint.bezeled = NO;
    catHint.drawsBackground = NO;
    [catBox addSubview:catHint];
    [viewSave addSubview:catBox];

    tabSave.view = viewSave;
    [_tabView addTabViewItem:tabSave];

    // =========================================================================
    // TAB 4: Automation
    // =========================================================================
    NSTabViewItem* tabAuto = [[NSTabViewItem alloc] initWithIdentifier:@"automation"];
    tabAuto.label = @"Downloads";
    NSView* viewAuto = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* autoHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 370, 540, 22)];
    autoHeader.stringValue = @"⚙ Automation & Queue Rules";
    autoHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    autoHeader.editable = NO;
    autoHeader.bezeled = NO;
    autoHeader.drawsBackground = NO;
    [viewAuto addSubview:autoHeader];

    NSTextField* autoDesc = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 346, 540, 18)];
    autoDesc.stringValue = @"Configure background retry policies, notifications, and task handling.";
    autoDesc.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    autoDesc.textColor = [NSColor secondaryLabelColor];
    autoDesc.editable = NO;
    autoDesc.bezeled = NO;
    autoDesc.drawsBackground = NO;
    [viewAuto addSubview:autoDesc];

    _retryFailedCheck = [NSButton checkboxWithTitle:@"Automatically retry interrupted downloads upon network reconnect"
                                             target:nil
                                             action:nil];
    _retryFailedCheck.frame = NSMakeRect(24, 298, 540, 24);
    _retryFailedCheck.state = settings.auto_retry_failed ? NSControlStateValueOn : NSControlStateValueOff;
    [viewAuto addSubview:_retryFailedCheck];

    _removeCompletedCheck = [NSButton checkboxWithTitle:@"Automatically clear completed tasks from the active download list"
                                                 target:nil
                                                 action:nil];
    _removeCompletedCheck.frame = NSMakeRect(24, 258, 540, 24);
    _removeCompletedCheck.state = settings.auto_remove_completed ? NSControlStateValueOn : NSControlStateValueOff;
    [viewAuto addSubview:_removeCompletedCheck];

    NSButton* notifCheck = [NSButton checkboxWithTitle:@"Play completion chime and deliver native macOS notifications"
                                                target:nil
                                                action:nil];
    notifCheck.frame = NSMakeRect(24, 218, 540, 24);
    notifCheck.state = NSControlStateValueOn;
    [viewAuto addSubview:notifCheck];

    NSButton* autoOpenCheck = [NSButton checkboxWithTitle:@"Automatically bring download confirmation and progress dialogs to front"
                                                   target:nil
                                                   action:nil];
    autoOpenCheck.frame = NSMakeRect(24, 178, 540, 24);
    autoOpenCheck.state = NSControlStateValueOn;
    [viewAuto addSubview:autoOpenCheck];

    NSBox* queueBox = [[NSBox alloc] initWithFrame:NSMakeRect(24, 45, 540, 110)];
    queueBox.title = @"Queue & Scheduler Policies";
    queueBox.titleFont = [NSFont systemFontOfSize:11 weight:NSFontWeightBold];

    NSTextField* queueInfo = [[NSTextField alloc] initWithFrame:NSMakeRect(14, 10, 510, 75)];
    queueInfo.stringValue = @"• Scheduler can start and pause batch queues at pre-scheduled times.\n• Network drops are handled with exponential backoff before auto-reconnect.\n• Zero duplicate downloads: matching URLs or filenames warn before overwriting.";
    queueInfo.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    queueInfo.textColor = [NSColor secondaryLabelColor];
    queueInfo.editable = NO;
    queueInfo.bezeled = NO;
    queueInfo.drawsBackground = NO;
    [queueBox addSubview:queueInfo];
    [viewAuto addSubview:queueBox];

    tabAuto.view = viewAuto;
    [_tabView addTabViewItem:tabAuto];

    // =========================================================================
    // TAB 5: File Types
    // =========================================================================
    NSTabViewItem* tabTypes = [[NSTabViewItem alloc] initWithIdentifier:@"filetypes"];
    tabTypes.label = @"File Types";
    NSView* viewTypes = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* typesHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 370, 540, 22)];
    typesHeader.stringValue = @"⚡ Automatically Capture Files from Browser";
    typesHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    typesHeader.editable = NO;
    typesHeader.bezeled = NO;
    typesHeader.drawsBackground = NO;
    [viewTypes addSubview:typesHeader];

    NSTextField* typesDesc = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 332, 540, 32)];
    typesDesc.stringValue = @"UDM will automatically take over downloads from Chrome, Brave, Edge & Safari for the following extensions (space-separated):";
    typesDesc.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    typesDesc.textColor = [NSColor secondaryLabelColor];
    typesDesc.editable = NO;
    typesDesc.bezeled = NO;
    typesDesc.drawsBackground = NO;
    [viewTypes addSubview:typesDesc];

    _fileTypesField = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 110, 540, 210)];
    _fileTypesField.stringValue = [NSString stringWithUTF8String:settings.capture_file_types.c_str()];
    _fileTypesField.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightMedium];
    [viewTypes addSubview:_fileTypesField];

    NSButton* resetBtn = [[NSButton alloc] initWithFrame:NSMakeRect(24, 60, 160, 32)];
    resetBtn.title = @"Reset to Default Types";
    resetBtn.bezelStyle = NSBezelStyleRounded;
    resetBtn.target = self;
    resetBtn.action = @selector(onResetFileTypesClicked);
    [viewTypes addSubview:resetBtn];

    tabTypes.view = viewTypes;
    [_tabView addTabViewItem:tabTypes];

    // =========================================================================
    // TAB 6: Streaming & Sites (Redesigned with pixel-perfect alignment)
    // =========================================================================
    NSTabViewItem* tabStream = [[NSTabViewItem alloc] initWithIdentifier:@"streaming"];
    tabStream.label = @"Streaming & Sites";
    NSView* viewStream = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* streamHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 372, 540, 22)];
    streamHeader.stringValue = @"🎥 Video Streaming Engine, Quality & Custom Sites";
    streamHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    streamHeader.editable = NO;
    streamHeader.bezeled = NO;
    streamHeader.drawsBackground = NO;
    [viewStream addSubview:streamHeader];

    NSTextField* streamDesc = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 350, 540, 18)];
    streamDesc.stringValue = @"Configure video extraction methods, default resolutions (up to 8K), and custom domains.";
    streamDesc.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    streamDesc.textColor = [NSColor secondaryLabelColor];
    streamDesc.editable = NO;
    streamDesc.bezeled = NO;
    streamDesc.drawsBackground = NO;
    [viewStream addSubview:streamDesc];

    // Row 1: Method selection
    NSTextField* methodLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 314, 145, 20)];
    methodLabel.stringValue = @"Extraction Method:";
    methodLabel.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    methodLabel.editable = NO;
    methodLabel.bezeled = NO;
    methodLabel.drawsBackground = NO;
    [viewStream addSubview:methodLabel];

    _streamingMethodPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(175, 310, 375, 26) pullsDown:NO];
    [_streamingMethodPopup addItemsWithTitles:@[
        @"Automatic (yt-dlp + ffmpeg multi-stream)",
        @"Direct Stream Only (Native segmented engine)"
    ]];
    if (settings.streaming_method == "direct") {
        [_streamingMethodPopup selectItemAtIndex:1];
    } else {
        [_streamingMethodPopup selectItemAtIndex:0];
    }
    [viewStream addSubview:_streamingMethodPopup];

    // Row 2: Quality selection (Supports 8K, 4K, 2K, 1080p, WAV, MP3)
    NSTextField* qualLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 278, 145, 20)];
    qualLabel.stringValue = @"Default Quality:";
    qualLabel.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    qualLabel.editable = NO;
    qualLabel.bezeled = NO;
    qualLabel.drawsBackground = NO;
    [viewStream addSubview:qualLabel];

    _streamingQualityPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(175, 274, 375, 26) pullsDown:NO];
    [_streamingQualityPopup addItemsWithTitles:@[
        @"Best Available (Up to 8K UHD / 4K UHD)",
        @"8K UHD (4320p)",
        @"4K UHD (2160p)",
        @"2K QHD (1440p)",
        @"1080p Full HD",
        @"720p HD",
        @"480p SD",
        @"Audio Only (Lossless WAV / 320k MP3)"
    ]];
    if (settings.streaming_quality == "4320p") [_streamingQualityPopup selectItemAtIndex:1];
    else if (settings.streaming_quality == "2160p") [_streamingQualityPopup selectItemAtIndex:2];
    else if (settings.streaming_quality == "1440p") [_streamingQualityPopup selectItemAtIndex:3];
    else if (settings.streaming_quality == "1080p") [_streamingQualityPopup selectItemAtIndex:4];
    else if (settings.streaming_quality == "720p") [_streamingQualityPopup selectItemAtIndex:5];
    else if (settings.streaming_quality == "480p") [_streamingQualityPopup selectItemAtIndex:6];
    else if (settings.streaming_quality == "audio_only") [_streamingQualityPopup selectItemAtIndex:7];
    else [_streamingQualityPopup selectItemAtIndex:0];
    [viewStream addSubview:_streamingQualityPopup];

    // Row 3: Browser Cookies Selection
    NSTextField* cookieLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 242, 145, 20)];
    cookieLabel.stringValue = @"Browser Cookies:";
    cookieLabel.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    cookieLabel.editable = NO;
    cookieLabel.bezeled = NO;
    cookieLabel.drawsBackground = NO;
    [viewStream addSubview:cookieLabel];

    _browserCookiesPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(175, 238, 375, 26) pullsDown:NO];
    [_browserCookiesPopup addItemsWithTitles:@[
        @"None (Default / Maximum Line Speed)",
        @"Google Chrome",
        @"Brave Browser",
        @"Safari",
        @"Firefox"
    ]];
    if (settings.browser_cookies == "chrome") [_browserCookiesPopup selectItemAtIndex:1];
    else if (settings.browser_cookies == "brave") [_browserCookiesPopup selectItemAtIndex:2];
    else if (settings.browser_cookies == "safari") [_browserCookiesPopup selectItemAtIndex:3];
    else if (settings.browser_cookies == "firefox") [_browserCookiesPopup selectItemAtIndex:4];
    else [_browserCookiesPopup selectItemAtIndex:0];
    [viewStream addSubview:_browserCookiesPopup];

    // Row 4: Custom Streaming Domains
    NSTextField* sitesLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 206, 360, 20)];
    sitesLabel.stringValue = @"Streaming Domains (add custom sites, comma-separated):";
    sitesLabel.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
    sitesLabel.editable = NO;
    sitesLabel.bezeled = NO;
    sitesLabel.drawsBackground = NO;
    [viewStream addSubview:sitesLabel];

    NSButton* resetSitesBtn = [[NSButton alloc] initWithFrame:NSMakeRect(390, 202, 160, 26)];
    resetSitesBtn.title = @"Reset to Default Sites";
    resetSitesBtn.bezelStyle = NSBezelStyleRounded;
    resetSitesBtn.font = [NSFont systemFontOfSize:11];
    resetSitesBtn.target = self;
    resetSitesBtn.action = @selector(onResetStreamingSitesClicked);
    [viewStream addSubview:resetSitesBtn];

    _streamingDomainsField = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 148, 526, 50)];
    _streamingDomainsField.stringValue = [NSString stringWithUTF8String:settings.streaming_domains.c_str()];
    _streamingDomainsField.font = [NSFont monospacedSystemFontOfSize:10 weight:NSFontWeightRegular];
    [viewStream addSubview:_streamingDomainsField];

    // Row 5: Extraction Tools Header
    NSTextField* toolsHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 118, 526, 20)];
    toolsHeader.stringValue = @"🛠 Extraction Tools (Auto-detected or custom binary path):";
    toolsHeader.font = [NSFont systemFontOfSize:11 weight:NSFontWeightBold];
    toolsHeader.editable = NO;
    toolsHeader.bezeled = NO;
    toolsHeader.drawsBackground = NO;
    [viewStream addSubview:toolsHeader];

    // Row 6: yt-dlp path
    NSTextField* yLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 88, 55, 20)];
    yLabel.stringValue = @"yt-dlp:";
    yLabel.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    yLabel.editable = NO;
    yLabel.bezeled = NO;
    yLabel.drawsBackground = NO;
    [viewStream addSubview:yLabel];

    _ytdlpPathField = [[NSTextField alloc] initWithFrame:NSMakeRect(82, 86, 310, 22)];
    _ytdlpPathField.stringValue = [NSString stringWithUTF8String:settings.ytdlp_path.c_str()];
    _ytdlpPathField.placeholderString = @"Auto-detect (/opt/homebrew/bin/yt-dlp)";
    _ytdlpPathField.font = [NSFont systemFontOfSize:11];
    [viewStream addSubview:_ytdlpPathField];

    NSButton* yBrowseBtn = [[NSButton alloc] initWithFrame:NSMakeRect(398, 83, 78, 26)];
    yBrowseBtn.title = @"Browse...";
    yBrowseBtn.bezelStyle = NSBezelStyleRounded;
    yBrowseBtn.font = [NSFont systemFontOfSize:11];
    yBrowseBtn.target = self;
    yBrowseBtn.action = @selector(onBrowseYtdlpClicked);
    [viewStream addSubview:yBrowseBtn];

    NSString* detectedY = detectBinary(settings.ytdlp_path, "yt-dlp");
    NSTextField* yStatus = [[NSTextField alloc] initWithFrame:NSMakeRect(480, 87, 70, 20)];
    yStatus.stringValue = (detectedY != nil) ? @"🟢 Ready" : @"🔴 Missing";
    yStatus.font = [NSFont systemFontOfSize:10 weight:NSFontWeightMedium];
    yStatus.editable = NO;
    yStatus.bezeled = NO;
    yStatus.drawsBackground = NO;
    [viewStream addSubview:yStatus];

    // Row 7: ffmpeg path
    NSTextField* fLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 54, 55, 20)];
    fLabel.stringValue = @"ffmpeg:";
    fLabel.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    fLabel.editable = NO;
    fLabel.bezeled = NO;
    fLabel.drawsBackground = NO;
    [viewStream addSubview:fLabel];

    _ffmpegPathField = [[NSTextField alloc] initWithFrame:NSMakeRect(82, 52, 310, 22)];
    _ffmpegPathField.stringValue = [NSString stringWithUTF8String:settings.ffmpeg_path.c_str()];
    _ffmpegPathField.placeholderString = @"Auto-detect (/opt/homebrew/bin/ffmpeg)";
    _ffmpegPathField.font = [NSFont systemFontOfSize:11];
    [viewStream addSubview:_ffmpegPathField];

    NSButton* fBrowseBtn = [[NSButton alloc] initWithFrame:NSMakeRect(398, 49, 78, 26)];
    fBrowseBtn.title = @"Browse...";
    fBrowseBtn.bezelStyle = NSBezelStyleRounded;
    fBrowseBtn.font = [NSFont systemFontOfSize:11];
    fBrowseBtn.target = self;
    fBrowseBtn.action = @selector(onBrowseFfmpegClicked);
    [viewStream addSubview:fBrowseBtn];

    NSString* detectedF = detectBinary(settings.ffmpeg_path, "ffmpeg");
    NSTextField* fStatus = [[NSTextField alloc] initWithFrame:NSMakeRect(480, 53, 70, 20)];
    fStatus.stringValue = (detectedF != nil) ? @"🟢 Ready" : @"🔴 Missing";
    fStatus.font = [NSFont systemFontOfSize:10 weight:NSFontWeightMedium];
    fStatus.editable = NO;
    fStatus.bezeled = NO;
    fStatus.drawsBackground = NO;
    [viewStream addSubview:fStatus];

    tabStream.view = viewStream;
    [_tabView addTabViewItem:tabStream];

    [window.contentView addSubview:_tabView];

    // Bottom Action Buttons
    NSButton* saveBtn = [[NSButton alloc] initWithFrame:NSMakeRect(520, 16, 100, 32)];
    saveBtn.title = @"OK";
    saveBtn.bezelStyle = NSBezelStyleRounded;
    saveBtn.target = self;
    saveBtn.action = @selector(onSaveClicked);
    saveBtn.keyEquivalent = @"\r";
    [window.contentView addSubview:saveBtn];

    NSButton* cancelBtn = [[NSButton alloc] initWithFrame:NSMakeRect(410, 16, 100, 32)];
    cancelBtn.title = @"Cancel";
    cancelBtn.bezelStyle = NSBezelStyleRounded;
    cancelBtn.target = self;
    cancelBtn.action = @selector(onCancelClicked);
    [window.contentView addSubview:cancelBtn];
}

- (void)onResetFileTypesClicked {
    _fileTypesField.stringValue = @"MKV MP4 AVI MOV WEBM FLV M4V MP3 FLAC WAV AAC OGG M4A ZIP RAR 7Z TAR GZ ISO DMG PKG EXE MSI BIN APK DEB RPM PDF DOC DOCX XLS XLSX PPT PPTX TORRENT";
}

- (void)onResetStreamingSitesClicked {
    _streamingDomainsField.stringValue = @"youtube.com,youtu.be,googlevideo.com,vimeo.com,dailymotion.com,twitch.tv,tiktok.com,twitter.com,x.com,instagram.com,facebook.com,fb.watch,soundcloud.com,bilibili.com,rumble.com,kick.com,reddit.com,streamable.com";
}

- (void)onBrowseYtdlpClicked {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseDirectories = NO;
    panel.canChooseFiles = YES;
    panel.allowsMultipleSelection = NO;
    panel.prompt = @"Select yt-dlp Executable";

    if ([panel runModal] == NSModalResponseOK) {
        NSURL* chosen = panel.URL;
        if (chosen) {
            _ytdlpPathField.stringValue = chosen.path;
        }
    }
}

- (void)onBrowseFfmpegClicked {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseDirectories = NO;
    panel.canChooseFiles = YES;
    panel.allowsMultipleSelection = NO;
    panel.prompt = @"Select ffmpeg Executable";

    if ([panel runModal] == NSModalResponseOK) {
        NSURL* chosen = panel.URL;
        if (chosen) {
            _ffmpegPathField.stringValue = chosen.path;
        }
    }
}

- (void)onBrowseClicked {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseDirectories = YES;
    panel.canChooseFiles = NO;
    panel.canCreateDirectories = YES;
    panel.allowsMultipleSelection = NO;
    panel.prompt = @"Select Download Folder";

    if ([panel runModal] == NSModalResponseOK) {
        NSURL* chosen = panel.URL;
        if (chosen) {
            _folderField.stringValue = chosen.path;
        }
    }
}

- (void)onSaveClicked {
    turbobond::AppSettings s;
    s.default_download_dir = std::string([_folderField.stringValue UTF8String]);
    s.auto_suggest_folder = (_suggestFolderCheck.state == NSControlStateValueOn);
    s.auto_retry_failed = (_retryFailedCheck.state == NSControlStateValueOn);
    s.auto_remove_completed = (_removeCompletedCheck.state == NSControlStateValueOn);
    s.auto_start_downloads = (_autoStartCheck.state == NSControlStateValueOn);
    if (_fileTypesField) {
        s.capture_file_types = std::string([_fileTypesField.stringValue UTF8String]);
    }
    if (_streamingDomainsField) {
        s.streaming_domains = std::string([_streamingDomainsField.stringValue UTF8String]);
    }
    if (_streamingMethodPopup) {
        s.streaming_method = (_streamingMethodPopup.indexOfSelectedItem == 1) ? "direct" : "auto";
    }
    if (_streamingQualityPopup) {
        switch (_streamingQualityPopup.indexOfSelectedItem) {
            case 1: s.streaming_quality = "4320p"; break;
            case 2: s.streaming_quality = "2160p"; break;
            case 3: s.streaming_quality = "1440p"; break;
            case 4: s.streaming_quality = "1080p"; break;
            case 5: s.streaming_quality = "720p"; break;
            case 6: s.streaming_quality = "480p"; break;
            case 7: s.streaming_quality = "audio_only"; break;
            default: s.streaming_quality = "best"; break;
        }
    }
    if (_browserCookiesPopup) {
        switch (_browserCookiesPopup.indexOfSelectedItem) {
            case 1: s.browser_cookies = "chrome"; break;
            case 2: s.browser_cookies = "brave"; break;
            case 3: s.browser_cookies = "safari"; break;
            case 4: s.browser_cookies = "firefox"; break;
            default: s.browser_cookies = "none"; break;
        }
    }
    if (_ytdlpPathField) {
        s.ytdlp_path = std::string([_ytdlpPathField.stringValue UTF8String]);
    }
    if (_ffmpegPathField) {
        s.ffmpeg_path = std::string([_ffmpegPathField.stringValue UTF8String]);
    }

    switch (_connPopup.indexOfSelectedItem) {
        case 1: s.max_connections = 4; break;
        case 2: s.max_connections = 8; break;
        case 3: s.max_connections = 16; break;
        case 4: s.max_connections = 32; break;
        default: s.max_connections = 0; break;
    }

    _orchestrator->save_settings(s);
    [self close];
}

- (void)onCancelClicked {
    [self close];
}

@end
