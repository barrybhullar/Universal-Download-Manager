#import "PopoutDownloader.h"
#include <vector>

// IDM Vibrant Green Progress Bar
@interface IDMProgressBarView : NSView
@property (nonatomic, assign) double progress;
@property (nonatomic, copy) NSString* text;
@end

@implementation IDMProgressBarView

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    NSRect bounds = self.bounds;

    // Track background
    NSBezierPath* bgPath = [NSBezierPath bezierPathWithRoundedRect:bounds xRadius:3 yRadius:3];
    [[NSColor quaternaryLabelColor] setFill];
    [bgPath fill];

    // IDM Vibrant Green Fill
    if (_progress > 0.0) {
        CGFloat fillW = bounds.size.width * (_progress / 100.0);
        if (fillW > bounds.size.width) fillW = bounds.size.width;
        NSRect fillRect = NSMakeRect(0, 0, fillW, bounds.size.height);
        NSBezierPath* fillPath = [NSBezierPath bezierPathWithRoundedRect:fillRect xRadius:3 yRadius:3];

        NSGradient* grad = [[NSGradient alloc] initWithStartingColor:[NSColor colorWithCalibratedRed:0.18 green:0.82 blue:0.38 alpha:1.0]
                                                          endingColor:[NSColor colorWithCalibratedRed:0.10 green:0.65 blue:0.28 alpha:1.0]];
        [grad drawInBezierPath:fillPath angle:90];
    }

    // Border
    [[NSColor tertiaryLabelColor] setStroke];
    bgPath.lineWidth = 0.8;
    [bgPath stroke];

    // Centered percentage text
    NSString* displayStr = _text ? _text : [NSString stringWithFormat:@"%.1f%%", _progress];
    NSDictionary* attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:10 weight:NSFontWeightBold],
        NSForegroundColorAttributeName: [NSColor whiteColor]
    };
    NSSize textSize = [displayStr sizeWithAttributes:attrs];
    NSPoint textPoint = NSMakePoint((bounds.size.width - textSize.width) / 2.0, (bounds.size.height - textSize.height) / 2.0);
    [displayStr drawAtPoint:textPoint withAttributes:attrs];
}

@end

// Connection Start Positions & Progress Bar (IDM Style with Red Ticks)
@interface IDMConnectionBarView : NSView
@property (nonatomic, assign) std::vector<turbobond::StreamSegment> segments;
@end

@implementation IDMConnectionBarView

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    NSRect bounds = self.bounds;

    // Background track
    [[NSColor colorWithCalibratedWhite:0.92 alpha:1.0] setFill];
    NSRectFill(bounds);

    [[NSColor lightGrayColor] setStroke];
    NSFrameRect(bounds);

    if (_segments.empty()) {
        NSRect fillRect = NSMakeRect(0, 0, bounds.size.width, bounds.size.height);
        NSGradient* blueGrad = [[NSGradient alloc] initWithStartingColor:[NSColor colorWithCalibratedRed:0.0 green:0.50 blue:0.90 alpha:1.0]
                                                              endingColor:[NSColor colorWithCalibratedRed:0.2 green:0.75 blue:1.0 alpha:1.0]];
        [blueGrad drawInRect:fillRect angle:90];
        return;
    }

    size_t count = _segments.size();
    CGFloat segWidth = bounds.size.width / static_cast<CGFloat>(count);

    for (size_t i = 0; i < count; ++i) {
        const auto& seg = _segments[i];
        CGFloat segStartX = i * segWidth;

        // Progress fill (blue / cyan gradient like IDM Screenshot 3)
        double fillRatio = 0.0;
        int64_t segTotal = seg.end_byte - seg.start_byte + 1;
        if (segTotal > 0) {
            fillRatio = static_cast<double>(seg.downloaded_bytes) / segTotal;
            if (fillRatio > 1.0) fillRatio = 1.0;
        }

        if (fillRatio > 0.0) {
            NSRect fillRect = NSMakeRect(segStartX, 0, segWidth * fillRatio, bounds.size.height);
            NSGradient* blueGrad = [[NSGradient alloc] initWithStartingColor:[NSColor colorWithCalibratedRed:0.0 green:0.45 blue:0.85 alpha:1.0]
                                                                  endingColor:[NSColor colorWithCalibratedRed:0.1 green:0.65 blue:0.95 alpha:1.0]];
            [blueGrad drawInRect:fillRect angle:90];
        }

        // Red vertical start position tick mark (Exact IDM hallmark!)
        [[NSColor redColor] setStroke];
        [NSBezierPath strokeLineFromPoint:NSMakePoint(segStartX, 0) toPoint:NSMakePoint(segStartX, bounds.size.height)];
    }
}

@end

@interface PopoutDownloader () <NSTableViewDataSource, NSTableViewDelegate, NSWindowDelegate>
@end

@implementation PopoutDownloader {
    std::string _downloadId;
    std::shared_ptr<turbobond::Orchestrator> _orchestrator;
    std::vector<turbobond::StreamSegment> _currentSegments;

    NSTabView* _tabView;
    NSTextField* _urlLabel;
    NSTextField* _statusLabel;
    NSTextField* _sizeLabel;
    NSTextField* _downloadedLabel;
    NSTextField* _speedLabel;
    NSTextField* _etaLabel;
    NSTextField* _resumeLabel;
    IDMProgressBarView* _progressBar;
    NSButton* _detailsBtn;
    NSButton* _openFolderBtn;
    NSButton* _browserDownloadBtn;
    NSButton* _pauseBtn;
    NSButton* _cancelBtn;

    NSView* _detailsContainer;
    IDMConnectionBarView* _connBar;
    NSTableView* _streamsTable;
    NSScrollView* _tableScroll;

    BOOL _detailsExpanded;
    NSTimer* _timer;
}

- (instancetype)initWithDownloadId:(const std::string&)downloadId orchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator {
    NSRect frame = NSMakeRect(200, 200, 560, 260);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | 
                              NSWindowStyleMaskClosable | 
                              NSWindowStyleMaskMiniaturizable;

    NSWindow* window = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:style
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    window.title = @"Download Status";

    self = [super initWithWindow:window];
    if (self) {
        window.delegate = self;
        _downloadId = downloadId;
        _orchestrator = orchestrator;
        _detailsExpanded = NO;
        [self setupUI];
        [self startTimer];
    }
    return self;
}

- (NSString*)downloadId {
    return [NSString stringWithUTF8String:_downloadId.c_str()];
}

- (void)setupUI {
    NSWindow* window = self.window;

    // Tabs at the top: Download status | Speed Limiter | Options on completion
    _tabView = [[NSTabView alloc] initWithFrame:NSMakeRect(10, 10, 540, 240)];
    _tabView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    NSTabViewItem* statusTab = [[NSTabViewItem alloc] initWithIdentifier:@"status"];
    statusTab.label = @"Download status";
    NSView* tabViewContent = [[NSView alloc] initWithFrame:_tabView.bounds];

    // Primary Info Rows (Screenshots 2 & 3)
    _urlLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(16, 175, 508, 18)];
    _urlLabel.stringValue = @"http://...";
    _urlLabel.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
    _urlLabel.textColor = [NSColor labelColor];
    _urlLabel.editable = NO;
    _urlLabel.bezeled = NO;
    _urlLabel.drawsBackground = NO;
    _urlLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [tabViewContent addSubview:_urlLabel];

    auto makeRow = ^NSTextField*(NSString* titleStr, CGFloat y, NSColor* valColor) {
        NSTextField* t = [[NSTextField alloc] initWithFrame:NSMakeRect(16, y, 120, 18)];
        t.stringValue = titleStr;
        t.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
        t.textColor = [NSColor labelColor];
        t.editable = NO;
        t.bezeled = NO;
        t.drawsBackground = NO;
        [tabViewContent addSubview:t];

        NSTextField* v = [[NSTextField alloc] initWithFrame:NSMakeRect(140, y, 380, 18)];
        v.stringValue = @"-";
        v.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
        v.textColor = valColor ? valColor : [NSColor labelColor];
        v.editable = NO;
        v.bezeled = NO;
        v.drawsBackground = NO;
        [tabViewContent addSubview:v];
        return v;
    };

    _statusLabel = makeRow(@"Status", 154, [NSColor colorWithCalibratedRed:0.0 green:0.35 blue:0.85 alpha:1.0]);
    _sizeLabel = makeRow(@"File size", 134, nil);
    _downloadedLabel = makeRow(@"Downloaded", 114, nil);
    _speedLabel = makeRow(@"Transfer rate", 94, nil);
    _etaLabel = makeRow(@"Time left", 74, nil);
    _resumeLabel = makeRow(@"Resume capability", 54, nil);

    _resumeLabel.stringValue = @"Yes";

    // Green Progress Bar
    _progressBar = [[IDMProgressBarView alloc] initWithFrame:NSMakeRect(16, 32, 508, 16)];
    [tabViewContent addSubview:_progressBar];

    // Buttons Row: Show details >> | Pause | Cancel
    _detailsBtn = [[NSButton alloc] initWithFrame:NSMakeRect(16, 4, 110, 24)];
    _detailsBtn.title = @"Show details >>";
    _detailsBtn.bezelStyle = NSBezelStyleRounded;
    _detailsBtn.target = self;
    _detailsBtn.action = @selector(onToggleDetailsClicked);
    _detailsBtn.toolTip = @"Toggle connection stream view and download chunk map";
    [tabViewContent addSubview:_detailsBtn];

    _openFolderBtn = [[NSButton alloc] initWithFrame:NSMakeRect(260, 4, 96, 24)];
    _openFolderBtn.title = @"Open Folder";
    _openFolderBtn.bezelStyle = NSBezelStyleRounded;
    _openFolderBtn.target = self;
    _openFolderBtn.action = @selector(onOpenFolderClicked);
    _openFolderBtn.hidden = YES;
    _openFolderBtn.toolTip = @"Reveal downloaded file in Finder";
    [tabViewContent addSubview:_openFolderBtn];

    _browserDownloadBtn = [[NSButton alloc] initWithFrame:NSMakeRect(186, 4, 168, 24)];
    _browserDownloadBtn.title = @"Download in Browser";
    _browserDownloadBtn.bezelStyle = NSBezelStyleRounded;
    _browserDownloadBtn.target = self;
    _browserDownloadBtn.action = @selector(onBrowserDownloadClicked);
    _browserDownloadBtn.hidden = YES;
    _browserDownloadBtn.toolTip = @"Bypass UDM and download natively in browser to pass Cloudflare or login challenges";
    [tabViewContent addSubview:_browserDownloadBtn];

    _pauseBtn = [[NSButton alloc] initWithFrame:NSMakeRect(360, 4, 80, 24)];
    _pauseBtn.title = @"Pause";
    _pauseBtn.bezelStyle = NSBezelStyleRounded;
    _pauseBtn.target = self;
    _pauseBtn.action = @selector(onPauseClicked);
    _pauseBtn.toolTip = @"Pause or resume this download";
    [tabViewContent addSubview:_pauseBtn];

    _cancelBtn = [[NSButton alloc] initWithFrame:NSMakeRect(444, 4, 80, 24)];
    _cancelBtn.title = @"Cancel";
    _cancelBtn.bezelStyle = NSBezelStyleRounded;
    _cancelBtn.target = self;
    _cancelBtn.action = @selector(onCancelClicked);
    _cancelBtn.toolTip = @"Cancel and stop this download";
    [tabViewContent addSubview:_cancelBtn];

    // Details Container (Revealed when _detailsExpanded is YES)
    _detailsContainer = [[NSView alloc] initWithFrame:NSMakeRect(16, -180, 508, 175)];
    _detailsContainer.hidden = YES;

    NSTextField* connHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 155, 508, 16)];
    connHeader.stringValue = @"Start positions and download progress by connections";
    connHeader.font = [NSFont systemFontOfSize:10 weight:NSFontWeightMedium];
    connHeader.alignment = NSTextAlignmentCenter;
    connHeader.textColor = [NSColor labelColor];
    connHeader.editable = NO;
    connHeader.bezeled = NO;
    connHeader.drawsBackground = NO;
    [_detailsContainer addSubview:connHeader];

    _connBar = [[IDMConnectionBarView alloc] initWithFrame:NSMakeRect(0, 136, 508, 16)];
    [_detailsContainer addSubview:_connBar];

    // Multi-Connection Streams Table (Columns: N. | Downloaded | Info)
    _tableScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 508, 130)];
    _tableScroll.hasVerticalScroller = YES;
    _tableScroll.borderType = NSBezelBorder;

    _streamsTable = [[NSTableView alloc] initWithFrame:_tableScroll.bounds];
    _streamsTable.dataSource = self;
    _streamsTable.delegate = self;
    _streamsTable.rowHeight = 18;
    _streamsTable.usesAlternatingRowBackgroundColors = YES;

    NSTableColumn* colNum = [[NSTableColumn alloc] initWithIdentifier:@"col_num"];
    colNum.title = @"N.";
    colNum.width = 40;
    [_streamsTable addTableColumn:colNum];

    NSTableColumn* colBytes = [[NSTableColumn alloc] initWithIdentifier:@"col_bytes"];
    colBytes.title = @"Downloaded";
    colBytes.width = 130;
    [_streamsTable addTableColumn:colBytes];

    NSTableColumn* colInfo = [[NSTableColumn alloc] initWithIdentifier:@"col_info"];
    colInfo.title = @"Info";
    colInfo.width = 320;
    [_streamsTable addTableColumn:colInfo];

    _tableScroll.documentView = _streamsTable;
    [_detailsContainer addSubview:_tableScroll];
    [tabViewContent addSubview:_detailsContainer];

    statusTab.view = tabViewContent;
    [_tabView addTabViewItem:statusTab];

    // Additional IDM Tabs
    NSTabViewItem* limiterTab = [[NSTabViewItem alloc] initWithIdentifier:@"limiter"];
    limiterTab.label = @"Speed Limiter";
    NSView* limiterView = [[NSView alloc] initWithFrame:_tabView.bounds];
    NSTextField* lHint = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 150, 480, 20)];
    lHint.stringValue = @"⚡ UDM Dynamic Speed Limiter: Unlimited Maximum Acceleration";
    lHint.font = [NSFont systemFontOfSize:11];
    lHint.editable = NO;
    lHint.bezeled = NO;
    lHint.drawsBackground = NO;
    [limiterView addSubview:lHint];
    limiterTab.view = limiterView;
    [_tabView addTabViewItem:limiterTab];

    NSTabViewItem* optTab = [[NSTabViewItem alloc] initWithIdentifier:@"options"];
    optTab.label = @"Options on completion";
    NSView* optView = [[NSView alloc] initWithFrame:_tabView.bounds];
    NSButton* opt1 = [NSButton checkboxWithTitle:@"Open file when download is completed" target:nil action:nil];
    opt1.frame = NSMakeRect(20, 150, 400, 20);
    [optView addSubview:opt1];
    optTab.view = optView;
    [_tabView addTabViewItem:optTab];

    [window.contentView addSubview:_tabView];
    [self updateProgress];
}

- (void)onToggleDetailsClicked {
    _detailsExpanded = !_detailsExpanded;
    NSWindow* window = self.window;
    NSRect frame = window.frame;

    if (_detailsExpanded) {
        _detailsBtn.title = @"<< Hide details";
        frame.size.height = 460;
        frame.origin.y -= 200; // expand downward
        [window setFrame:frame display:YES animate:YES];

        _tabView.frame = NSMakeRect(10, 10, 540, 440);
        _detailsContainer.frame = NSMakeRect(16, 32, 508, 175);
        _detailsContainer.hidden = NO;

        // Shift top items upward
        _urlLabel.frame = NSMakeRect(16, 375, 508, 18);
        _statusLabel.superview.subviews[1].frame = NSMakeRect(16, 354, 120, 18);
        _statusLabel.frame = NSMakeRect(140, 354, 380, 18);
        _sizeLabel.superview.subviews[3].frame = NSMakeRect(16, 334, 120, 18);
        _sizeLabel.frame = NSMakeRect(140, 334, 380, 18);
        _downloadedLabel.superview.subviews[5].frame = NSMakeRect(16, 314, 120, 18);
        _downloadedLabel.frame = NSMakeRect(140, 314, 380, 18);
        _speedLabel.superview.subviews[7].frame = NSMakeRect(16, 294, 120, 18);
        _speedLabel.frame = NSMakeRect(140, 294, 380, 18);
        _etaLabel.superview.subviews[9].frame = NSMakeRect(16, 274, 120, 18);
        _etaLabel.frame = NSMakeRect(140, 274, 380, 18);
        _resumeLabel.superview.subviews[11].frame = NSMakeRect(16, 254, 120, 18);
        _resumeLabel.frame = NSMakeRect(140, 254, 380, 18);

        _progressBar.frame = NSMakeRect(16, 230, 508, 16);
        _detailsBtn.frame = NSMakeRect(16, 202, 110, 24);
        _openFolderBtn.frame = NSMakeRect(260, 202, 96, 24);
        _pauseBtn.frame = NSMakeRect(360, 202, 80, 24);
        _cancelBtn.frame = NSMakeRect(444, 202, 80, 24);
    } else {
        _detailsBtn.title = @"Show details >>";
        _detailsContainer.hidden = YES;
        frame.size.height = 260;
        frame.origin.y += 200;
        [window setFrame:frame display:YES animate:YES];

        _tabView.frame = NSMakeRect(10, 10, 540, 240);

        _urlLabel.frame = NSMakeRect(16, 175, 508, 18);
        _statusLabel.superview.subviews[1].frame = NSMakeRect(16, 154, 120, 18);
        _statusLabel.frame = NSMakeRect(140, 154, 380, 18);
        _sizeLabel.superview.subviews[3].frame = NSMakeRect(16, 134, 120, 18);
        _sizeLabel.frame = NSMakeRect(140, 134, 380, 18);
        _downloadedLabel.superview.subviews[5].frame = NSMakeRect(16, 114, 120, 18);
        _downloadedLabel.frame = NSMakeRect(140, 114, 380, 18);
        _speedLabel.superview.subviews[7].frame = NSMakeRect(16, 94, 120, 18);
        _speedLabel.frame = NSMakeRect(140, 94, 380, 18);
        _etaLabel.superview.subviews[9].frame = NSMakeRect(16, 74, 120, 18);
        _etaLabel.frame = NSMakeRect(140, 74, 380, 18);
        _resumeLabel.superview.subviews[11].frame = NSMakeRect(16, 54, 120, 18);
        _resumeLabel.frame = NSMakeRect(140, 54, 380, 18);

        _progressBar.frame = NSMakeRect(16, 32, 508, 16);
        _detailsBtn.frame = NSMakeRect(16, 4, 110, 24);
        _openFolderBtn.frame = NSMakeRect(260, 4, 96, 24);
        _pauseBtn.frame = NSMakeRect(360, 4, 80, 24);
        _cancelBtn.frame = NSMakeRect(444, 4, 80, 24);
    }
}

- (void)startTimer {
    __weak PopoutDownloader* weakSelf = self;
    _timer = [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES block:^(NSTimer * _Nonnull timer) {
        (void)timer;
        [weakSelf updateProgress];
    }];
}

- (void)stopTimer {
    if (_timer) {
        [_timer invalidate];
        _timer = nil;
    }
}

- (void)windowWillClose:(NSNotification *)notification {
    (void)notification;
    [self stopTimer];
}

- (void)dealloc {
    [self stopTimer];
}

- (void)updateProgress {
    if (!_orchestrator) return;
    auto dls = _orchestrator->get_all_downloads();
    const turbobond::DownloadRecord* target = nullptr;
    for (const auto& dl : dls) {
        if (dl.id == _downloadId) {
            target = &dl;
            break;
        }
    }

    turbobond::DownloadRecord liveRecord;
    if (!target) {
        auto task = _orchestrator->get_task(_downloadId);
        if (task) {
            liveRecord = task->get_record();
            target = &liveRecord;
        }
    }

    if (!target) return;

    // Window title updates like IDM (e.g. "94% mult.flv")
    self.window.title = [NSString stringWithFormat:@"%.0f%% %s", target->progress, target->filename.c_str()];
    _urlLabel.stringValue = [NSString stringWithUTF8String:target->source_url.c_str()];

    if (target->status == "downloading") {
        if (target->total_size > 0 && target->downloaded_size >= target->total_size) {
            _statusLabel.stringValue = @"Assembling downloaded pieces...";
            _statusLabel.textColor = [NSColor systemBlueColor];
            _browserDownloadBtn.hidden = YES;
        } else {
            _statusLabel.stringValue = @"Receiving data...";
            _statusLabel.textColor = [NSColor colorWithCalibratedRed:0.0 green:0.35 blue:0.85 alpha:1.0];
            // If download hasn't received any data yet, allow 1-click fallback to browser
            if (target->downloaded_size == 0) {
                _browserDownloadBtn.hidden = NO;
            } else {
                _browserDownloadBtn.hidden = YES;
            }
        }
        _pauseBtn.title = @"Pause";
        _pauseBtn.enabled = YES;
        _cancelBtn.title = @"Cancel";
        _openFolderBtn.hidden = YES;
    } else if (target->status == "completed") {
        _statusLabel.stringValue = @"Complete";
        _statusLabel.textColor = [NSColor systemGreenColor];
        _pauseBtn.title = @"Open File";
        _pauseBtn.enabled = YES;
        _cancelBtn.title = @"Close";
        _openFolderBtn.hidden = NO;
        _browserDownloadBtn.hidden = YES;
    } else if (target->status == "error") {
        if (target->error_message.find("403") != std::string::npos || target->error_message.find("Cloudflare") != std::string::npos) {
            _statusLabel.stringValue = @"Cloudflare / Auth Required (HTTP 403)";
        } else if (!target->error_message.empty()) {
            _statusLabel.stringValue = [NSString stringWithFormat:@"Error: %@", [NSString stringWithUTF8String:target->error_message.c_str()]];
        } else {
            _statusLabel.stringValue = @"Error (Failed / Unreachable)";
        }
        _statusLabel.textColor = [NSColor systemRedColor];
        _pauseBtn.title = @"Retry";
        _pauseBtn.enabled = YES;
        _cancelBtn.title = @"Close";
        _openFolderBtn.hidden = YES;
        _browserDownloadBtn.hidden = NO;
    } else {
        _statusLabel.stringValue = @"Paused";
        _statusLabel.textColor = [NSColor secondaryLabelColor];
        _pauseBtn.title = @"Resume";
        _pauseBtn.enabled = YES;
        _cancelBtn.title = @"Close";
        _openFolderBtn.hidden = YES;
        if (target->downloaded_size == 0) {
            _browserDownloadBtn.hidden = NO;
        } else {
            _browserDownloadBtn.hidden = YES;
        }
    }

    double t_mb = static_cast<double>(target->total_size) / (1024.0 * 1024.0);
    _sizeLabel.stringValue = [NSString stringWithFormat:@"%.3f MB", t_mb];

    double d_mb = static_cast<double>(target->downloaded_size) / (1024.0 * 1024.0);
    _downloadedLabel.stringValue = [NSString stringWithFormat:@"%.3f MB ( %.2f %% )", d_mb, target->progress];

    double speed_mb = static_cast<double>(target->speed_bps) / (1024.0 * 1024.0);
    if (speed_mb >= 1.0) {
        _speedLabel.stringValue = [NSString stringWithFormat:@"%.3f MB/sec", speed_mb];
    } else {
        double speed_kb = static_cast<double>(target->speed_bps) / 1024.0;
        _speedLabel.stringValue = [NSString stringWithFormat:@"%.1f KB/sec", speed_kb];
    }

    _etaLabel.stringValue = [NSString stringWithUTF8String:target->eta.c_str()];

    _progressBar.progress = target->progress;
    _progressBar.text = [NSString stringWithFormat:@"%.1f%%", target->progress];
    [_progressBar setNeedsDisplay:YES];

    // Connection segments
    _currentSegments = _orchestrator->get_task_segments(_downloadId);
    _connBar.segments = _currentSegments;
    [_connBar setNeedsDisplay:YES];
    [_streamsTable reloadData];
}

- (void)onBrowserDownloadClicked {
    if (!_orchestrator) return;
    auto dls = _orchestrator->get_all_downloads();
    std::string source_url;
    for (const auto& dl : dls) {
        if (dl.id == _downloadId) {
            source_url = dl.source_url;
            break;
        }
    }
    if (source_url.empty() && _urlLabel && _urlLabel.stringValue.length > 0) {
        source_url = std::string([_urlLabel.stringValue UTF8String]);
    }
    if (source_url.empty()) return;

    // 1. Add URL to bypassed list in orchestrator
    _orchestrator->add_bypassed_url(source_url);
    std::string clean = source_url.substr(0, source_url.find_first_of("?#"));
    if (!clean.empty() && clean != source_url) {
        _orchestrator->add_bypassed_url(clean);
    }

    // 2. Open the download in default browser
    NSString* urlStr = [NSString stringWithUTF8String:source_url.c_str()];
    [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:urlStr]];

    // 3. Remove failed UDM task
    _orchestrator->delete_download(_downloadId, false);

    // 4. Invalidate timer and close window
    if (_timer) {
        [_timer invalidate];
        _timer = nil;
    }
    [self close];
}

- (void)onOpenFolderClicked {
    if (!_orchestrator) return;
    auto dls = _orchestrator->get_all_downloads();
    for (const auto& dl : dls) {
        if (dl.id == _downloadId) {
            std::string full_path = dl.destination_dir + "/" + dl.filename;
            NSString* p = [NSString stringWithUTF8String:full_path.c_str()];
            if ([[NSFileManager defaultManager] fileExistsAtPath:p]) {
                [[NSWorkspace sharedWorkspace] selectFile:p inFileViewerRootedAtPath:@""];
            } else {
                NSString* dir = [NSString stringWithUTF8String:dl.destination_dir.c_str()];
                [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:dir isDirectory:YES]];
            }
            break;
        }
    }
}

- (void)onPauseClicked {
    if (!_orchestrator) return;
    if ([_pauseBtn.title isEqualToString:@"Pause"]) {
        _orchestrator->pause_download(_downloadId);
    } else if ([_pauseBtn.title isEqualToString:@"Resume"]) {
        _orchestrator->resume_download(_downloadId);
    } else if ([_pauseBtn.title isEqualToString:@"Open File"]) {
        auto dls = _orchestrator->get_all_downloads();
        for (const auto& dl : dls) {
            if (dl.id == _downloadId) {
                NSString* p = [NSString stringWithUTF8String:(dl.destination_dir + "/" + dl.filename).c_str()];
                [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:p]];
                break;
            }
        }
    }
    [self updateProgress];
}

- (void)onCancelClicked {
    if ([_cancelBtn.title isEqualToString:@"Close"]) {
        if (_timer) {
            [_timer invalidate];
            _timer = nil;
        }
        [self close];
        return;
    }

    // If Cancel was clicked after download already started:
    // Pause download, show Resume button, and switch Cancel to Close
    if (_orchestrator) {
        _orchestrator->pause_download(_downloadId);
    }
    _cancelBtn.title = @"Close";
    [self updateProgress];
}

// MARK: - NSTableViewDataSource & Delegate for Connection Streams
- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    (void)tableView;
    return _currentSegments.size();
}

- (NSView *)tableView:(NSTableView *)tableView viewForTableColumn:(NSTableColumn *)tableColumn row:(NSInteger)row {
    if (row < 0 || row >= static_cast<NSInteger>(_currentSegments.size())) return nil;
    const auto& seg = _currentSegments[row];

    NSString* identifier = tableColumn.identifier;
    NSTableCellView* cell = [tableView makeViewWithIdentifier:identifier owner:self];
    if (!cell) {
        cell = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0, 0, tableColumn.width, 18)];
        cell.identifier = identifier;

        NSTextField* tf = [[NSTextField alloc] initWithFrame:NSMakeRect(2, 1, tableColumn.width - 4, 16)];
        tf.editable = NO;
        tf.bezeled = NO;
        tf.drawsBackground = NO;
        tf.font = [NSFont monospacedSystemFontOfSize:10 weight:NSFontWeightRegular];
        cell.textField = tf;
        [cell addSubview:tf];
    }

    if ([identifier isEqualToString:@"col_num"]) {
        cell.textField.stringValue = [NSString stringWithFormat:@"%d", seg.id];
        cell.textField.alignment = NSTextAlignmentCenter;
    } else if ([identifier isEqualToString:@"col_bytes"]) {
        double kb = static_cast<double>(seg.downloaded_bytes) / 1024.0;
        cell.textField.stringValue = [NSString stringWithFormat:@"%.0f KB", kb];
        cell.textField.alignment = NSTextAlignmentRight;
    } else if ([identifier isEqualToString:@"col_info"]) {
        if (seg.status == "done") {
            cell.textField.stringValue = @"Complete";
            cell.textField.textColor = [NSColor systemGreenColor];
        } else if (seg.status == "downloading") {
            cell.textField.stringValue = [NSString stringWithFormat:@"Receiving data... (%s)", seg.bound_interface.c_str()];
            cell.textField.textColor = [NSColor colorWithCalibratedRed:0.0 green:0.35 blue:0.85 alpha:1.0];
        } else {
            cell.textField.stringValue = @"Send GET...";
            cell.textField.textColor = [NSColor secondaryLabelColor];
        }
        cell.textField.alignment = NSTextAlignmentLeft;
    }

    return cell;
}

@end
