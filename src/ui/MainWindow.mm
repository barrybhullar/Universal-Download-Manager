#import "MainWindow.h"
#import "PopoutDownloader.h"
#import "PreferencesWindow.h"
#import <QuartzCore/QuartzCore.h>
#include <vector>
#include <fstream>
#include <string>
#include <unordered_set>
#include <iostream>
#include <curl/curl.h>
#include <thread>
#include "../core/Updater.hpp"

// Tactile animated toolbar button with smooth hover highlight & spring press-down
@interface UDMToolbarButton : NSButton
@property (nonatomic, weak) NSView* hostContainer;
@end

@implementation UDMToolbarButton

- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    for (NSTrackingArea* ta in [self.trackingAreas copy]) {
        [self removeTrackingArea:ta];
    }
    NSTrackingArea* ta = [[NSTrackingArea alloc]
        initWithRect:self.bounds
             options:(NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways)
               owner:self
            userInfo:nil];
    [self addTrackingArea:ta];
}

- (void)mouseEntered:(NSEvent *)event {
    (void)event;
    NSView* target = _hostContainer ?: self;
    target.wantsLayer = YES;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
        ctx.duration = 0.14;
        target.layer.backgroundColor = [[NSColor colorWithWhite:0.55 alpha:0.16] CGColor];
    }];
}

- (void)mouseExited:(NSEvent *)event {
    (void)event;
    NSView* target = _hostContainer ?: self;
    target.wantsLayer = YES;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
        ctx.duration = 0.18;
        target.layer.backgroundColor = [[NSColor clearColor] CGColor];
    }];
}

- (void)animateScale:(CGFloat)scale duration:(CFTimeInterval)dur {
    NSView* target = _hostContainer ?: self;
    target.wantsLayer = YES;
    CALayer* layer = target.layer;
    CGFloat cx = NSWidth(target.bounds) * 0.5;
    CGFloat cy = NSHeight(target.bounds) * 0.5;
    CATransform3D t = CATransform3DIdentity;
    t = CATransform3DTranslate(t, cx, cy, 0);
    t = CATransform3DScale(t, scale, scale, 1.0);
    t = CATransform3DTranslate(t, -cx, -cy, 0);

    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
        ctx.duration = dur;
        ctx.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        layer.transform = t;
    }];
}

- (void)mouseDown:(NSEvent *)event {
    NSView* target = _hostContainer ?: self;
    target.wantsLayer = YES;
    target.layer.backgroundColor = [[NSColor colorWithWhite:0.55 alpha:0.28] CGColor];
    [self animateScale:0.90 duration:0.08];
    [super mouseDown:event];
    [self animateScale:1.0 duration:0.18];
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext* ctx) {
        ctx.duration = 0.18;
        target.layer.backgroundColor = [[NSColor clearColor] CGColor];
    }];
}

@end

// Custom IDM Mini Progress Bar for Table Cell
@interface IDMTableCellProgressBar : NSControl
@property (nonatomic, assign) double progress;
@property (nonatomic, copy) NSString* statusText;
@end

@implementation IDMTableCellProgressBar

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    NSRect bounds = self.bounds;

    NSBezierPath* bg = [NSBezierPath bezierPathWithRoundedRect:bounds xRadius:3 yRadius:3];
    [[NSColor quaternaryLabelColor] setFill];
    [bg fill];

    if (_progress > 0.0) {
        CGFloat fillW = bounds.size.width * (_progress / 100.0);
        if (fillW > bounds.size.width) fillW = bounds.size.width;
        NSRect fillRect = NSMakeRect(0, 0, fillW, bounds.size.height);
        NSBezierPath* fill = [NSBezierPath bezierPathWithRoundedRect:fillRect xRadius:3 yRadius:3];

        NSGradient* grad = [[NSGradient alloc] initWithStartingColor:[NSColor colorWithCalibratedRed:0.18 green:0.80 blue:0.40 alpha:1.0]
                                                          endingColor:[NSColor colorWithCalibratedRed:0.12 green:0.65 blue:0.30 alpha:1.0]];
        [grad drawInBezierPath:fill angle:90];
    }

    [[NSColor tertiaryLabelColor] setStroke];
    bg.lineWidth = 0.8;
    [bg stroke];

    NSString* txt = _statusText ? _statusText : [NSString stringWithFormat:@"%.1f%%", _progress];
    NSDictionary* attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:10 weight:NSFontWeightBold],
        NSForegroundColorAttributeName: [NSColor whiteColor]
    };
    NSSize textSize = [txt sizeWithAttributes:attrs];
    NSPoint p = NSMakePoint((bounds.size.width - textSize.width) / 2.0, (bounds.size.height - textSize.height) / 2.0);
    [txt drawAtPoint:p withAttributes:attrs];
}

@end

// Bottom Status Bar with IDM 4-panel look
@interface IDMStatusBarView : NSView
@property (nonatomic, copy) NSString* pane1Text;
@property (nonatomic, copy) NSString* pane2Text;
@property (nonatomic, copy) NSString* pane3Text;
@property (nonatomic, copy) NSString* pane4Text;
@end

@implementation IDMStatusBarView

- (void)drawRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    NSRect bounds = self.bounds;

    [NSColor.windowBackgroundColor setFill];
    NSRectFill(bounds);

    [NSColor.separatorColor setStroke];
    [NSBezierPath strokeLineFromPoint:NSMakePoint(0, bounds.size.height - 0.5) toPoint:NSMakePoint(bounds.size.width, bounds.size.height - 0.5)];

    CGFloat w1 = 140.0;
    CGFloat w2 = 150.0;
    CGFloat w3 = 180.0;

    NSDictionary* attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:11 weight:NSFontWeightMedium],
        NSForegroundColorAttributeName: [NSColor labelColor]
    };

    NSDictionary* greenAttrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:11 weight:NSFontWeightBold],
        NSForegroundColorAttributeName: [NSColor systemGreenColor]
    };

    CGFloat curX = 14.0;
    [_pane1Text drawAtPoint:NSMakePoint(curX, 5) withAttributes:attrs];
    curX += w1;
    [NSColor.separatorColor setStroke];
    [NSBezierPath strokeLineFromPoint:NSMakePoint(curX - 8, 3) toPoint:NSMakePoint(curX - 8, bounds.size.height - 3)];

    [_pane2Text drawAtPoint:NSMakePoint(curX, 5) withAttributes:attrs];
    curX += w2;
    [NSBezierPath strokeLineFromPoint:NSMakePoint(curX - 8, 3) toPoint:NSMakePoint(curX - 8, bounds.size.height - 3)];

    [_pane3Text drawAtPoint:NSMakePoint(curX, 5) withAttributes:greenAttrs];
    curX += w3;
    [NSBezierPath strokeLineFromPoint:NSMakePoint(curX - 8, 3) toPoint:NSMakePoint(curX - 8, bounds.size.height - 3)];

    [_pane4Text drawAtPoint:NSMakePoint(curX, 5) withAttributes:attrs];
}

@end

// Tree Item for Collapsible Categories (Exact IDM Screenshot 2)
@interface CategoryTreeItem : NSObject
@property (nonatomic, copy) NSString* name;
@property (nonatomic, assign) int filterId;
@property (nonatomic, assign) BOOL isParent;
@property (nonatomic, assign) BOOL isExpanded;
@property (nonatomic, assign) int level;
@property (nonatomic, strong) NSMutableArray<CategoryTreeItem*>* children;
@end

@implementation CategoryTreeItem
- (instancetype)init {
    self = [super init];
    if (self) {
        _children = [NSMutableArray array];
        _isExpanded = YES;
    }
    return self;
}
@end

// Modern Polished Sidebar Row View with Rounded Highlight Pill
@interface SidebarRowView : NSTableRowView
@end

@implementation SidebarRowView
- (void)drawSelectionInRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    if (self.selectionHighlightStyle != NSTableViewSelectionHighlightStyleNone) {
        NSRect bounds = NSInsetRect(self.bounds, 5, 2);
        NSBezierPath* path = [NSBezierPath bezierPathWithRoundedRect:bounds xRadius:6 yRadius:6];
        NSColor* selColor;
        if (@available(macOS 10.14, *)) {
            selColor = [NSColor controlAccentColor];
        } else {
            selColor = [NSColor colorWithRed:0.08 green:0.52 blue:0.96 alpha:1.0];
        }
        [selColor setFill];
        [path fill];
    }
}

- (void)drawBackgroundInRect:(NSRect)dirtyRect {
    (void)dirtyRect;
}
@end

// Modern Polished Sidebar Cell View with dynamic contrast styling
@interface SidebarCellView : NSTableCellView
@property (nonatomic, strong) NSButton* chevronBtn;
@property (nonatomic, strong) NSImageView* catIconView;
@property (nonatomic, strong) NSTextField* titleLabel;
@property (nonatomic, strong) NSTextField* badgeLabel;
@property (nonatomic, strong) NSColor* baseIconColor;
@end

@implementation SidebarCellView
- (void)setBackgroundStyle:(NSBackgroundStyle)backgroundStyle {
    [super setBackgroundStyle:backgroundStyle];
    BOOL isSel = (backgroundStyle == NSBackgroundStyleEmphasized);
    if (isSel) {
        self.titleLabel.textColor = [NSColor whiteColor];
        self.titleLabel.font = [NSFont systemFontOfSize:11.5 weight:NSFontWeightSemibold];
        self.badgeLabel.textColor = [NSColor whiteColor];
        self.badgeLabel.backgroundColor = [NSColor colorWithWhite:1.0 alpha:0.25];
        if (@available(macOS 11.0, *)) {
            self.catIconView.contentTintColor = [NSColor whiteColor];
            self.chevronBtn.contentTintColor = [NSColor whiteColor];
        }
    } else {
        self.titleLabel.textColor = [NSColor labelColor];
        self.titleLabel.font = [NSFont systemFontOfSize:11.5 weight:NSFontWeightMedium];
        self.badgeLabel.textColor = [NSColor secondaryLabelColor];
        self.badgeLabel.backgroundColor = [NSColor colorWithCalibratedWhite:0.5 alpha:0.15];
        if (@available(macOS 11.0, *)) {
            self.catIconView.contentTintColor = self.baseIconColor;
            self.chevronBtn.contentTintColor = [NSColor secondaryLabelColor];
        }
    }
}
@end

@interface IDMDownloadsTableView : NSTableView
@property (nonatomic, weak) id actionTarget;
@end

@implementation IDMDownloadsTableView
- (BOOL)acceptsFirstResponder {
    return YES;
}

- (void)keyDown:(NSEvent *)event {
    NSString *chars = [event charactersIgnoringModifiers];
    NSEventModifierFlags flags = [event modifierFlags] & NSEventModifierFlagDeviceIndependentFlagsMask;
    
    // Cmd+A -> Select All
    if (flags == NSEventModifierFlagCommand && [chars isEqualToString:@"a"]) {
        [self selectAll:nil];
        return;
    }
    
    // Backspace / Delete key -> Trigger Delete
    if (chars.length > 0) {
        unichar ch = [chars characterAtIndex:0];
        if (ch == NSDeleteCharacter || ch == NSDeleteFunctionKey) {
            if ([self.actionTarget respondsToSelector:@selector(onDeleteClicked)]) {
                #pragma clang diagnostic push
                #pragma clang diagnostic ignored "-Warc-performSelector-leaks"
                [self.actionTarget performSelector:@selector(onDeleteClicked)];
                #pragma clang diagnostic pop
                return;
            }
        }
    }

    [super keyDown:event];
}
@end

@implementation MainWindowController {
    std::shared_ptr<turbobond::Orchestrator> _orchestrator;
    std::vector<turbobond::DownloadRecord> _allDownloads;
    std::vector<turbobond::DownloadRecord> _displayedDownloads;

    int _selectedFilter;
    NSString* _searchQuery;

    NSSplitView* _splitView;
    NSView* _sidebarContainer;
    NSTableView* _sidebarTableView;
    IDMDownloadsTableView* _tableView;
    IDMStatusBarView* _statusBar;
    NSTimer* _pollTimer;

    NSStatusItem* _statusItem;
    NSMenuItem* _statusMenuInfoItem;
    NSImageView* _updateImgView;

    PopoutDownloader* _activePopout;
    NSMutableDictionary<NSString*, PopoutDownloader*>* _popoutWindows;
    DownloadConfirmationDialog* _activeConfirmation;
    NSMutableDictionary<NSString*, DownloadConfirmationDialog*>* _activeConfirmations;
    PreferencesWindow* _prefsWindow;
    NSWindow* _schedulerWindow;
    NSWindow* _grabberWindow;

    NSMutableArray<CategoryTreeItem*>* _rootItems;
    NSMutableArray<CategoryTreeItem*>* _visibleTreeItems;
    std::unordered_set<std::string> _seenDownloadIds;
    std::unordered_map<std::string, std::string> _lastKnownStatuses;
    bool _isFirstRefresh;
    BOOL _isUpdatingSelection;

    // Auto-Start & Torrent controls
    NSImageView* _autoStartImgView;
    NSTextField* _autoStartLbl;
    NSMenuItem* _autoStartMenuItem;

    // Scheduler controls
    BOOL _schedulerActive;
    NSString* _schedulerStartTime;
    NSString* _schedulerStopTime;
    NSTimer* _schedulerTimer;
    NSButton* _schedStartChk;
    NSTextField* _schedStartTimeField;
    NSButton* _schedStopChk;
    NSTextField* _schedStopTimeField;

    // Grabber controls
    NSTextField* _grabberUrlField;
    NSButton* _grabberVideoChk;
    NSButton* _grabberAudioChk;
    NSButton* _grabberDocsChk;
    NSWindow* _grabberResultsWindow;
    NSMutableArray<NSMutableDictionary*>* _grabberDiscoveredItems;
    NSTableView* _grabberTableView;
}

- (instancetype)initWithOrchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator {
    NSRect frame = NSMakeRect(100, 100, 1260, 680);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | 
                              NSWindowStyleMaskClosable | 
                              NSWindowStyleMaskMiniaturizable | 
                              NSWindowStyleMaskResizable;

    NSWindow* window = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:style
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    window.title = [NSString stringWithFormat:@"Universal Download Manager (UDM) — v%s", turbobond::Updater::kCurrentVersion];
    window.minSize = NSMakeSize(1020, 560);
    window.releasedWhenClosed = NO;
    window.delegate = self;
    [window registerForDraggedTypes:@[NSPasteboardTypeFileURL, NSPasteboardTypeString]];

    self = [super initWithWindow:window];
    if (self) {
        _orchestrator = orchestrator;
        _selectedFilter = 0;
        _searchQuery = @"";
        _isFirstRefresh = true;

        [self setupTreeData];
        [self setupUI];
        [self setupMenus];
        [self setupStatusBarItem];
        [self refreshDownloads];
        [self startPolling];
        [self registerCallbacks];
    }
    return self;
}

- (void)registerCallbacks {
    std::cout << "[UDM GUI] registerCallbacks initialized" << std::endl;
    __weak MainWindowController* weakSelf = self;
    if (_orchestrator) {
        _orchestrator->register_new_download_request_callback([weakSelf](std::string id, std::string url, std::string fn, std::string dir) {
            std::cout << "[UDM GUI] New download callback received: " << fn << " (URL: " << url << ")" << std::endl;
            NSString* safeId = [NSString stringWithUTF8String:id.c_str()];
            if (!safeId) safeId = @"";
            NSString* safeUrl = [NSString stringWithUTF8String:url.c_str()];
            if (!safeUrl) safeUrl = @"";
            NSString* safeFn = [NSString stringWithUTF8String:fn.c_str()];
            if (!safeFn) safeFn = @"";
            NSString* safeDir = [NSString stringWithUTF8String:dir.c_str()];
            if (!safeDir) safeDir = @"";
            dispatch_async(dispatch_get_main_queue(), ^{
                [NSApp unhide:nil];
                [NSApp activateIgnoringOtherApps:YES];
                MainWindowController* strongSelf = weakSelf;
                if (strongSelf) {
                    [strongSelf showConfirmationForDownloadId:safeId url:safeUrl filename:safeFn destDir:safeDir];
                } else {
                    std::cerr << "[UDM GUI ERROR] strongSelf is nil in callback" << std::endl;
                }
            });
        });

        _orchestrator->register_duplicate_download_callback([weakSelf](std::string /*id*/, turbobond::DownloadRecord record, std::string reason) {
            dispatch_async(dispatch_get_main_queue(), ^{
                [NSApp unhide:nil];
                [NSApp activateIgnoringOtherApps:YES];
                MainWindowController* strongSelf = weakSelf;
                if (strongSelf) {
                    [strongSelf handleDuplicateDownload:record reason:reason];
                }
            });
        });
    }
}

- (BOOL)windowShouldClose:(NSWindow *)sender {
    if (sender == self.window) {
        [self.window orderOut:nil];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        return NO;
    }
    return YES;
}

- (void)hideMainWindow {
    [self.window orderOut:nil];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
}

- (void)showMainWindow {
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp unhide:nil];
    [self.window makeKeyAndOrderFront:nil];
    [self.window orderFrontRegardless];
    [NSApp activateIgnoringOtherApps:YES];
}

static NSImage* createUDMMenuBarIcon() {
    NSSize size = NSMakeSize(18, 18);
    NSImage* img = [NSImage imageWithSize:size flipped:NO drawingHandler:^BOOL(NSRect dstRect) {
        (void)dstRect;
        [[NSColor blackColor] setStroke];
        [[NSColor blackColor] setFill];

        // Outer "U" cradle
        NSBezierPath* uPath = [NSBezierPath bezierPath];
        [uPath setLineWidth:2.0];
        [uPath setLineCapStyle:NSLineCapStyleRound];
        [uPath setLineJoinStyle:NSLineJoinStyleRound];
        [uPath moveToPoint:NSMakePoint(3.0, 14.5)];
        [uPath lineToPoint:NSMakePoint(3.0, 6.5)];
        [uPath appendBezierPathWithArcWithCenter:NSMakePoint(9.0, 6.5)
                                          radius:6.0
                                      startAngle:180.0
                                        endAngle:360.0
                                       clockwise:NO];
        [uPath lineToPoint:NSMakePoint(15.0, 14.5)];
        [uPath stroke];

        // Download arrow centered inside/under the "U"
        NSBezierPath* shaft = [NSBezierPath bezierPath];
        [shaft setLineWidth:2.0];
        [shaft setLineCapStyle:NSLineCapStyleRound];
        [shaft moveToPoint:NSMakePoint(9.0, 15.0)];
        [shaft lineToPoint:NSMakePoint(9.0, 7.5)];
        [shaft stroke];

        NSBezierPath* head = [NSBezierPath bezierPath];
        [head setLineWidth:2.0];
        [head setLineCapStyle:NSLineCapStyleRound];
        [head setLineJoinStyle:NSLineJoinStyleRound];
        [head moveToPoint:NSMakePoint(6.2, 10.0)];
        [head lineToPoint:NSMakePoint(9.0, 6.8)];
        [head lineToPoint:NSMakePoint(11.8, 10.0)];
        [head stroke];

        return YES;
    }];
    [img setTemplate:YES];
    return img;
}

- (void)setupStatusBarItem {
    _statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    
    NSImage* icon = createUDMMenuBarIcon();
    _statusItem.button.image = icon;
    _statusItem.button.imagePosition = NSImageOnly;
    _statusItem.button.title = @"";
    _statusItem.button.toolTip = [NSString stringWithFormat:@"Universal Download Manager (UDM) v%s", turbobond::Updater::kCurrentVersion];

    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"UDM"];

    NSMenuItem* header = [[NSMenuItem alloc] initWithTitle:[NSString stringWithFormat:@"Universal Download Manager (v%s)", turbobond::Updater::kCurrentVersion] action:nil keyEquivalent:@""];
    [header setEnabled:NO];
    [menu addItem:header];

    _statusMenuInfoItem = [[NSMenuItem alloc] initWithTitle:@"Status: Idle (No active downloads)" action:nil keyEquivalent:@""];
    [_statusMenuInfoItem setEnabled:NO];
    [menu addItem:_statusMenuInfoItem];

    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem* showItem = [[NSMenuItem alloc] initWithTitle:@"Show Main Window" action:@selector(showMainWindow) keyEquivalent:@""];
    [showItem setTarget:self];
    [menu addItem:showItem];

    NSMenuItem* hideItem = [[NSMenuItem alloc] initWithTitle:@"Hide Main Window (Run in Background)" action:@selector(hideMainWindow) keyEquivalent:@""];
    [hideItem setTarget:self];
    [menu addItem:hideItem];

    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem* addItem = [[NSMenuItem alloc] initWithTitle:@"Add Download URL..." action:@selector(onAddDownloadClicked) keyEquivalent:@"n"];
    [addItem setTarget:self];
    [menu addItem:addItem];

    NSMenuItem* addTorrentItem = [[NSMenuItem alloc] initWithTitle:@"Open .torrent File..." action:@selector(onOpenTorrentClicked) keyEquivalent:@"o"];
    [addTorrentItem setTarget:self];
    [menu addItem:addTorrentItem];

    _autoStartMenuItem = [[NSMenuItem alloc] initWithTitle:@"Auto-Start Downloads (Silent Mode)" action:@selector(onToggleAutoStartClicked) keyEquivalent:@""];
    [_autoStartMenuItem setTarget:self];
    turbobond::AppSettings curS = _orchestrator ? _orchestrator->get_settings() : turbobond::AppSettings{};
    _autoStartMenuItem.state = curS.auto_start_downloads ? NSControlStateValueOn : NSControlStateValueOff;
    [menu addItem:_autoStartMenuItem];

    NSMenuItem* openFolderItem = [[NSMenuItem alloc] initWithTitle:@"Open Downloads Folder" action:@selector(onOpenDownloadsFolderClicked) keyEquivalent:@"o"];
    [openFolderItem setTarget:self];
    [menu addItem:openFolderItem];

    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem* pauseAllItem = [[NSMenuItem alloc] initWithTitle:@"Pause All Downloads" action:@selector(onPauseAllClicked) keyEquivalent:@""];
    [pauseAllItem setTarget:self];
    [menu addItem:pauseAllItem];

    NSMenuItem* resumeAllItem = [[NSMenuItem alloc] initWithTitle:@"Resume All Downloads" action:@selector(onResumeAllClicked) keyEquivalent:@""];
    [resumeAllItem setTarget:self];
    [menu addItem:resumeAllItem];

    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem* prefItem = [[NSMenuItem alloc] initWithTitle:@"Preferences..." action:@selector(onPreferencesClicked) keyEquivalent:@","];
    [prefItem setTarget:self];
    [menu addItem:prefItem];

    NSMenuItem* extItem = [[NSMenuItem alloc] initWithTitle:@"Download Browser Extension..." action:@selector(onDownloadExtensionClicked) keyEquivalent:@""];
    [extItem setTarget:self];
    [menu addItem:extItem];

    NSMenuItem* updateItem = [[NSMenuItem alloc] initWithTitle:@"Check for Updates..." action:@selector(onCheckForUpdatesClicked) keyEquivalent:@""];
    [updateItem setTarget:self];
    [menu addItem:updateItem];

    [menu addItem:[NSMenuItem separatorItem]];

    NSMenuItem* quitItem = [[NSMenuItem alloc] initWithTitle:@"Quit Universal Download Manager" action:@selector(onQuitAppClicked) keyEquivalent:@"q"];
    [quitItem setTarget:self];
    [menu addItem:quitItem];

    _statusItem.menu = menu;

    // Silent background update check 5s after startup (UDM + yt-dlp/ffmpeg)
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        [self checkForUpdatesSilent:YES];
        std::thread([]() {
            std::string summary;
            turbobond::Updater::update_streaming_tools(false, summary);
        }).detach();
    });
}

- (void)onDownloadExtensionClicked {
    NSString* homeDir = NSHomeDirectory();
    NSString* extractDir = [homeDir stringByAppendingPathComponent:@"Downloads/UDM Downloads/Extension"];

    NSAlert* confirm = [[NSAlert alloc] init];
    confirm.messageText = @"Download Browser Extension";
    confirm.informativeText = [NSString stringWithFormat:
        @"UDM will download the latest browser extension (Chrome, Brave, Edge, Firefox) and extract it to:\n\n%@",
        extractDir];
    [confirm addButtonWithTitle:@"Download"];
    [confirm addButtonWithTitle:@"Cancel"];
    [NSApp activateIgnoringOtherApps:YES];
    if ([confirm runModal] != NSAlertFirstButtonReturn) {
        return;
    }

    std::thread([extractDir]() {
        [[NSFileManager defaultManager] createDirectoryAtPath:extractDir
                                  withIntermediateDirectories:YES
                                                   attributes:nil
                                                        error:nil];
        NSString* zipPath = [extractDir stringByAppendingPathComponent:@"udm-extension.zip"];

        const char* extUrl = "https://github.com/barrybhullar/Universal-Download-Manager/releases/latest/download/udm-extension.zip";
        std::ofstream ofs([zipPath UTF8String], std::ios::binary | std::ios::trunc);
        bool ok = false;
        std::string errMsg = "Failed to open destination file.";

        if (ofs.is_open()) {
            CURL* curl = curl_easy_init();
            if (curl) {
                auto writeCb = +[](void* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
                    auto* fp = static_cast<std::ofstream*>(userdata);
                    size_t bytes = size * nmemb;
                    fp->write(static_cast<const char*>(ptr), static_cast<std::streamsize>(bytes));
                    return fp->good() ? bytes : 0;
                };
                curl_easy_setopt(curl, CURLOPT_URL, extUrl);
                curl_easy_setopt(curl, CURLOPT_USERAGENT, "UDM-Updater/2.2.1");
                curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);
                curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCb);
                curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ofs);
                CURLcode res = curl_easy_perform(curl);
                long httpCode = 0;
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
                if (res == CURLE_OK && httpCode >= 200 && httpCode < 300) {
                    ok = true;
                } else {
                    errMsg = (res != CURLE_OK) ? curl_easy_strerror(res) : ("HTTP status " + std::to_string(httpCode));
                }
                curl_easy_cleanup(curl);
            }
            ofs.close();
        }

        if (ok) {
            NSTask* unzipTask = [[NSTask alloc] init];
            unzipTask.launchPath = @"/usr/bin/unzip";
            unzipTask.arguments = @[@"-oq", zipPath, @"-d", extractDir];
            @try {
                [unzipTask launch];
                [unzipTask waitUntilExit];
            } @catch (...) {}
        }

        dispatch_async(dispatch_get_main_queue(), ^{
            [NSApp activateIgnoringOtherApps:YES];
            if (!ok) {
                NSAlert* fail = [[NSAlert alloc] init];
                fail.messageText = @"Extension Download Failed";
                fail.informativeText = [NSString stringWithUTF8String:errMsg.c_str()];
                [fail runModal];
                return;
            }
            NSURL* dirUrl = [NSURL fileURLWithPath:extractDir];
            [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[dirUrl]];

            NSAlert* done = [[NSAlert alloc] init];
            done.messageText = @"Browser Extension Ready";
            done.informativeText = [NSString stringWithFormat:
                @"Saved to:\n%@\n\n"
                @"• Chrome / Brave / Edge: Open extensions page, enable Developer mode, click Load unpacked, and select Extension.\n"
                @"• Firefox: Open about:debugging#/runtime/this-firefox → Load Temporary Add-on → select manifest.json.",
                extractDir];
            [done runModal];
        });
    }).detach();
}

static NSImage* makeMenuIcon(NSString* symbolName, NSColor* tint) {
    if (@available(macOS 11.0, *)) {
        NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration configurationWithPointSize:14 weight:NSFontWeightMedium];
        NSImage* sym = [[NSImage imageWithSystemSymbolName:symbolName accessibilityDescription:nil] imageWithSymbolConfiguration:cfg];
        if (!sym) return nil;
        NSImage* rendered = [NSImage imageWithSize:NSMakeSize(16, 16) flipped:NO drawingHandler:^BOOL(NSRect dstRect) {
            [sym drawInRect:dstRect fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1.0];
            if (tint) {
                [tint set];
                NSRectFillUsingOperation(dstRect, NSCompositingOperationSourceAtop);
            }
            return YES;
        }];
        [rendered setTemplate:(tint == nil)];
        return rendered;
    }
    return nil;
}

- (void)onStopMenuClicked:(id)sender {
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Stop"];
    NSMenuItem* stopSel = [[NSMenuItem alloc] initWithTitle:@"Stop Selected" action:@selector(onPauseSelectedClicked) keyEquivalent:@""];
    [stopSel setTarget:self];
    stopSel.image = makeMenuIcon(@"stop.circle.fill", [NSColor colorWithRed:0.95 green:0.35 blue:0.10 alpha:1.0]);
    [menu addItem:stopSel];

    NSMenuItem* stopAll = [[NSMenuItem alloc] initWithTitle:@"Stop All Downloads" action:@selector(onPauseAllClicked) keyEquivalent:@""];
    [stopAll setTarget:self];
    stopAll.image = makeMenuIcon(@"hand.raised.fill", [NSColor colorWithRed:0.88 green:0.18 blue:0.18 alpha:1.0]);
    [menu addItem:stopAll];

    NSView* view = [sender isKindOfClass:[NSView class]] ? (NSView*)sender : self.window.contentView;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, -4) inView:view];
}

- (void)onDeleteMenuClicked:(id)sender {
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Delete"];
    NSMenuItem* delSel = [[NSMenuItem alloc] initWithTitle:@"Delete Selected" action:@selector(onDeleteClicked) keyEquivalent:@""];
    [delSel setTarget:self];
    delSel.image = makeMenuIcon(@"trash.fill", [NSColor colorWithRed:0.45 green:0.55 blue:0.65 alpha:1.0]);
    [menu addItem:delSel];

    NSMenuItem* delComp = [[NSMenuItem alloc] initWithTitle:@"Delete All Completed" action:@selector(onDeleteCompletedClicked) keyEquivalent:@""];
    [delComp setTarget:self];
    delComp.image = makeMenuIcon(@"xmark.bin.fill", [NSColor colorWithRed:0.88 green:0.22 blue:0.42 alpha:1.0]);
    [menu addItem:delComp];

    NSView* view = [sender isKindOfClass:[NSView class]] ? (NSView*)sender : self.window.contentView;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, -4) inView:view];
}

- (void)onQueueMenuClicked:(id)sender {
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Queue"];
    NSMenuItem* startQ = [[NSMenuItem alloc] initWithTitle:@"Start Queue" action:@selector(onStartQueueClicked) keyEquivalent:@""];
    [startQ setTarget:self];
    startQ.image = makeMenuIcon(@"play.circle.fill", [NSColor colorWithRed:0.12 green:0.56 blue:0.88 alpha:1.0]);
    [menu addItem:startQ];

    NSMenuItem* stopQ = [[NSMenuItem alloc] initWithTitle:@"Stop Queue" action:@selector(onStopQueueClicked) keyEquivalent:@""];
    [stopQ setTarget:self];
    stopQ.image = makeMenuIcon(@"stop.circle.fill", [NSColor colorWithRed:0.85 green:0.15 blue:0.38 alpha:1.0]);
    [menu addItem:stopQ];

    NSView* view = [sender isKindOfClass:[NSView class]] ? (NSView*)sender : self.window.contentView;
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, -4) inView:view];
}

- (void)onCheckForUpdatesClicked {
    [self checkForUpdatesSilent:NO];
}

- (void)startUpdateSpin {
    if (!_updateImgView) return;
    _updateImgView.wantsLayer = YES;
    CALayer* layer = _updateImgView.layer;
    if ([layer animationForKey:@"udmSpin"]) return;
    NSRect f = _updateImgView.frame;
    layer.anchorPoint = CGPointMake(0.5, 0.5);
    layer.position = CGPointMake(NSMidX(f), NSMidY(f));
    CABasicAnimation* spin = [CABasicAnimation animationWithKeyPath:@"transform.rotation.z"];
    spin.fromValue = @0;
    spin.toValue = @(-2.0 * M_PI);
    spin.duration = 1.0;
    spin.repeatCount = HUGE_VALF;
    [layer addAnimation:spin forKey:@"udmSpin"];
}

- (void)stopUpdateSpin {
    if (!_updateImgView) return;
    [_updateImgView.layer removeAnimationForKey:@"udmSpin"];
}

- (void)checkForUpdatesSilent:(BOOL)silent {
    if (!silent) {
        [self startUpdateSpin];
        std::thread([]() {
            std::string toolsSummary;
            turbobond::Updater::update_streaming_tools(true, toolsSummary);
        }).detach();
    }
    std::thread([self, silent]() {
        turbobond::UpdateInfo info = turbobond::Updater::check_for_updates();
        std::string extUpdateMsg;
        if (info.check_succeeded) {
            turbobond::Updater::update_browser_extension(info, extUpdateMsg);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!silent) {
                [self stopUpdateSpin];
            }
            if (!info.check_succeeded) {
                if (!silent) {
                    NSAlert* errAlert = [[NSAlert alloc] init];
                    errAlert.messageText = @"Update Check Failed";
                    errAlert.informativeText = [NSString stringWithUTF8String:info.error_message.c_str()];
                    [errAlert runModal];
                }
                return;
            }
            if (!info.update_available) {
                if (!silent) {
                    NSAlert* upToDate = [[NSAlert alloc] init];
                    upToDate.messageText = @"You're Up to Date";
                    NSString* extra = extUpdateMsg.empty()
                        ? @"yt-dlp & ffmpeg are also being updated in the background."
                        : [NSString stringWithFormat:@"%s\nyt-dlp & ffmpeg are also being updated in the background.", extUpdateMsg.c_str()];
                    upToDate.informativeText = [NSString stringWithFormat:@"Universal Download Manager v%s is the latest version.\n\n%@",
                                                turbobond::Updater::kCurrentVersion, extra];
                    [upToDate runModal];
                }
                return;
            }

            NSAlert* alert = [[NSAlert alloc] init];
            alert.messageText = [NSString stringWithFormat:@"Update Available: v%s", info.latest_version.c_str()];
            alert.informativeText = [NSString stringWithFormat:@"A new version of Universal Download Manager (v%s) is ready to install. You are currently running v%s.",
                                     info.latest_version.c_str(), turbobond::Updater::kCurrentVersion];
            [alert addButtonWithTitle:@"Install Update Now"];
            [alert addButtonWithTitle:@"Later"];
            [NSApp activateIgnoringOtherApps:YES];
            if ([alert runModal] == NSAlertFirstButtonReturn) {
                std::thread([info]() {
                    std::string tmpDmg = "/tmp/UDM_Update_" + info.latest_version + ".dmg";
                    std::string err;
                    bool ok = turbobond::Updater::download_and_verify_dmg(info, tmpDmg, err);
                    dispatch_async(dispatch_get_main_queue(), ^{
                        if (!ok) {
                            NSAlert* fail = [[NSAlert alloc] init];
                            fail.messageText = @"Update Download Failed";
                            fail.informativeText = [NSString stringWithUTF8String:err.c_str()];
                            [fail runModal];
                            return;
                        }
                        turbobond::Updater::apply_macos_dmg_update(tmpDmg);
                        [NSApp terminate:nil];
                    });
                }).detach();
            }
        });
    }).detach();
}

- (void)updateStatusItemWithSpeed:(double)mbPerSec activeCount:(int)activeCount {
    if (!_statusItem) return;

    NSCellImagePosition desiredPos = NSImageOnly;
    NSString* desiredTitle = @"";
    NSString* desiredMenuTitle = @"Status: Idle (No active downloads)";

    if (activeCount > 0 && mbPerSec > 0.05) {
        desiredPos = NSImageLeft;
        desiredTitle = [NSString stringWithFormat:@" %.1f MB/s", mbPerSec];
        desiredMenuTitle = [NSString stringWithFormat:@"Status: %d downloading (%.2f MB/s)", activeCount, mbPerSec];
    } else if (activeCount > 0) {
        desiredPos = NSImageLeft;
        desiredTitle = [NSString stringWithFormat:@" (%d)", activeCount];
        desiredMenuTitle = [NSString stringWithFormat:@"Status: %d downloading (%.2f MB/s)", activeCount, mbPerSec];
    }

    if (_statusItem.button.imagePosition != desiredPos) {
        _statusItem.button.imagePosition = desiredPos;
    }
    if (![_statusItem.button.title isEqualToString:desiredTitle]) {
        _statusItem.button.title = desiredTitle;
    }
    if (_statusMenuInfoItem && ![_statusMenuInfoItem.title isEqualToString:desiredMenuTitle]) {
        _statusMenuInfoItem.title = desiredMenuTitle;
    }
}

- (void)setupTreeData {
    _rootItems = [NSMutableArray array];

    // Node 1: All Downloads (Parent with 5 subcategories)
    CategoryTreeItem* allDl = [[CategoryTreeItem alloc] init];
    allDl.name = @"All Downloads";
    allDl.filterId = 0;
    allDl.isParent = YES;
    allDl.isExpanded = YES;
    allDl.level = 0;

    auto makeChild = ^(NSString* name, int fid) {
        CategoryTreeItem* ch = [[CategoryTreeItem alloc] init];
        ch.name = name;
        ch.filterId = fid;
        ch.isParent = NO;
        ch.level = 1;
        return ch;
    };

    [allDl.children addObject:makeChild(@"Compressed", 1)];
    [allDl.children addObject:makeChild(@"Documents", 2)];
    [allDl.children addObject:makeChild(@"Audio", 3)];
    [allDl.children addObject:makeChild(@"Programs", 4)];
    [allDl.children addObject:makeChild(@"Video", 5)];
    [allDl.children addObject:makeChild(@"Torrents", 6)];
    [_rootItems addObject:allDl];

    // Node 2: Unfinished
    CategoryTreeItem* unf = [[CategoryTreeItem alloc] init];
    unf.name = @"Unfinished";
    unf.filterId = 100;
    unf.isParent = NO;
    unf.isExpanded = NO;
    unf.level = 0;
    [_rootItems addObject:unf];

    // Node 3: Finished
    CategoryTreeItem* fin = [[CategoryTreeItem alloc] init];
    fin.name = @"Finished";
    fin.filterId = 101;
    fin.isParent = NO;
    fin.isExpanded = NO;
    fin.level = 0;
    [_rootItems addObject:fin];

    // Node 4: Grabber projects
    CategoryTreeItem* grab = [[CategoryTreeItem alloc] init];
    grab.name = @"Grabber projects";
    grab.filterId = 200;
    grab.isParent = NO;
    grab.isExpanded = NO;
    grab.level = 0;
    [_rootItems addObject:grab];

    // Node 5: Queues
    CategoryTreeItem* q = [[CategoryTreeItem alloc] init];
    q.name = @"Queues";
    q.filterId = 300;
    q.isParent = NO;
    q.isExpanded = NO;
    q.level = 0;
    [_rootItems addObject:q];

    [self rebuildVisibleTree];
}

- (void)onToggleCollapseAllCategories {
    if (_rootItems.count > 0) {
        CategoryTreeItem* allDl = _rootItems[0];
        allDl.isExpanded = !allDl.isExpanded;
        [self rebuildVisibleTree];
        [_sidebarTableView reloadData];
    }
}

- (void)onSidebarDoubleClicked:(id)sender {
    (void)sender;
    NSInteger row = _sidebarTableView.clickedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_visibleTreeItems.count)) {
        CategoryTreeItem* item = _visibleTreeItems[row];
        if (item.children.count > 0) {
            item.isExpanded = !item.isExpanded;
            [self rebuildVisibleTree];
            [_sidebarTableView reloadData];
        }
    }
}

- (void)rebuildVisibleTree {
    _visibleTreeItems = [NSMutableArray array];
    for (CategoryTreeItem* root in _rootItems) {
        [_visibleTreeItems addObject:root];
        if (root.isExpanded) {
            for (CategoryTreeItem* child in root.children) {
                [_visibleTreeItems addObject:child];
            }
        }
    }
}

- (void)setupMenus {
    @try {
        NSMenu* menubar = [NSApp mainMenu];
        if (!menubar) return;

        if (menubar.numberOfItems > 0) {
            NSMenu* appMenu = [menubar itemAtIndex:0].submenu;
            if (appMenu && [appMenu itemWithTitle:@"Preferences..."] == nil) {
                NSMenuItem* prefItem = [[NSMenuItem alloc] initWithTitle:@"Preferences..." action:@selector(onPreferencesClicked) keyEquivalent:@","];
                prefItem.target = self;
                prefItem.keyEquivalentModifierMask = NSEventModifierFlagCommand;
                NSInteger idx = MIN((NSInteger)1, appMenu.numberOfItems);
                [appMenu insertItem:prefItem atIndex:idx];
            }
        }

        // File menu
        NSMenuItem* fileItem = [menubar itemWithTitle:@"File"];
        if (!fileItem) {
            fileItem = [[NSMenuItem alloc] initWithTitle:@"File" action:nil keyEquivalent:@""];
            NSMenu* fileMenu = [[NSMenu alloc] initWithTitle:@"File"];

            NSMenuItem* addUrl = [[NSMenuItem alloc] initWithTitle:@"Add Download URL..." action:@selector(onAddDownloadClicked) keyEquivalent:@"n"];
            addUrl.keyEquivalentModifierMask = NSEventModifierFlagCommand;
            addUrl.target = self;
            [fileMenu addItem:addUrl];

            NSMenuItem* openTorr = [[NSMenuItem alloc] initWithTitle:@"Open .torrent File..." action:@selector(onOpenTorrentClicked) keyEquivalent:@"o"];
            openTorr.keyEquivalentModifierMask = NSEventModifierFlagCommand;
            openTorr.target = self;
            [fileMenu addItem:openTorr];

            [fileMenu addItem:[NSMenuItem separatorItem]];

            NSMenuItem* autoSt = [[NSMenuItem alloc] initWithTitle:@"Auto-Start Downloads (Silent Mode)" action:@selector(onToggleAutoStartClicked) keyEquivalent:@"t"];
            autoSt.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
            autoSt.target = self;
            turbobond::AppSettings s = _orchestrator ? _orchestrator->get_settings() : turbobond::AppSettings{};
            autoSt.state = s.auto_start_downloads ? NSControlStateValueOn : NSControlStateValueOff;
            [fileMenu addItem:autoSt];

            [fileItem setSubmenu:fileMenu];
            NSInteger insertIdx = MIN((NSInteger)1, menubar.numberOfItems);
            [menubar insertItem:fileItem atIndex:insertIdx];
        }

        // Edit menu
        NSMenuItem* editItem = [menubar itemWithTitle:@"Edit"];
        if (!editItem) {
            editItem = [[NSMenuItem alloc] initWithTitle:@"Edit" action:nil keyEquivalent:@""];
            NSMenu* editMenu = [[NSMenu alloc] initWithTitle:@"Edit"];
            
            NSMenuItem* selAll = [[NSMenuItem alloc] initWithTitle:@"Select All" action:@selector(onSelectAllMenuClicked) keyEquivalent:@"a"];
            selAll.keyEquivalentModifierMask = NSEventModifierFlagCommand;
            selAll.target = self;
            [editMenu addItem:selAll];

            NSMenuItem* delItem = [[NSMenuItem alloc] initWithTitle:@"Delete" action:@selector(onDeleteClicked) keyEquivalent:@"\b"];
            delItem.target = self;
            [editMenu addItem:delItem];

            [editItem setSubmenu:editMenu];
            if (menubar.numberOfItems > 1) {
                [menubar insertItem:editItem atIndex:1];
            } else {
                [menubar addItem:editItem];
            }
        }

        // View menu
        NSMenuItem* viewItem = [menubar itemWithTitle:@"View"];
        if (!viewItem) {
            viewItem = [[NSMenuItem alloc] initWithTitle:@"View" action:nil keyEquivalent:@""];
            NSMenu* viewMenu = [[NSMenu alloc] initWithTitle:@"View"];
            [viewItem setSubmenu:viewMenu];
            [menubar addItem:viewItem];
        }

        NSMenu* vm = viewItem.submenu;
        if (vm && [vm itemWithTitle:@"Toggle Categories Sidebar"] == nil) {
            [vm addItemWithTitle:@"Toggle Categories Sidebar" action:@selector(onToggleSidebar) keyEquivalent:@"b"];
        }
    } @catch (NSException* ex) {
        NSLog(@"[UDM ERROR in setupMenus] %@", ex);
    }
}

- (void)onSelectAllMenuClicked {
    if (_displayedDownloads.size() > 0) {
        NSIndexSet* allIndexes = [NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0, _displayedDownloads.size())];
        [_tableView selectRowIndexes:allIndexes byExtendingSelection:NO];
    }
}

- (void)setupUI {
    NSWindow* window = self.window;

    // TOP IDM TOOLBAR
    CGFloat headerH = 50;
    NSRect headerFrame = NSMakeRect(0, window.contentView.bounds.size.height - headerH, window.contentView.bounds.size.width, headerH);
    NSView* header = [[NSView alloc] initWithFrame:headerFrame];
    header.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
    [window.contentView addSubview:header];

    // IDM-style square toolbar buttons — 20% larger, icon on top, label below
    __block CGFloat curX = 6;
    CGFloat btnW = 70;    // 58 * 1.2 = ~70
    CGFloat btnH = 64;    // 52 * 1.2 = ~62 → 64 for comfort
    headerH = 72;         // header tall enough for buttons
    header.frame = NSMakeRect(0,
                              window.contentView.bounds.size.height - headerH,
                              window.contentView.bounds.size.width,
                              headerH);

    // FIX: Use NSView container + UDMToolbarButton (full-size clickable overlay with spring press + hover)
    // NSImageView and NSTextField are placed as siblings to the button so they render
    auto addSquareBtn = ^NSButton*(NSString* label, NSString* fullTitle, NSString* symbolName, NSColor* iconColor, SEL action, NSImageView* __strong * outImgView) {

        // 1. Outer container NSView
        NSView* container = [[NSView alloc] initWithFrame:NSMakeRect(curX, 4, btnW, btnH)];
        container.wantsLayer = YES;
        container.layer.cornerRadius = 6;
        container.layer.backgroundColor = [[NSColor clearColor] CGColor];
        container.toolTip = fullTitle;

        // 2. SF Symbol image — top portion, pixel-perfect centred
        NSImageView* imgView = [[NSImageView alloc] initWithFrame:NSMakeRect(0, 20, btnW, 32)];
        imgView.imageAlignment = NSImageAlignCenter;
        imgView.imageScaling  = NSImageScaleProportionallyDown;
        if (@available(macOS 11.0, *)) {
            NSImageSymbolConfiguration* sizeCfg = [NSImageSymbolConfiguration
                configurationWithPointSize:24
                                    weight:NSFontWeightMedium
                                     scale:NSImageSymbolScaleLarge];
            NSImage* img = [[NSImage imageWithSystemSymbolName:symbolName
                                          accessibilityDescription:label]
                            imageWithSymbolConfiguration:sizeCfg];
            imgView.image = img;
            imgView.contentTintColor = iconColor;   // always tint
        }
        [container addSubview:imgView];
        if (outImgView) {
            *outImgView = imgView;
        }

        // 3. Label — bottom strip
        NSTextField* lbl = [[NSTextField alloc] initWithFrame:NSMakeRect(1, 3, btnW - 2, 15)];
        lbl.stringValue    = label;
        lbl.alignment      = NSTextAlignmentCenter;
        lbl.font           = [NSFont systemFontOfSize:10 weight:NSFontWeightRegular];
        lbl.editable       = NO;
        lbl.bezeled        = NO;
        lbl.drawsBackground = NO;
        lbl.textColor      = [NSColor labelColor];
        lbl.lineBreakMode  = NSLineBreakByTruncatingTail;
        lbl.toolTip        = fullTitle;
        [container addSubview:lbl];

        // 4. Transparent full-size UDMToolbarButton on top to handle clicks, hover & press animation
        UDMToolbarButton* btn = [[UDMToolbarButton alloc] initWithFrame:NSMakeRect(0, 0, btnW, btnH)];
        btn.hostContainer = container;
        btn.title      = @"";
        btn.bordered   = NO;
        btn.bezelStyle = NSBezelStyleShadowlessSquare;
        btn.target     = self;
        btn.action     = action;
        btn.wantsLayer = YES;
        btn.layer.backgroundColor = [[NSColor clearColor] CGColor];
        btn.toolTip    = fullTitle;
        [container addSubview:btn];

        [header addSubview:container];
        curX += btnW + 2;
        return btn;
    };

    // Thin separator
    auto addSep = ^{
        NSBox* sep = [[NSBox alloc] initWithFrame:NSMakeRect(curX + 3, 10, 1, btnH - 18)];
        sep.boxType = NSBoxSeparator;
        [header addSubview:sep];
        curX += 8;
    };

    addSquareBtn(@"Add URL",     @"Add URL — Download new file, torrent, or video stream", @"plus.circle.fill",       [NSColor colorWithRed:0.18 green:0.75 blue:0.45 alpha:1.0], @selector(onAddDownloadClicked), nil);
    addSquareBtn(@"Torrent",     @"Open Torrent — Select and download a .torrent file from disk", @"arrow.down.doc.fill", [NSColor colorWithRed:0.58 green:0.35 blue:0.95 alpha:1.0], @selector(onOpenTorrentClicked), nil);
    addSquareBtn(@"Resume",      @"Resume — Resume selected paused download", @"play.circle.fill",        [NSColor colorWithRed:0.10 green:0.65 blue:0.30 alpha:1.0], @selector(onResumeSelectedClicked), nil);
    addSquareBtn(@"Stop ▾",      @"Stop — Click for Stop Selected or Stop All Downloads", @"stop.circle.fill",        [NSColor colorWithRed:0.95 green:0.35 blue:0.10 alpha:1.0], @selector(onStopMenuClicked:), nil);
    addSep();
    addSquareBtn(@"Delete ▾",    @"Delete — Click for Delete Selected or Delete All Completed", @"trash.fill",              [NSColor colorWithRed:0.88 green:0.22 blue:0.42 alpha:1.0], @selector(onDeleteMenuClicked:), nil);
    addSep();
    addSquareBtn(@"Open Folder", @"Open Folder — Reveal downloaded file in Finder", @"folder.fill",             [NSColor colorWithRed:0.25 green:0.65 blue:0.95 alpha:1.0], @selector(onOpenFolderClicked), nil);
    addSep();
    addSquareBtn(@"Options",     @"Options — Settings, network bonding & preferences", @"gearshape.fill",          [NSColor colorWithRed:0.55 green:0.28 blue:0.88 alpha:1.0], @selector(onPreferencesClicked), nil);
    addSquareBtn(@"Extension",   @"Download Browser Extension — Download & extract UDM extension for Chrome, Brave, Edge & Firefox", @"puzzlepiece.extension.fill", [NSColor colorWithRed:0.15 green:0.55 blue:0.95 alpha:1.0], @selector(onDownloadExtensionClicked), nil);
    addSquareBtn(@"Update",      @"Check for Updates — Update UDM, yt-dlp, and ffmpeg", @"arrow.triangle.2.circlepath.circle.fill", [NSColor colorWithRed:0.10 green:0.70 blue:0.60 alpha:1.0], @selector(onCheckForUpdatesClicked), &_updateImgView);

    // Auto-Start Toggle Button
    turbobond::AppSettings initSettings = _orchestrator ? _orchestrator->get_settings() : turbobond::AppSettings{};
    BOOL isAutoStartOn = initSettings.auto_start_downloads;
    NSColor* autoStartColor = isAutoStartOn ? [NSColor colorWithRed:0.10 green:0.75 blue:0.35 alpha:1.0] : [NSColor colorWithRed:0.55 green:0.55 blue:0.60 alpha:1.0];

    NSView* autoContainer = [[NSView alloc] initWithFrame:NSMakeRect(curX, 4, btnW, btnH)];
    autoContainer.wantsLayer = YES;
    autoContainer.layer.cornerRadius = 5;
    autoContainer.layer.backgroundColor = [[NSColor clearColor] CGColor];
    autoContainer.toolTip = @"Auto-Start — Toggle automatic download start without confirmation dialog";

    _autoStartImgView = [[NSImageView alloc] initWithFrame:NSMakeRect(0, 20, btnW, 32)];
    _autoStartImgView.imageAlignment = NSImageAlignCenter;
    _autoStartImgView.imageScaling = NSImageScaleProportionallyDown;
    if (@available(macOS 11.0, *)) {
        NSImageSymbolConfiguration* sizeCfg = [NSImageSymbolConfiguration configurationWithPointSize:24 weight:NSFontWeightMedium scale:NSImageSymbolScaleLarge];
        NSImage* img = [[NSImage imageWithSystemSymbolName:@"bolt.circle.fill" accessibilityDescription:@"Auto-Start"] imageWithSymbolConfiguration:sizeCfg];
        _autoStartImgView.image = img;
        _autoStartImgView.contentTintColor = autoStartColor;
    }
    [autoContainer addSubview:_autoStartImgView];

    _autoStartLbl = [[NSTextField alloc] initWithFrame:NSMakeRect(1, 3, btnW - 2, 15)];
    _autoStartLbl.stringValue = isAutoStartOn ? @"Auto: ON" : @"Auto: OFF";
    _autoStartLbl.alignment = NSTextAlignmentCenter;
    _autoStartLbl.font = [NSFont systemFontOfSize:10 weight:NSFontWeightBold];
    _autoStartLbl.editable = NO;
    _autoStartLbl.bezeled = NO;
    _autoStartLbl.drawsBackground = NO;
    _autoStartLbl.textColor = isAutoStartOn ? [NSColor colorWithRed:0.10 green:0.75 blue:0.35 alpha:1.0] : [NSColor secondaryLabelColor];
    _autoStartLbl.lineBreakMode = NSLineBreakByTruncatingTail;
    _autoStartLbl.toolTip = autoContainer.toolTip;
    [autoContainer addSubview:_autoStartLbl];

    UDMToolbarButton* autoBtn = [[UDMToolbarButton alloc] initWithFrame:NSMakeRect(0, 0, btnW, btnH)];
    autoBtn.hostContainer = autoContainer;
    autoBtn.title = @"";
    autoBtn.bordered = NO;
    autoBtn.bezelStyle = NSBezelStyleShadowlessSquare;
    autoBtn.target = self;
    autoBtn.action = @selector(onToggleAutoStartClicked);
    autoBtn.wantsLayer = YES;
    autoBtn.layer.backgroundColor = [[NSColor clearColor] CGColor];
    autoBtn.toolTip = autoContainer.toolTip;
    [autoContainer addSubview:autoBtn];

    NSTrackingArea* autoTa = [[NSTrackingArea alloc] initWithRect:NSMakeRect(0, 0, btnW, btnH) options:(NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways) owner:autoContainer userInfo:@{@"btn": autoBtn}];
    [autoContainer addTrackingArea:autoTa];
    [header addSubview:autoContainer];
    curX += btnW + 2;

    addSquareBtn(@"Scheduler",   @"Scheduler — Set download timers and queue rules", @"clock.fill",              [NSColor colorWithRed:0.90 green:0.30 blue:0.42 alpha:1.0], @selector(onSchedulerClicked), nil);
    addSquareBtn(@"Queue ▾",     @"Queue — Click for Start Queue or Stop Queue", @"arrow.down.circle.fill",  [NSColor colorWithRed:0.12 green:0.56 blue:0.88 alpha:1.0], @selector(onQueueMenuClicked:), nil);
    addSquareBtn(@"Grabber",     @"Site Grabber — Batch download media from webpage", @"network",                 [NSColor colorWithRed:0.08 green:0.62 blue:0.88 alpha:1.0], @selector(onGrabberClicked), nil);

    // Search Field
    NSSearchField* search = [[NSSearchField alloc] initWithFrame:NSMakeRect(window.contentView.bounds.size.width - 175, 24, 162, 26)];
    search.autoresizingMask = NSViewMinXMargin;
    search.toolTip = @"Search downloads by filename or URL";
    search.placeholderString = @"Search downloads...";
    search.delegate = self;
    [header addSubview:search];

    // BOTTOM STATUS BAR
    _statusBar = [[IDMStatusBarView alloc] initWithFrame:NSMakeRect(0, 0, window.contentView.bounds.size.width, 26)];
    _statusBar.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    _statusBar.pane1Text = @"Total: 0 files";
    _statusBar.pane2Text = @"Active: 0 downloading";
    _statusBar.pane3Text = @"Speed: 0.00 MB/s";
    _statusBar.pane4Text = @"Bonded: Initializing...";
    [window.contentView addSubview:_statusBar];

    // SPLIT VIEW (Sidebar on Left + Main Table on Right)
    CGFloat contentBottom = 26;
    CGFloat contentHeight = window.contentView.bounds.size.height - headerH - contentBottom;

    _splitView = [[NSSplitView alloc] initWithFrame:NSMakeRect(0, contentBottom, window.contentView.bounds.size.width, contentHeight)];
    _splitView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _splitView.vertical = YES;
    _splitView.dividerStyle = NSSplitViewDividerStyleThin;

    // LEFT PANE: Categories Container (Expanded to 230px to prevent text truncation)
    CGFloat sidebarWidth = 230;
    _sidebarContainer = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, sidebarWidth, contentHeight)];
    _sidebarContainer.wantsLayer = YES;
    
    // Add modern macOS Visual Effect background (Sidebar material)
    if (@available(macOS 10.14, *)) {
        NSVisualEffectView* sidebarEffect = [[NSVisualEffectView alloc] initWithFrame:_sidebarContainer.bounds];
        sidebarEffect.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        sidebarEffect.material = NSVisualEffectMaterialSidebar;
        sidebarEffect.blendingMode = NSVisualEffectBlendingModeBehindWindow;
        sidebarEffect.state = NSVisualEffectStateActive;
        [_sidebarContainer addSubview:sidebarEffect];
    } else {
        _sidebarContainer.layer.backgroundColor = [NSColor.controlBackgroundColor CGColor];
    }

    // Categories Header Bar (Clean, Polished macOS Sidebar Header with high contrast)
    CGFloat catHeaderH = 34;
    NSView* catHeader = [[NSView alloc] initWithFrame:NSMakeRect(0, contentHeight - catHeaderH, sidebarWidth, catHeaderH)];
    catHeader.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
    catHeader.wantsLayer = YES;
    catHeader.layer.backgroundColor = [NSColor colorWithCalibratedWhite:0.5 alpha:0.07].CGColor;

    // Header SF Symbol Icon
    if (@available(macOS 11.0, *)) {
        NSImageView* headerIcon = [[NSImageView alloc] initWithFrame:NSMakeRect(10, 9, 16, 16)];
        NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration configurationWithPointSize:12 weight:NSFontWeightSemibold];
        headerIcon.image = [[NSImage imageWithSystemSymbolName:@"sidebar.left" accessibilityDescription:@"Categories"] imageWithSymbolConfiguration:cfg];
        headerIcon.contentTintColor = [NSColor secondaryLabelColor];
        [catHeader addSubview:headerIcon];
    }

    NSTextField* catTitle = [[NSTextField alloc] initWithFrame:NSMakeRect(30, 8, sidebarWidth - 65, 18)];
    catTitle.stringValue = @"CATEGORIES";
    catTitle.font = [NSFont systemFontOfSize:11 weight:NSFontWeightBold];
    catTitle.textColor = [NSColor secondaryLabelColor];
    catTitle.editable = NO;
    catTitle.bezeled = NO;
    catTitle.drawsBackground = NO;
    [catHeader addSubview:catTitle];

    // Collapse / Expand All button on right
    NSButton* collapseAllBtn = [[NSButton alloc] initWithFrame:NSMakeRect(sidebarWidth - 28, 7, 20, 20)];
    collapseAllBtn.autoresizingMask = NSViewMinXMargin;
    collapseAllBtn.bordered = NO;
    collapseAllBtn.title = @"";
    collapseAllBtn.target = self;
    collapseAllBtn.action = @selector(onToggleCollapseAllCategories);
    collapseAllBtn.toolTip = @"Expand / Collapse All Categories";
    if (@available(macOS 11.0, *)) {
        NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration configurationWithPointSize:12 weight:NSFontWeightMedium];
        collapseAllBtn.image = [[NSImage imageWithSystemSymbolName:@"chevron.up.chevron.down" accessibilityDescription:@"Toggle All"] imageWithSymbolConfiguration:cfg];
        collapseAllBtn.contentTintColor = [NSColor secondaryLabelColor];
    }
    [catHeader addSubview:collapseAllBtn];

    // Subtle 1px bottom border
    NSBox* headerDivider = [[NSBox alloc] initWithFrame:NSMakeRect(0, 0, sidebarWidth, 1)];
    headerDivider.boxType = NSBoxCustom;
    headerDivider.borderColor = [NSColor separatorColor];
    headerDivider.fillColor = [NSColor separatorColor];
    headerDivider.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    [catHeader addSubview:headerDivider];

    [_sidebarContainer addSubview:catHeader];

    // Categories Tree Table View
    NSScrollView* sidebarScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, sidebarWidth, contentHeight - catHeaderH)];
    sidebarScroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    sidebarScroll.borderType = NSNoBorder;
    sidebarScroll.drawsBackground = NO;

    _sidebarTableView = [[NSTableView alloc] initWithFrame:sidebarScroll.bounds];
    _sidebarTableView.dataSource = self;
    _sidebarTableView.delegate = self;
    _sidebarTableView.headerView = nil;
    _sidebarTableView.rowHeight = 28;
    _sidebarTableView.intercellSpacing = NSMakeSize(0, 2);
    _sidebarTableView.backgroundColor = [NSColor clearColor];
    _sidebarTableView.selectionHighlightStyle = NSTableViewSelectionHighlightStyleRegular;
    _sidebarTableView.doubleAction = @selector(onSidebarDoubleClicked:);
    _sidebarTableView.target = self;
    if (@available(macOS 11.0, *)) {
        _sidebarTableView.style = NSTableViewStylePlain;
    }

    NSTableColumn* sideCol = [[NSTableColumn alloc] initWithIdentifier:@"tree_col"];
    sideCol.width = sidebarWidth - 4;
    sideCol.resizingMask = NSTableColumnAutoresizingMask;
    [_sidebarTableView addTableColumn:sideCol];
    _sidebarTableView.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    sidebarScroll.documentView = _sidebarTableView;
    [_sidebarContainer addSubview:sidebarScroll];

    // Subtle 1px right border separating sidebar from main downloads table
    NSBox* sidebarRightBorder = [[NSBox alloc] initWithFrame:NSMakeRect(sidebarWidth - 1, 0, 1, contentHeight)];
    sidebarRightBorder.boxType = NSBoxCustom;
    sidebarRightBorder.borderColor = [NSColor separatorColor];
    sidebarRightBorder.fillColor = [NSColor separatorColor];
    sidebarRightBorder.autoresizingMask = NSViewMinXMargin | NSViewHeightSizable;
    [_sidebarContainer addSubview:sidebarRightBorder];

    [_splitView addSubview:_sidebarContainer];

    // RIGHT PANE: Main IDM Table
    NSScrollView* mainScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, window.contentView.bounds.size.width - sidebarWidth, contentHeight)];
    mainScroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    mainScroll.hasVerticalScroller = YES;
    mainScroll.borderType = NSBezelBorder;

    _tableView = [[IDMDownloadsTableView alloc] initWithFrame:mainScroll.bounds];
    _tableView.actionTarget = self;
    _tableView.dataSource = self;
    _tableView.delegate = self;
    _tableView.rowHeight = 30;
    _tableView.allowsMultipleSelection = YES;
    _tableView.allowsEmptySelection = YES;
    _tableView.usesAlternatingRowBackgroundColors = YES;
    _tableView.doubleAction = @selector(onTableDoubleClicked:);
    _tableView.target = self;

    // Context Menu for Rows
    NSMenu* menu = [[NSMenu alloc] initWithTitle:@"Download Options"];
    [menu addItemWithTitle:@"Open Download Status" action:@selector(onOpenPopoutContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Open File" action:@selector(onOpenFileContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Open Containing Folder" action:@selector(onOpenFolderContext) keyEquivalent:@""];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"Resume Download" action:@selector(onResumeContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Pause Download" action:@selector(onPauseContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Restart / Redownload" action:@selector(onRestartContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Download in Browser" action:@selector(onDownloadInBrowserContext) keyEquivalent:@""];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"Copy Download URL" action:@selector(onCopyUrlContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Copy File Path" action:@selector(onCopyPathContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Properties..." action:@selector(onPropertiesContext) keyEquivalent:@""];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:@"Delete Entry" action:@selector(onDeleteContext) keyEquivalent:@""];
    [menu addItemWithTitle:@"Delete File from Disk" action:@selector(onDeleteDiskContext) keyEquivalent:@""];
    _tableView.menu = menu;

    // IDM Columns: File Name, Size, Status (with green progress bar), Time Left, Transfer Rate, Last Try Date, Description
    auto addCol = ^(NSString* ident, NSString* title, CGFloat w) {
        NSTableColumn* c = [[NSTableColumn alloc] initWithIdentifier:ident];
        c.title = title;
        c.width = w;
        [_tableView addTableColumn:c];
    };

    addCol(@"name", @"File Name", 280);
    addCol(@"size", @"Size", 80);
    addCol(@"status", @"Status", 160);
    addCol(@"eta", @"Time Left", 85);
    addCol(@"speed", @"Transfer Rate", 100);
    addCol(@"date", @"Last Try Date", 145);
    addCol(@"url", @"Description / URL", 200);

    mainScroll.documentView = _tableView;
    [_splitView addSubview:mainScroll];
    [window.contentView addSubview:_splitView];

    _splitView.delegate = self;
    [_splitView setHoldingPriority:NSLayoutPriorityDefaultHigh forSubviewAtIndex:0];
    [_splitView setHoldingPriority:NSLayoutPriorityDefaultLow forSubviewAtIndex:1];
    [_splitView setPosition:sidebarWidth ofDividerAtIndex:0];
    [_splitView adjustSubviews];
    [_sidebarTableView selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
}

- (void)onToggleSidebar {
    BOOL isHidden = _sidebarContainer.isHidden;
    _sidebarContainer.hidden = !isHidden;
    if (_sidebarContainer.isHidden) {
        [_splitView setPosition:0 ofDividerAtIndex:0];
    } else {
        [_splitView setPosition:230 ofDividerAtIndex:0];
    }
}

- (void)startPolling {
    _pollTimer = [NSTimer timerWithTimeInterval:0.5
                                        repeats:YES
                                          block:^(NSTimer* timer) {
        (void)timer;
        [self refreshDownloads];
    }];
    _pollTimer.tolerance = 0.15;
    [[NSRunLoop currentRunLoop] addTimer:_pollTimer forMode:NSRunLoopCommonModes];
}

- (void)refreshDownloads {
    if (!_orchestrator) return;
    _allDownloads = _orchestrator->get_all_downloads();

    if (_isFirstRefresh) {
        for (const auto& dl : _allDownloads) {
            _seenDownloadIds.insert(dl.id);
            _lastKnownStatuses[dl.id] = dl.status;
        }
        _isFirstRefresh = false;
    } else {
        for (const auto& dl : _allDownloads) {
            if (_seenDownloadIds.find(dl.id) == _seenDownloadIds.end()) {
                _seenDownloadIds.insert(dl.id);
                if (dl.status == "downloading" || dl.status == "connecting") {
                    [self openPopoutForDownloadId:dl.id];
                }
            }

            auto it = _lastKnownStatuses.find(dl.id);
            if (it != _lastKnownStatuses.end()) {
                if (it->second != "completed" && dl.status == "completed") {
                    // Play native macOS completion chime
                    [[NSSound soundNamed:@"Glass"] play];

                    // Deliver native macOS notification banner
                    NSUserNotification* notif = [[NSUserNotification alloc] init];
                    notif.title = @"UDM: Download Complete";
                    notif.informativeText = [NSString stringWithFormat:@"\"%s\" is ready.", dl.filename.c_str()];
                    notif.soundName = NSUserNotificationDefaultSoundName;
                    [[NSUserNotificationCenter defaultUserNotificationCenter] deliverNotification:notif];
                }
            }
            _lastKnownStatuses[dl.id] = dl.status;
        }
    }

    // Auto-prune completed downloads whose files were deleted externally from disk (every ~10s)
    static int check_deleted_counter = 0;
    if (++check_deleted_counter % 20 == 0) {
        std::vector<std::string> deleted_ids;
        for (const auto& dl : _allDownloads) {
            if (dl.status == "completed" && !dl.filename.empty() && !dl.destination_dir.empty()) {
                std::string full_path = dl.destination_dir + "/" + dl.filename;
                std::error_code ec;
                if (!std::filesystem::exists(full_path, ec)) {
                    deleted_ids.push_back(dl.id);
                }
            }
        }
        if (!deleted_ids.empty()) {
            for (const auto& id : deleted_ids) {
                _orchestrator->delete_download(id, false);
                _seenDownloadIds.erase(id);
                _lastKnownStatuses.erase(id);
            }
            _allDownloads = _orchestrator->get_all_downloads();
        }
    }

    std::vector<turbobond::DownloadRecord> newDisplayed;
    newDisplayed.reserve(_allDownloads.size());
    int64_t total_speed = 0;
    int active_count = 0;

    for (const auto& dl : _allDownloads) {
        if (dl.status == "downloading") {
            total_speed += dl.speed_bps;
            active_count++;
        }

        if (_selectedFilter == 100) {
            if (dl.status == "completed") continue;
        } else if (_selectedFilter == 101) {
            if (dl.status != "completed") continue;
        } else if (_selectedFilter >= 1 && _selectedFilter <= 6) {
            turbobond::Category cat = turbobond::Orchestrator::get_category(dl.filename);
            if (static_cast<int>(cat) != _selectedFilter) continue;
        }

        if (_searchQuery.length > 0) {
            NSString* fname = [NSString stringWithUTF8String:dl.filename.c_str()];
            NSString* url = [NSString stringWithUTF8String:dl.source_url.c_str()];
            if ([fname rangeOfString:_searchQuery options:NSCaseInsensitiveSearch].location == NSNotFound &&
                [url rangeOfString:_searchQuery options:NSCaseInsensitiveSearch].location == NSNotFound) {
                continue;
            }
        }

        newDisplayed.push_back(dl);
    }

    // Check if displayed downloads actually changed before triggering expensive AppKit table reloads
    bool tableChanged = (newDisplayed.size() != _displayedDownloads.size());
    if (!tableChanged) {
        for (size_t i = 0; i < newDisplayed.size(); ++i) {
            const auto& a = newDisplayed[i];
            const auto& b = _displayedDownloads[i];
            if (a.id != b.id || a.status != b.status || a.downloaded_size != b.downloaded_size ||
                a.total_size != b.total_size || a.speed_bps != b.speed_bps ||
                a.filename != b.filename || a.eta != b.eta ||
                std::abs(a.progress - b.progress) > 0.005) {
                tableChanged = true;
                break;
            }
        }
    }

    static size_t lastAllCount = SIZE_MAX;
    bool allCountChanged = (_allDownloads.size() != lastAllCount);
    lastAllCount = _allDownloads.size();

    static int lastFilter = -1;
    bool filterChanged = (_selectedFilter != lastFilter);
    lastFilter = _selectedFilter;

    double mb_s = static_cast<double>(total_speed) / (1024.0 * 1024.0);
    [self updateStatusItemWithSpeed:mb_s activeCount:active_count];

    NSString* p1 = [NSString stringWithFormat:@"Total: %lu files", _allDownloads.size()];
    NSString* p2 = [NSString stringWithFormat:@"Active: %d downloading", active_count];
    NSString* p3 = [NSString stringWithFormat:@"Speed: %.2f MB/s", mb_s];
    NSString* p4 = _statusBar.pane4Text;

    static int adapter_check_counter = 0;
    if (adapter_check_counter++ % 10 == 0 || !p4 || p4.length == 0) {
        auto adapters = _orchestrator->get_adapters();
        if (adapters.size() >= 2) {
            p4 = [NSString stringWithFormat:@"Bonded: %s + %s (Active Multi-NIC)", adapters[0].name.c_str(), adapters[1].name.c_str()];
        } else if (adapters.size() == 1) {
            p4 = [NSString stringWithFormat:@"Bonded: %s (Active)", adapters[0].name.c_str()];
        } else {
            p4 = @"Bonded: Default Route";
        }
    }

    if (![_statusBar.pane1Text isEqualToString:p1] ||
        ![_statusBar.pane2Text isEqualToString:p2] ||
        ![_statusBar.pane3Text isEqualToString:p3] ||
        ![_statusBar.pane4Text isEqualToString:p4]) {
        _statusBar.pane1Text = p1;
        _statusBar.pane2Text = p2;
        _statusBar.pane3Text = p3;
        _statusBar.pane4Text = p4;
        [_statusBar setNeedsDisplay:YES];
    }

    if (!tableChanged && !allCountChanged && !filterChanged) {
        return;
    }

    // Save all currently selected download IDs to restore after reload
    std::unordered_set<std::string> selectedDlIds;
    NSIndexSet* currentSel = _tableView.selectedRowIndexes;
    for (NSUInteger idx = [currentSel firstIndex]; idx != NSNotFound; idx = [currentSel indexGreaterThanIndex:idx]) {
        if (idx < _displayedDownloads.size()) {
            selectedDlIds.insert(_displayedDownloads[idx].id);
        }
    }

    _displayedDownloads = std::move(newDisplayed);
    [_tableView reloadData];

    _isUpdatingSelection = YES;
    // Restore table multi-selection so user selection never drops
    if (!selectedDlIds.empty()) {
        NSMutableIndexSet* restoredIndexes = [NSMutableIndexSet indexSet];
        for (size_t i = 0; i < _displayedDownloads.size(); ++i) {
            if (selectedDlIds.find(_displayedDownloads[i].id) != selectedDlIds.end()) {
                [restoredIndexes addIndex:i];
            }
        }
        if (restoredIndexes.count > 0) {
            [_tableView selectRowIndexes:restoredIndexes byExtendingSelection:NO];
        }
    } else if (_tableView.selectedRow < 0 && !_displayedDownloads.empty()) {
        [_tableView selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    }

    // Preserve sidebar selected row
    NSInteger sideSel = _sidebarTableView.selectedRow;
    [_sidebarTableView reloadData];
    if (sideSel >= 0 && sideSel < static_cast<NSInteger>(_visibleTreeItems.count)) {
        [_sidebarTableView selectRowIndexes:[NSIndexSet indexSetWithIndex:sideSel] byExtendingSelection:NO];
    }
    _isUpdatingSelection = NO;
}

// MARK: - Actions
- (void)onAddDownloadClicked {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Enter new address to download";
    alert.informativeText = @"Address (URL, Magnet, or local .torrent path):";
    [alert addButtonWithTitle:@"OK"];
    [alert addButtonWithTitle:@"Cancel"];
    [alert addButtonWithTitle:@"Browse .torrent..."];

    NSTextField* input = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 440, 24)];
    NSPasteboard* pb = [NSPasteboard generalPasteboard];
    NSString* clip = [pb stringForType:NSPasteboardTypeString];
    if (clip && ([clip hasPrefix:@"http://"] || [clip hasPrefix:@"https://"] || [clip hasPrefix:@"magnet:"])) {
        input.stringValue = clip;
    }
    alert.accessoryView = input;

    NSModalResponse resp = [alert runModal];
    if (resp == NSAlertFirstButtonReturn) {
        NSString* urlStr = [input.stringValue stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
        if ([urlStr hasPrefix:@"file://"]) {
            urlStr = [NSURL URLWithString:urlStr].path;
        }
        if ([urlStr.lowercaseString hasSuffix:@".torrent"] && [[NSFileManager defaultManager] fileExistsAtPath:urlStr]) {
            if (_orchestrator) {
                _orchestrator->add_torrent_file(std::string([urlStr UTF8String]));
                [self refreshDownloads];
            }
        } else if (urlStr.length > 0 && _orchestrator) {
            _orchestrator->prebuffer_download(std::string([urlStr UTF8String]));
        }
    } else if (resp == NSAlertThirdButtonReturn) {
        [self onOpenTorrentClicked];
    }
}

- (void)onOpenTorrentClicked {
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = YES;
    panel.canChooseDirectories = NO;
    panel.allowsMultipleSelection = YES;
    panel.allowedFileTypes = @[@"torrent"];
    panel.prompt = @"Open Torrent";
    panel.message = @"Select one or more .torrent files to start downloading:";

    if ([panel runModal] == NSModalResponseOK) {
        for (NSURL* url in panel.URLs) {
            if (url.isFileURL && _orchestrator) {
                std::string tid = _orchestrator->add_torrent_file(std::string([url.path UTF8String]));
                if (!tid.empty()) {
                    std::cout << "[UDM] Successfully added torrent: " << [url.lastPathComponent UTF8String] << std::endl;
                }
            }
        }
        [self refreshDownloads];
    }
}

- (void)updateAutoStartUI {
    if (!_orchestrator) return;
    auto s = _orchestrator->get_settings();
    BOOL isOn = s.auto_start_downloads;
    if (_autoStartLbl) {
        _autoStartLbl.stringValue = isOn ? @"Auto: ON" : @"Auto: OFF";
        _autoStartLbl.textColor = isOn ? [NSColor colorWithCalibratedRed:0.1 green:0.80 blue:0.35 alpha:1.0] : [NSColor secondaryLabelColor];
    }
    if (_autoStartImgView) {
        _autoStartImgView.contentTintColor = isOn ? [NSColor colorWithCalibratedRed:0.1 green:0.80 blue:0.35 alpha:1.0] : [NSColor colorWithCalibratedRed:0.55 green:0.55 blue:0.60 alpha:1.0];
    }
    if (_autoStartMenuItem) {
        _autoStartMenuItem.state = isOn ? NSControlStateValueOn : NSControlStateValueOff;
    }
}

- (void)onToggleAutoStartClicked {
    if (!_orchestrator) return;
    auto s = _orchestrator->get_settings();
    s.auto_start_downloads = !s.auto_start_downloads;
    _orchestrator->save_settings(s);
    [self updateAutoStartUI];

    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = s.auto_start_downloads ? @"⚡ Auto-Start Enabled (Silent Mode)" : @"⚡ Auto-Start Disabled";
    alert.informativeText = s.auto_start_downloads ?
        @"New downloads will start immediately without opening the confirmation dialog." :
        @"New downloads will now display the confirmation dialog for folder selection and review.";
    [alert addButtonWithTitle:@"OK"];
    [alert runModal];
}

// MARK: - Drag & Drop Destination
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    NSPasteboard* pb = [sender draggingPasteboard];
    if ([pb canReadObjectForClasses:@[[NSURL class], [NSString class]] options:nil]) {
        return NSDragOperationCopy;
    }
    return NSDragOperationNone;
}

- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSPasteboard* pb = [sender draggingPasteboard];
    NSArray<NSURL*>* urls = [pb readObjectsForClasses:@[[NSURL class]] options:nil];
    BOOL handled = NO;
    if (urls && urls.count > 0) {
        for (NSURL* url in urls) {
            if (url.isFileURL && [url.pathExtension.lowercaseString isEqualToString:@"torrent"]) {
                if (_orchestrator) {
                    _orchestrator->add_torrent_file(std::string([url.path UTF8String]));
                    handled = YES;
                }
            } else if ([url.scheme.lowercaseString isEqualToString:@"magnet"]) {
                if (_orchestrator) {
                    _orchestrator->add_magnet(std::string([url.absoluteString UTF8String]));
                    handled = YES;
                }
            } else if ([url.scheme.lowercaseString hasPrefix:@"http"]) {
                if (_orchestrator) {
                    _orchestrator->prebuffer_download(std::string([url.absoluteString UTF8String]));
                    handled = YES;
                }
            }
        }
    }
    if (!handled) {
        NSString* str = [pb stringForType:NSPasteboardTypeString];
        if (str && str.length > 0) {
            NSString* trimmed = [str stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
            if ([trimmed hasPrefix:@"magnet:"]) {
                if (_orchestrator) {
                    _orchestrator->add_magnet(std::string([trimmed UTF8String]));
                    handled = YES;
                }
            } else if ([trimmed hasPrefix:@"http://"] || [trimmed hasPrefix:@"https://"]) {
                if (_orchestrator) {
                    _orchestrator->prebuffer_download(std::string([trimmed UTF8String]));
                    handled = YES;
                }
            }
        }
    }
    if (handled) {
        [self refreshDownloads];
    }
    return handled;
}

- (void)showConfirmationForDownloadId:(NSString*)downloadId url:(NSString*)url filename:(NSString*)filename destDir:(NSString*)destDir {
    [NSApp unhide:nil];
    [NSApp activateIgnoringOtherApps:YES];

    std::string s_id = [downloadId UTF8String] ? [downloadId UTF8String] : "";
    std::string s_url = [url UTF8String] ? [url UTF8String] : "";
    std::string s_fn = [filename UTF8String] ? [filename UTF8String] : "";
    std::string s_dir = [destDir UTF8String] ? [destDir UTF8String] : "";

    if (!_activeConfirmations) {
        _activeConfirmations = [NSMutableDictionary dictionary];
    }

    // 1. If a dialog is already open for this download ID, bring it to front
    if (downloadId && downloadId.length > 0) {
        DownloadConfirmationDialog* existing = _activeConfirmations[downloadId];
        if (existing && existing.window && existing.window.isVisible) {
            [existing.window makeKeyAndOrderFront:nil];
            [existing.window orderFrontRegardless];
            [NSApp activateIgnoringOtherApps:YES];
            return;
        }
    }

    // 2. If a dialog is already open for this exact URL, bring it to front
    if (!s_url.empty()) {
        for (NSString* key in [_activeConfirmations allKeys]) {
            DownloadConfirmationDialog* dialog = _activeConfirmations[key];
            if (dialog && dialog.window && dialog.window.isVisible && dialog.url == s_url) {
                [dialog.window makeKeyAndOrderFront:nil];
                [dialog.window orderFrontRegardless];
                [NSApp activateIgnoringOtherApps:YES];
                return;
            }
        }
    }

    DownloadConfirmationDialog* dialog = [[DownloadConfirmationDialog alloc] initWithDownloadId:s_id
                                                                                            url:s_url
                                                                                       filename:s_fn
                                                                                        destDir:s_dir
                                                                                   orchestrator:_orchestrator];
    dialog.delegate = self;
    if (downloadId && downloadId.length > 0) {
        _activeConfirmations[downloadId] = dialog;
    }
    _activeConfirmation = dialog;

    [dialog showWindow:nil];
    [dialog.window makeKeyAndOrderFront:nil];
    [dialog.window orderFrontRegardless];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)downloadDidStartWithId:(NSString*)dlId {
    if (dlId && dlId.length > 0) {
        [_activeConfirmations removeObjectForKey:dlId];
        [self openPopoutForDownloadId:std::string([dlId UTF8String])];
    }
    _activeConfirmation = nil;
    [self refreshDownloads];
}

- (void)downloadDidSaveLaterWithId:(NSString*)dlId {
    if (dlId && dlId.length > 0) {
        [_activeConfirmations removeObjectForKey:dlId];
    }
    _activeConfirmation = nil;
    [self refreshDownloads];
}

- (void)downloadDidCancelWithId:(NSString*)dlId {
    if (dlId && dlId.length > 0) {
        [_activeConfirmations removeObjectForKey:dlId];
    }
    _activeConfirmation = nil;
    [self refreshDownloads];
}

- (void)onResumeSelectedClicked {
    NSIndexSet* indexes = _tableView.selectedRowIndexes;
    if (indexes.count == 0 && !_displayedDownloads.empty()) {
        for (size_t i = 0; i < _displayedDownloads.size(); ++i) {
            if (_displayedDownloads[i].status != "completed") {
                indexes = [NSIndexSet indexSetWithIndex:i];
                [_tableView selectRowIndexes:indexes byExtendingSelection:NO];
                break;
            }
        }
    }
    if (indexes.count == 0 && !_displayedDownloads.empty()) {
        indexes = [NSIndexSet indexSetWithIndex:0];
        [_tableView selectRowIndexes:indexes byExtendingSelection:NO];
    }
    for (NSUInteger idx = [indexes firstIndex]; idx != NSNotFound; idx = [indexes indexGreaterThanIndex:idx]) {
        if (idx < _displayedDownloads.size()) {
            _orchestrator->resume_download(_displayedDownloads[idx].id);
        }
    }
    [self refreshDownloads];
}

- (void)onPauseSelectedClicked {
    NSIndexSet* indexes = _tableView.selectedRowIndexes;
    if (indexes.count == 0 && !_displayedDownloads.empty()) {
        for (size_t i = 0; i < _displayedDownloads.size(); ++i) {
            if (_displayedDownloads[i].status == "downloading" || _displayedDownloads[i].status == "connecting") {
                indexes = [NSIndexSet indexSetWithIndex:i];
                [_tableView selectRowIndexes:indexes byExtendingSelection:NO];
                break;
            }
        }
    }
    if (indexes.count == 0 && !_displayedDownloads.empty()) {
        indexes = [NSIndexSet indexSetWithIndex:0];
        [_tableView selectRowIndexes:indexes byExtendingSelection:NO];
    }
    for (NSUInteger idx = [indexes firstIndex]; idx != NSNotFound; idx = [indexes indexGreaterThanIndex:idx]) {
        if (idx < _displayedDownloads.size()) {
            _orchestrator->pause_download(_displayedDownloads[idx].id);
        }
    }
    [self refreshDownloads];
}

- (void)onPauseAllClicked {
    if (_orchestrator) {
        _orchestrator->pause_all();
        [self refreshDownloads];
    }
}

- (void)onResumeAllClicked {
    if (_orchestrator) {
        _orchestrator->resume_all();
        [self refreshDownloads];
    }
}

- (void)onOpenDownloadsFolderClicked {
    NSString* home = NSHomeDirectory();
    NSString* udmDownloads = [home stringByAppendingPathComponent:@"Downloads/UDM Downloads"];
    if (![[NSFileManager defaultManager] fileExistsAtPath:udmDownloads]) {
        [[NSFileManager defaultManager] createDirectoryAtPath:udmDownloads withIntermediateDirectories:YES attributes:nil error:nil];
    }
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:udmDownloads]];
}

- (void)onQuitAppClicked {
    [NSApp terminate:nil];
}

- (void)onDeleteClicked {
    NSIndexSet* indexes = _tableView.selectedRowIndexes;
    if (indexes.count == 0 && !_displayedDownloads.empty()) {
        indexes = [NSIndexSet indexSetWithIndex:0];
        [_tableView selectRowIndexes:indexes byExtendingSelection:NO];
    }
    if (indexes.count == 0) return;

    std::vector<std::string> idsToDelete;
    std::string sampleNames = "";
    NSUInteger count = 0;
    for (NSUInteger idx = [indexes firstIndex]; idx != NSNotFound; idx = [indexes indexGreaterThanIndex:idx]) {
        if (idx < _displayedDownloads.size()) {
            idsToDelete.push_back(_displayedDownloads[idx].id);
            if (count < 3) {
                if (!sampleNames.empty()) sampleNames += ", ";
                sampleNames += "\"" + _displayedDownloads[idx].filename + "\"";
            }
            count++;
        }
    }
    if (idsToDelete.empty()) return;

    if (count > 3) {
        sampleNames += " and " + std::to_string(count - 3) + " more";
    }

    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = (count == 1) ? @"Delete Download" : [NSString stringWithFormat:@"Delete %lu Downloads", (unsigned long)count];
    alert.informativeText = (count == 1) ?
        [NSString stringWithFormat:@"Are you sure you want to remove %s?", sampleNames.c_str()] :
        [NSString stringWithFormat:@"Are you sure you want to remove %lu selected downloads (%s)?", (unsigned long)count, sampleNames.c_str()];
    [alert addButtonWithTitle:@"Delete from List Only"];
    [alert addButtonWithTitle:@"Delete File(s) from Disk"];
    [alert addButtonWithTitle:@"Cancel"];

    NSModalResponse resp = [alert runModal];
    if (resp == NSAlertFirstButtonReturn) {
        for (const auto& id : idsToDelete) {
            _orchestrator->delete_download(id, false);
            _seenDownloadIds.erase(id);
            NSString* dlKey = [NSString stringWithUTF8String:id.c_str()];
            if (dlKey && _popoutWindows[dlKey]) {
                [_popoutWindows[dlKey] close];
                [_popoutWindows removeObjectForKey:dlKey];
            }
            if (_activePopout && [_activePopout.downloadId isEqualToString:dlKey]) {
                _activePopout = nil;
            }
        }
    } else if (resp == NSAlertSecondButtonReturn) {
        for (const auto& id : idsToDelete) {
            _orchestrator->delete_download(id, true);
            _seenDownloadIds.erase(id);
            NSString* dlKey = [NSString stringWithUTF8String:id.c_str()];
            if (dlKey && _popoutWindows[dlKey]) {
                [_popoutWindows[dlKey] close];
                [_popoutWindows removeObjectForKey:dlKey];
            }
            if (_activePopout && [_activePopout.downloadId isEqualToString:dlKey]) {
                _activePopout = nil;
            }
        }
    }
    [self refreshDownloads];
}

- (void)onDeleteCompletedClicked {
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Clean Completed Downloads";
    alert.informativeText = @"Remove all finished downloads from the list?";
    [alert addButtonWithTitle:@"Clean List"];
    [alert addButtonWithTitle:@"Cancel"];

    if ([alert runModal] == NSAlertFirstButtonReturn) {
        _orchestrator->delete_completed();
        [self refreshDownloads];
    }
}

- (void)onPreferencesClicked {
    if (!_prefsWindow) {
        _prefsWindow = [[PreferencesWindow alloc] initWithOrchestrator:_orchestrator];
    }
    [_prefsWindow showWindow:nil];
    [_prefsWindow.window makeKeyAndOrderFront:nil];
}

- (void)onSchedulerClicked {
    if (!_schedulerWindow) {
        _schedulerWindow = [[NSWindow alloc] initWithContentRect:NSMakeRect(200, 200, 480, 310)
                                                       styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
        _schedulerWindow.title = @"UDM Scheduler & Queue Controller";
        _schedulerWindow.releasedWhenClosed = NO;

        NSView* v = _schedulerWindow.contentView;
        NSTextField* heading = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 268, 440, 24)];
        heading.stringValue = @"🕒 UDM Automated Scheduler & Queue";
        heading.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
        heading.editable = NO;
        heading.bezeled = NO;
        heading.drawsBackground = NO;
        [v addSubview:heading];

        _schedStartChk = [NSButton checkboxWithTitle:@"Start download queue automatically at:" target:nil action:nil];
        _schedStartChk.frame = NSMakeRect(20, 230, 270, 22);
        _schedStartChk.state = NSControlStateValueOn;
        [v addSubview:_schedStartChk];

        _schedStartTimeField = [[NSTextField alloc] initWithFrame:NSMakeRect(295, 230, 100, 22)];
        _schedStartTimeField.stringValue = @"02:00:00";
        [v addSubview:_schedStartTimeField];

        _schedStopChk = [NSButton checkboxWithTitle:@"Stop download queue at:" target:nil action:nil];
        _schedStopChk.frame = NSMakeRect(20, 195, 270, 22);
        _schedStopChk.state = NSControlStateValueOn;
        [v addSubview:_schedStopChk];

        _schedStopTimeField = [[NSTextField alloc] initWithFrame:NSMakeRect(295, 195, 100, 22)];
        _schedStopTimeField.stringValue = @"07:00:00";
        [v addSubview:_schedStopTimeField];

        NSButton* turnOffChk = [NSButton checkboxWithTitle:@"Turn off computer when downloads complete" target:nil action:nil];
        turnOffChk.frame = NSMakeRect(20, 155, 440, 22);
        [v addSubview:turnOffChk];

        NSButton* speedLimitChk = [NSButton checkboxWithTitle:@"Apply speed limiter during active hours (500 KB/s)" target:nil action:nil];
        speedLimitChk.frame = NSMakeRect(20, 120, 440, 22);
        [v addSubview:speedLimitChk];

        NSButton* applyBtn = [[NSButton alloc] initWithFrame:NSMakeRect(360, 16, 100, 30)];
        applyBtn.title = @"Apply";
        applyBtn.bezelStyle = NSBezelStyleRounded;
        applyBtn.target = self;
        applyBtn.action = @selector(onSchedulerApply:);
        [v addSubview:applyBtn];

        NSButton* closeBtn = [[NSButton alloc] initWithFrame:NSMakeRect(250, 16, 100, 30)];
        closeBtn.title = @"Close";
        closeBtn.bezelStyle = NSBezelStyleRounded;
        closeBtn.target = _schedulerWindow;
        closeBtn.action = @selector(close);
        [v addSubview:closeBtn];
    }
    [_schedulerWindow makeKeyAndOrderFront:nil];
}

- (void)onSchedulerApply:(id)sender {
    NSWindow* w = [(NSView*)sender window];
    [w close];

    _schedulerActive = (_schedStartChk.state == NSControlStateValueOn || _schedStopChk.state == NSControlStateValueOn);
    _schedulerStartTime = [_schedStartTimeField.stringValue copy];
    _schedulerStopTime = [_schedStopTimeField.stringValue copy];

    if (_schedulerTimer) {
        [_schedulerTimer invalidate];
        _schedulerTimer = nil;
    }

    if (_schedulerActive) {
        __weak MainWindowController* weakSelf = self;
        _schedulerTimer = [NSTimer scheduledTimerWithTimeInterval:10.0 repeats:YES block:^(NSTimer * _Nonnull timer) {
            (void)timer;
            [weakSelf checkSchedulerTick];
        }];
    }

    NSAlert* a = [[NSAlert alloc] init];
    a.messageText = @"Scheduler Active";
    a.informativeText = [NSString stringWithFormat:@"UDM Scheduler is active:\n• Start Queue: %@\n• Stop Queue: %@",
                         _schedulerStartTime ? _schedulerStartTime : @"Disabled",
                         _schedulerStopTime ? _schedulerStopTime : @"Disabled"];
    [a runModal];
}

- (void)checkSchedulerTick {
    if (!_schedulerActive || !_orchestrator) return;
    NSDateFormatter* df = [[NSDateFormatter alloc] init];
    [df setDateFormat:@"HH:mm:ss"];
    NSString* nowStr = [df stringFromDate:[NSDate date]];

    if (_schedStartChk.state == NSControlStateValueOn && _schedulerStartTime.length >= 5) {
        if ([nowStr hasPrefix:[_schedulerStartTime substringToIndex:5]]) {
            _orchestrator->resume_all();
            [self refreshDownloads];
        }
    }
    if (_schedStopChk.state == NSControlStateValueOn && _schedulerStopTime.length >= 5) {
        if ([nowStr hasPrefix:[_schedulerStopTime substringToIndex:5]]) {
            _orchestrator->pause_all();
            [self refreshDownloads];
        }
    }
}

- (void)onStartQueueClicked {
    _orchestrator->resume_all();
    [self refreshDownloads];
}

- (void)onStopQueueClicked {
    _orchestrator->pause_all();
    [self refreshDownloads];
}

- (void)onGrabberClicked {
    if (!_grabberWindow) {
        _grabberWindow = [[NSWindow alloc] initWithContentRect:NSMakeRect(220, 220, 520, 330)
                                                     styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                       backing:NSBackingStoreBuffered
                                                         defer:NO];
        _grabberWindow.title = @"Site Grabber Project Wizard";
        _grabberWindow.releasedWhenClosed = NO;

        NSView* v = _grabberWindow.contentView;
        NSTextField* heading = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 288, 480, 24)];
        heading.stringValue = @"🌐 UDM Site Grabber Wizard";
        heading.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
        heading.editable = NO;
        heading.bezeled = NO;
        heading.drawsBackground = NO;
        [v addSubview:heading];

        NSTextField* urlLbl = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 250, 480, 18)];
        urlLbl.stringValue = @"Start Page Address (URL):";
        urlLbl.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
        urlLbl.editable = NO;
        urlLbl.bezeled = NO;
        urlLbl.drawsBackground = NO;
        [v addSubview:urlLbl];

        _grabberUrlField = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 222, 480, 24)];
        NSPasteboard* pb = [NSPasteboard generalPasteboard];
        NSString* clip = [pb stringForType:NSPasteboardTypeString];
        _grabberUrlField.stringValue = (clip && [clip hasPrefix:@"http"]) ? clip : @"https://";
        [v addSubview:_grabberUrlField];

        NSTextField* filterLbl = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 190, 480, 18)];
        filterLbl.stringValue = @"Select File Types to Grab:";
        filterLbl.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
        filterLbl.editable = NO;
        filterLbl.bezeled = NO;
        filterLbl.drawsBackground = NO;
        [v addSubview:filterLbl];

        _grabberVideoChk = [NSButton checkboxWithTitle:@"Video files (mp4, mkv, webm, avi, mov, m3u8)" target:nil action:nil];
        _grabberVideoChk.frame = NSMakeRect(20, 164, 340, 20);
        _grabberVideoChk.state = NSControlStateValueOn;
        [v addSubview:_grabberVideoChk];

        _grabberAudioChk = [NSButton checkboxWithTitle:@"Audio files (mp3, flac, wav, aac, m4a)" target:nil action:nil];
        _grabberAudioChk.frame = NSMakeRect(20, 140, 340, 20);
        _grabberAudioChk.state = NSControlStateValueOn;
        [v addSubview:_grabberAudioChk];

        _grabberDocsChk = [NSButton checkboxWithTitle:@"Documents & Archives (zip, rar, 7z, pdf, dmg, iso)" target:nil action:nil];
        _grabberDocsChk.frame = NSMakeRect(20, 116, 360, 20);
        _grabberDocsChk.state = NSControlStateValueOn;
        [v addSubview:_grabberDocsChk];

        NSButton* startGrab = [[NSButton alloc] initWithFrame:NSMakeRect(390, 16, 110, 32)];
        startGrab.title = @"Start Grabbing";
        startGrab.bezelStyle = NSBezelStyleRounded;
        startGrab.target = self;
        startGrab.action = @selector(onExecuteGrabber:);
        [v addSubview:startGrab];

        NSButton* cancelGrab = [[NSButton alloc] initWithFrame:NSMakeRect(280, 16, 100, 32)];
        cancelGrab.title = @"Cancel";
        cancelGrab.bezelStyle = NSBezelStyleRounded;
        cancelGrab.target = _grabberWindow;
        cancelGrab.action = @selector(close);
        [v addSubview:cancelGrab];
    }
    [_grabberWindow makeKeyAndOrderFront:nil];
}

- (void)onExecuteGrabber:(id)sender {
    NSWindow* w = [(NSView*)sender window];
    [w close];

    NSString* targetUrl = [_grabberUrlField.stringValue stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (![targetUrl hasPrefix:@"http://"] && ![targetUrl hasPrefix:@"https://"]) {
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = @"Invalid URL";
        a.informativeText = @"Please enter a valid HTTP or HTTPS address to scan.";
        [a runModal];
        return;
    }

    BOOL grabVideo = (_grabberVideoChk.state == NSControlStateValueOn);
    BOOL grabAudio = (_grabberAudioChk.state == NSControlStateValueOn);
    BOOL grabDocs  = (_grabberDocsChk.state == NSControlStateValueOn);

    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        CURL* curl = curl_easy_init();
        std::string htmlBuffer;
        if (curl) {
            curl_easy_setopt(curl, CURLOPT_URL, [targetUrl UTF8String]);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 12L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
                std::string* s = reinterpret_cast<std::string*>(userdata);
                s->append(reinterpret_cast<const char*>(ptr), size * nmemb);
                return size * nmemb;
            });
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &htmlBuffer);
            curl_easy_perform(curl);
            curl_easy_cleanup(curl);
        }

        NSMutableArray<NSMutableDictionary*>* discovered = [NSMutableArray array];
        NSMutableSet<NSString*>* seenUrls = [NSMutableSet set];
        NSURL* baseUrl = [NSURL URLWithString:targetUrl];

        NSString* html = [NSString stringWithUTF8String:htmlBuffer.c_str()];
        if (html && html.length > 0) {
            NSRegularExpression* regex = [NSRegularExpression regularExpressionWithPattern:@"(?:href|src)\\s*=\\s*[\"']([^\"'#]+)[\"']"
                                                                                  options:NSRegularExpressionCaseInsensitive
                                                                                    error:nil];
            NSArray<NSTextCheckingResult*>* matches = [regex matchesInString:html options:0 range:NSMakeRange(0, html.length)];
            for (NSTextCheckingResult* m in matches) {
                if (m.numberOfRanges < 2) continue;
                NSString* rawLink = [html substringWithRange:[m rangeAtIndex:1]];
                NSURL* fullUrl = [NSURL URLWithString:rawLink relativeToURL:baseUrl];
                if (!fullUrl || !fullUrl.absoluteString) continue;
                NSString* absStr = fullUrl.absoluteString;
                if ([seenUrls containsObject:absStr]) continue;
                [seenUrls addObject:absStr];

                NSString* ext = [[absStr pathExtension] lowercaseString];
                if ([ext containsString:@"?"]) ext = [[ext componentsSeparatedByString:@"?"] firstObject];

                BOOL isVid = [@[@"mp4", @"mkv", @"webm", @"avi", @"mov", @"flv", @"m3u8", @"mpd"] containsObject:ext];
                BOOL isAud = [@[@"mp3", @"m4a", @"flac", @"wav", @"aac", @"ogg", @"opus"] containsObject:ext];
                BOOL isDoc = [@[@"zip", @"rar", @"7z", @"tar", @"gz", @"pdf", @"dmg", @"pkg", @"iso", @"exe"] containsObject:ext];

                if ((isVid && grabVideo) || (isAud && grabAudio) || (isDoc && grabDocs)) {
                    NSString* fn = [fullUrl lastPathComponent];
                    if (!fn || fn.length == 0 || [fn isEqualToString:@"/"]) fn = @"grabbed_media";
                    NSString* cat = isVid ? @"Video" : (isAud ? @"Audio" : @"Document");
                    [discovered addObject:[NSMutableDictionary dictionaryWithDictionary:@{
                        @"filename": fn,
                        @"url": absStr,
                        @"category": cat,
                        @"selected": @YES
                    }]];
                }
            }
        }

        dispatch_async(dispatch_get_main_queue(), ^{
            [self showGrabberResults:discovered startUrl:targetUrl];
        });
    });
}

- (void)showGrabberResults:(NSMutableArray<NSMutableDictionary*>*)items startUrl:(NSString*)startUrl {
    _grabberDiscoveredItems = items;
    if (items.count == 0) {
        NSAlert* a = [[NSAlert alloc] init];
        a.messageText = @"No Media Found";
        a.informativeText = [NSString stringWithFormat:@"No matching media streams or files were detected at:\n%@", startUrl];
        [a runModal];
        return;
    }

    _grabberResultsWindow = [[NSWindow alloc] initWithContentRect:NSMakeRect(180, 180, 680, 420)
                                                       styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
    _grabberResultsWindow.title = [NSString stringWithFormat:@"Site Grabber Results — %lu files found", (unsigned long)items.count];
    _grabberResultsWindow.releasedWhenClosed = NO;

    NSView* v = _grabberResultsWindow.contentView;

    NSTextField* summary = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 380, 640, 24)];
    summary.stringValue = [NSString stringWithFormat:@"Found %lu files matching your filter criteria on: %@", (unsigned long)items.count, startUrl];
    summary.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    summary.editable = NO;
    summary.bezeled = NO;
    summary.drawsBackground = NO;
    [v addSubview:summary];

    NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(20, 60, 640, 310)];
    scroll.hasVerticalScroller = YES;
    scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    NSTextView* tv = [[NSTextView alloc] initWithFrame:scroll.bounds];
    tv.editable = NO;
    tv.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    NSMutableString* listStr = [NSMutableString string];
    for (size_t i = 0; i < items.count; ++i) {
        [listStr appendFormat:@"[%zu] (%@) %@\n    %@\n\n", i + 1, items[i][@"category"], items[i][@"filename"], items[i][@"url"]];
    }
    tv.string = listStr;
    scroll.documentView = tv;
    [v addSubview:scroll];

    NSButton* addAllBtn = [[NSButton alloc] initWithFrame:NSMakeRect(490, 14, 170, 32)];
    addAllBtn.title = [NSString stringWithFormat:@"Download All (%lu)", (unsigned long)items.count];
    addAllBtn.bezelStyle = NSBezelStyleRounded;
    addAllBtn.target = self;
    addAllBtn.action = @selector(onAddAllGrabbed:);
    [v addSubview:addAllBtn];

    NSButton* closeBtn = [[NSButton alloc] initWithFrame:NSMakeRect(380, 14, 100, 32)];
    closeBtn.title = @"Cancel";
    closeBtn.bezelStyle = NSBezelStyleRounded;
    closeBtn.target = _grabberResultsWindow;
    closeBtn.action = @selector(close);
    [v addSubview:closeBtn];

    [_grabberResultsWindow makeKeyAndOrderFront:nil];
}

- (void)onAddAllGrabbed:(id)sender {
    (void)sender;
    if (_grabberDiscoveredItems && _orchestrator) {
        for (NSDictionary* item in _grabberDiscoveredItems) {
            NSString* u = item[@"url"];
            NSString* fn = item[@"filename"];
            if (u && u.length > 0) {
                _orchestrator->add_download([u UTF8String], [fn UTF8String], "");
            }
        }
        [self refreshDownloads];
    }
    if (_grabberResultsWindow) {
        [_grabberResultsWindow close];
    }
}

- (void)onTableDoubleClicked:(id)sender {
    (void)sender;
    NSInteger row = _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        const auto& dl = _displayedDownloads[row];
        if (dl.status == "completed") {
            std::string full_path = dl.destination_dir + "/" + dl.filename;
            NSString* p = [NSString stringWithUTF8String:full_path.c_str()];
            if ([[NSFileManager defaultManager] fileExistsAtPath:p]) {
                [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:p]];
                return;
            }
        }
        [self openPopoutForDownloadId:dl.id];
    }
}

- (void)onOpenPopoutContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        [self openPopoutForDownloadId:_displayedDownloads[row].id];
    }
}

- (void)onOpenFileContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row < 0 || row >= static_cast<NSInteger>(_displayedDownloads.size())) return;
    const auto& dl = _displayedDownloads[row];
    std::string full_path = dl.destination_dir + "/" + dl.filename;
    NSString* p = [NSString stringWithUTF8String:full_path.c_str()];
    if ([[NSFileManager defaultManager] fileExistsAtPath:p]) {
        [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:p]];
    } else {
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"File Not Available";
        alert.informativeText = [NSString stringWithFormat:@"The file does not exist on disk yet:\n%@", p];
        [alert runModal];
    }
}

- (void)onOpenFolderContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row < 0 || row >= static_cast<NSInteger>(_displayedDownloads.size())) return;
    const auto& dl = _displayedDownloads[row];
    std::string full_path = dl.destination_dir + "/" + dl.filename;
    NSString* p = [NSString stringWithUTF8String:full_path.c_str()];
    if ([[NSFileManager defaultManager] fileExistsAtPath:p]) {
        [[NSWorkspace sharedWorkspace] selectFile:p inFileViewerRootedAtPath:@""];
    } else {
        NSString* dir = [NSString stringWithUTF8String:dl.destination_dir.c_str()];
        if ([[NSFileManager defaultManager] fileExistsAtPath:dir]) {
            [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:dir isDirectory:YES]];
        } else {
            NSString* homeDl = [NSHomeDirectory() stringByAppendingPathComponent:@"Downloads"];
            [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:homeDl isDirectory:YES]];
        }
    }
}

- (void)onOpenFolderClicked {
    NSInteger row = _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        const auto& dl = _displayedDownloads[row];
        std::string full_path = dl.destination_dir + "/" + dl.filename;
        NSString* p = [NSString stringWithUTF8String:full_path.c_str()];
        if ([[NSFileManager defaultManager] fileExistsAtPath:p]) {
            [[NSWorkspace sharedWorkspace] selectFile:p inFileViewerRootedAtPath:@""];
            return;
        } else {
            NSString* dir = [NSString stringWithUTF8String:dl.destination_dir.c_str()];
            if ([[NSFileManager defaultManager] fileExistsAtPath:dir]) {
                [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:dir isDirectory:YES]];
                return;
            }
        }
    }
    NSString* homeDl = [NSHomeDirectory() stringByAppendingPathComponent:@"Downloads"];
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:homeDl isDirectory:YES]];
}

- (void)onResumeContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        _orchestrator->resume_download(_displayedDownloads[row].id);
        [self refreshDownloads];
    }
}

- (void)onPauseContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        _orchestrator->pause_download(_displayedDownloads[row].id);
        [self refreshDownloads];
    }
}

- (void)onDeleteContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        _orchestrator->delete_download(_displayedDownloads[row].id, false);
        [self refreshDownloads];
    }
}

- (void)onDeleteDiskContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row < 0 || row >= static_cast<NSInteger>(_displayedDownloads.size())) return;
    const auto& dl = _displayedDownloads[row];
    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = @"Delete File from Disk";
    alert.informativeText = [NSString stringWithFormat:@"Are you sure you want to permanently delete \"%s\" from disk?", dl.filename.c_str()];
    [alert addButtonWithTitle:@"Delete"];
    [alert addButtonWithTitle:@"Cancel"];
    if ([alert runModal] == NSAlertFirstButtonReturn) {
        _orchestrator->delete_download(dl.id, true);
        [self refreshDownloads];
    }
}

- (void)handleDuplicateDownload:(const turbobond::DownloadRecord&)record reason:(const std::string&)reason {
    [NSApp unhide:nil];
    [NSApp activateIgnoringOtherApps:YES];
    if (reason == "already_downloading") {
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"Download Already Active";
        alert.informativeText = [NSString stringWithFormat:
            @"This file is already downloading:\n\n• File: %s\n• Progress: %.1f%%\n• URL: %s",
            record.filename.c_str(), record.progress, record.source_url.c_str()];
        [alert addButtonWithTitle:@"View Progress"];
        [alert addButtonWithTitle:@"Dismiss"];
        NSModalResponse resp = [alert runModal];
        if (resp == NSAlertFirstButtonReturn) {
            [self openPopoutForDownloadId:record.id];
        }
    } else if (reason == "already_completed") {
        std::string full_path = record.destination_dir + "/" + record.filename;
        NSAlert* alert = [[NSAlert alloc] init];
        alert.messageText = @"Duplicate Download Detected";
        alert.informativeText = [NSString stringWithFormat:
            @"You have already completed downloading this file:\n\n• File: %s\n• Destination: %s\n\nWhat would you like to do?",
            record.filename.c_str(), record.destination_dir.c_str()];
        [alert addButtonWithTitle:@"Show in Finder"];
        [alert addButtonWithTitle:@"Download Again (Replace)"];
        [alert addButtonWithTitle:@"Auto-Rename & Download"];
        [alert addButtonWithTitle:@"Cancel"];

        NSModalResponse resp = [alert runModal];
        if (resp == NSAlertFirstButtonReturn) {
            NSString* p = [NSString stringWithUTF8String:full_path.c_str()];
            [[NSWorkspace sharedWorkspace] selectFile:p inFileViewerRootedAtPath:@""];
        } else if (resp == NSAlertSecondButtonReturn) {
            if (_orchestrator) {
                _orchestrator->restart_download(record.id);
                [self openPopoutForDownloadId:record.id];
                [self refreshDownloads];
            }
        } else if (resp == NSAlertThirdButtonReturn) {
            std::filesystem::path p(record.filename);
            std::string stem = p.stem().string();
            std::string ext = p.extension().string();
            int counter = 1;
            std::string new_name;
            while (true) {
                std::string candidate = stem + " (" + std::to_string(counter) + ")" + ext;
                if (!std::filesystem::exists(record.destination_dir + "/" + candidate)) {
                    new_name = candidate;
                    break;
                }
                counter++;
            }
            if (_orchestrator) {
                _orchestrator->prebuffer_download(record.source_url, new_name, record.destination_dir, record.total_size, true);
                [self refreshDownloads];
            }
        }
    }
}

- (void)onRestartContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        _orchestrator->restart_download(_displayedDownloads[row].id);
        [self refreshDownloads];
    }
}

- (void)onDownloadInBrowserContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        std::string source_url = _displayedDownloads[row].source_url;
        if (!source_url.empty()) {
            _orchestrator->add_bypassed_url(source_url);
            NSString* u = [NSString stringWithUTF8String:source_url.c_str()];
            [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:u]];
            _orchestrator->delete_download(_displayedDownloads[row].id, false);
            [self refreshDownloads];
        }
    }
}

- (void)onCopyUrlContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        NSString* u = [NSString stringWithUTF8String:_displayedDownloads[row].source_url.c_str()];
        [[NSPasteboard generalPasteboard] clearContents];
        [[NSPasteboard generalPasteboard] setString:u forType:NSPasteboardTypeString];
    }
}

- (void)onCopyPathContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row >= 0 && row < static_cast<NSInteger>(_displayedDownloads.size())) {
        std::string full_path = _displayedDownloads[row].destination_dir + "/" + _displayedDownloads[row].filename;
        NSString* p = [NSString stringWithUTF8String:full_path.c_str()];
        [[NSPasteboard generalPasteboard] clearContents];
        [[NSPasteboard generalPasteboard] setString:p forType:NSPasteboardTypeString];
    }
}

- (void)onPropertiesContext {
    NSInteger row = _tableView.clickedRow >= 0 ? _tableView.clickedRow : _tableView.selectedRow;
    if (row < 0 || row >= static_cast<NSInteger>(_displayedDownloads.size())) return;
    const auto& dl = _displayedDownloads[row];

    NSAlert* alert = [[NSAlert alloc] init];
    alert.messageText = [NSString stringWithFormat:@"Download Properties: %s", dl.filename.c_str()];

    double sz_mb = dl.total_size > 0 ? (dl.total_size / (1024.0 * 1024.0)) : 0;
    double dl_mb = dl.downloaded_size / (1024.0 * 1024.0);

    std::string full_path = dl.destination_dir + "/" + dl.filename;
    BOOL fileExists = [[NSFileManager defaultManager] fileExistsAtPath:[NSString stringWithUTF8String:full_path.c_str()]];

    alert.informativeText = [NSString stringWithFormat:
        @"• File Name: %s\n"
        @"• Status: %s\n"
        @"• Total Size: %.2f MB (%lld bytes)\n"
        @"• Downloaded: %.2f MB (%.1f%%)\n"
        @"• Destination: %s\n"
        @"• Source URL: %s\n"
        @"• Created At: %s\n"
        @"• Local File: %@",
        dl.filename.c_str(),
        dl.status.c_str(),
        sz_mb, (long long)dl.total_size,
        dl_mb, dl.progress,
        dl.destination_dir.c_str(),
        dl.source_url.c_str(),
        dl.created_at.c_str(),
        fileExists ? @"Available on Disk" : @"Not Found / In Progress"
    ];

    [alert addButtonWithTitle:@"Close"];
    if (fileExists) {
        [alert addButtonWithTitle:@"Show in Finder"];
        [alert addButtonWithTitle:@"Open File"];
    }

    NSModalResponse resp = [alert runModal];
    if (resp == NSAlertSecondButtonReturn && fileExists) {
        [[NSWorkspace sharedWorkspace] selectFile:[NSString stringWithUTF8String:full_path.c_str()] inFileViewerRootedAtPath:@""];
    } else if (resp == NSAlertThirdButtonReturn && fileExists) {
        [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:full_path.c_str()]]];
    }
}

- (void)openPopoutForDownloadId:(const std::string&)dlId {
    [NSApp unhide:nil];
    [NSApp activateIgnoringOtherApps:YES];

    NSString* key = [NSString stringWithUTF8String:dlId.c_str()];
    if (!key || key.length == 0) return;

    if (!_popoutWindows) {
        _popoutWindows = [NSMutableDictionary dictionary];
    }

    PopoutDownloader* existing = _popoutWindows[key];
    if (existing && existing.window && existing.window.isVisible) {
        [existing.window makeKeyAndOrderFront:nil];
        [existing.window orderFrontRegardless];
        [NSApp activateIgnoringOtherApps:YES];
        return;
    }

    PopoutDownloader* pop = [[PopoutDownloader alloc] initWithDownloadId:dlId orchestrator:_orchestrator];
    _popoutWindows[key] = pop;
    _activePopout = pop;
    [pop showWindow:nil];
    [pop.window makeKeyAndOrderFront:nil];
    [pop.window orderFrontRegardless];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)controlTextDidChange:(NSNotification *)obj {
    NSSearchField* sf = obj.object;
    _searchQuery = sf.stringValue;
    [self refreshDownloads];
}

// MARK: - Table Data Sources
- (NSInteger)numberOfRowsInTableView:(NSTableView*)tableView {
    if (tableView == _sidebarTableView) {
        return _visibleTreeItems.count;
    }
    return _displayedDownloads.size();
}

- (NSTableRowView *)tableView:(NSTableView *)tableView rowViewForRow:(NSInteger)row {
    if (tableView == _sidebarTableView) {
        SidebarRowView* rowView = [tableView makeViewWithIdentifier:@"sidebar_row" owner:self];
        if (!rowView) {
            rowView = [[SidebarRowView alloc] init];
            rowView.identifier = @"sidebar_row";
        }
        return rowView;
    }
    return nil;
}

- (NSView*)tableView:(NSTableView*)tableView viewForTableColumn:(NSTableColumn*)tableColumn row:(NSInteger)row {
    if (tableView == _sidebarTableView) {
        if (row < 0 || row >= static_cast<NSInteger>(_visibleTreeItems.count)) return nil;
        CategoryTreeItem* item = _visibleTreeItems[row];

        SidebarCellView* cell = [tableView makeViewWithIdentifier:@"sidebar_cell" owner:self];
        if (!cell) {
            cell = [[SidebarCellView alloc] initWithFrame:NSMakeRect(0, 0, tableColumn.width, 28)];
            cell.identifier = @"sidebar_cell";

            // Expand/Collapse Chevron button
            NSButton* toggle = [[NSButton alloc] initWithFrame:NSMakeRect(6, 6, 16, 16)];
            toggle.bordered = NO;
            toggle.bezelStyle = NSBezelStyleRegularSquare;
            toggle.imagePosition = NSImageOnly;
            toggle.target = self;
            toggle.action = @selector(onTreeNodeToggle:);
            cell.chevronBtn = toggle;
            [cell addSubview:toggle];

            // Category Icon
            NSImageView* iconView = [[NSImageView alloc] initWithFrame:NSMakeRect(26, 6, 16, 16)];
            iconView.imageScaling = NSImageScaleProportionallyDown;
            iconView.imageAlignment = NSImageAlignCenter;
            cell.catIconView = iconView;
            [cell addSubview:iconView];

            // Category Title
            NSTextField* tf = [[NSTextField alloc] initWithFrame:NSMakeRect(48, 5, tableColumn.width - 84, 18)];
            tf.editable = NO;
            tf.bezeled = NO;
            tf.drawsBackground = NO;
            tf.lineBreakMode = NSLineBreakByTruncatingTail;
            cell.titleLabel = tf;
            cell.textField = tf;
            [cell addSubview:tf];

            // Category Count Pill Badge
            NSTextField* badge = [[NSTextField alloc] initWithFrame:NSMakeRect(tableColumn.width - 34, 5, 26, 18)];
            badge.editable = NO;
            badge.bezeled = NO;
            badge.drawsBackground = YES;
            badge.alignment = NSTextAlignmentCenter;
            badge.font = [NSFont monospacedDigitSystemFontOfSize:10 weight:NSFontWeightBold];
            badge.wantsLayer = YES;
            badge.layer.cornerRadius = 9;
            badge.layer.masksToBounds = YES;
            cell.badgeLabel = badge;
            [cell addSubview:badge];
        }

        CGFloat colW = tableColumn.width;

        // Alignment & Indentation
        if (item.level == 0) {
            if (item.children.count > 0) {
                cell.chevronBtn.hidden = NO;
                cell.chevronBtn.frame = NSMakeRect(6, 6, 16, 16);
                if (@available(macOS 11.0, *)) {
                    NSString* chevronSym = item.isExpanded ? @"chevron.down" : @"chevron.right";
                    NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration configurationWithPointSize:10 weight:NSFontWeightSemibold];
                    cell.chevronBtn.image = [[NSImage imageWithSystemSymbolName:chevronSym accessibilityDescription:@"Toggle"] imageWithSymbolConfiguration:cfg];
                }
            } else {
                cell.chevronBtn.hidden = YES;
            }
            cell.catIconView.frame = NSMakeRect(26, 6, 16, 16);
            cell.titleLabel.frame = NSMakeRect(48, 5, colW - 84, 18);
        } else {
            cell.chevronBtn.hidden = YES;
            cell.catIconView.frame = NSMakeRect(38, 6, 16, 16);
            cell.titleLabel.frame = NSMakeRect(60, 5, colW - 96, 18);
        }

        cell.badgeLabel.frame = NSMakeRect(colW - 34, 5, 26, 18);

        // Category Icon & Color
        NSString* sym = @"folder.fill";
        NSColor* iconColor = [NSColor colorWithRed:0.95 green:0.75 blue:0.15 alpha:1.0];
        if (item.filterId == 0) {
            sym = @"folder.fill";
            iconColor = [NSColor colorWithRed:0.95 green:0.70 blue:0.15 alpha:1.0];
        } else if (item.filterId == 1) { // Compressed
            sym = @"doc.zipper";
            iconColor = [NSColor colorWithRed:0.95 green:0.55 blue:0.10 alpha:1.0];
        } else if (item.filterId == 2) { // Documents
            sym = @"doc.text.fill";
            iconColor = [NSColor colorWithRed:0.15 green:0.55 blue:0.95 alpha:1.0];
        } else if (item.filterId == 3) { // Audio
            sym = @"music.note";
            iconColor = [NSColor colorWithRed:0.65 green:0.35 blue:0.95 alpha:1.0];
        } else if (item.filterId == 4) { // Programs
            sym = @"macwindow";
            iconColor = [NSColor colorWithRed:0.05 green:0.70 blue:0.85 alpha:1.0];
        } else if (item.filterId == 5) { // Video
            sym = @"film.fill";
            iconColor = [NSColor colorWithRed:0.95 green:0.25 blue:0.25 alpha:1.0];
        } else if (item.filterId == 6) { // Torrents
            sym = @"arrow.triangle.2.circlepath.circle.fill";
            iconColor = [NSColor colorWithRed:0.10 green:0.75 blue:0.45 alpha:1.0];
        } else if (item.filterId == 100) { // Unfinished
            sym = @"arrow.down.circle.fill";
            iconColor = [NSColor colorWithRed:0.95 green:0.55 blue:0.15 alpha:1.0];
        } else if (item.filterId == 101) { // Finished
            sym = @"checkmark.circle.fill";
            iconColor = [NSColor colorWithRed:0.10 green:0.75 blue:0.40 alpha:1.0];
        } else if (item.filterId == 200) { // Grabber
            sym = @"globe.americas.fill";
            iconColor = [NSColor colorWithRed:0.05 green:0.60 blue:0.90 alpha:1.0];
        } else if (item.filterId == 300) { // Queues
            sym = @"list.bullet.rectangle.portrait.fill";
            iconColor = [NSColor colorWithRed:0.45 green:0.40 blue:0.90 alpha:1.0];
        }

        cell.baseIconColor = iconColor;
        if (@available(macOS 11.0, *)) {
            NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration configurationWithPointSize:14 weight:NSFontWeightMedium];
            NSImage* iconImg = [[NSImage imageWithSystemSymbolName:sym accessibilityDescription:item.name] imageWithSymbolConfiguration:cfg];
            cell.catIconView.image = iconImg;
        }

        cell.titleLabel.stringValue = item.name;

        // Badge count calculation
        int count = 0;
        int fid = item.filterId;
        for (const auto& dl : _allDownloads) {
            if (fid == 0) count++;
            else if (fid == 100 && dl.status != "completed") count++;
            else if (fid == 101 && dl.status == "completed") count++;
            else if (fid >= 1 && fid <= 6 && static_cast<int>(turbobond::Orchestrator::get_category(dl.filename)) == fid) count++;
        }
        cell.badgeLabel.stringValue = [NSString stringWithFormat:@"%d", count];
        cell.toolTip = [NSString stringWithFormat:@"Category: %@ (%d files)", item.name, count];

        // Trigger visual styling update for initial render
        [cell setBackgroundStyle:cell.backgroundStyle];
        return cell;
    }

    // Main Download Table
    if (row < 0 || row >= static_cast<NSInteger>(_displayedDownloads.size())) return nil;
    const auto& dl = _displayedDownloads[row];

    NSString* identifier = tableColumn.identifier;
    NSTableCellView* cell = [tableView makeViewWithIdentifier:identifier owner:self];
    if (!cell) {
        cell = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0, 0, tableColumn.width, 30)];
        cell.identifier = identifier;

        if ([identifier isEqualToString:@"status"]) {
            IDMTableCellProgressBar* prog = [[IDMTableCellProgressBar alloc] initWithFrame:NSMakeRect(4, 5, tableColumn.width - 8, 20)];
            prog.tag = 300;
            [cell addSubview:prog];
        } else if ([identifier isEqualToString:@"name"]) {
            NSImageView* iv = [[NSImageView alloc] initWithFrame:NSMakeRect(4, 7, 16, 16)];
            iv.tag = 101;
            [cell addSubview:iv];

            NSTextField* tf = [[NSTextField alloc] initWithFrame:NSMakeRect(24, 5, tableColumn.width - 28, 20)];
            tf.editable = NO;
            tf.bezeled = NO;
            tf.drawsBackground = NO;
            tf.tag = 100;
            cell.textField = tf;
            [cell addSubview:tf];
        } else {
            NSTextField* tf = [[NSTextField alloc] initWithFrame:NSMakeRect(4, 5, tableColumn.width - 8, 20)];
            tf.editable = NO;
            tf.bezeled = NO;
            tf.drawsBackground = NO;
            tf.tag = 100;
            cell.textField = tf;
            [cell addSubview:tf];
        }
    }

    if ([identifier isEqualToString:@"name"]) {
        NSImageView* iv = [cell viewWithTag:101];
        NSTextField* tf = cell.textField;
        tf.frame = NSMakeRect(24, 5, tableColumn.width - 28, 20);
        tf.stringValue = [NSString stringWithUTF8String:dl.filename.c_str()];
        tf.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
        tf.textColor = [NSColor labelColor];

        NSString* nameTip = [NSString stringWithFormat:@"File: %s\nFolder: %s\nStatus: %s (%.1f%%)",
                             dl.filename.c_str(), dl.destination_dir.c_str(), dl.status.c_str(), dl.progress];
        cell.toolTip = nameTip;
        tf.toolTip = nameTip;

        NSString* ext = [[NSString stringWithUTF8String:dl.filename.c_str()] pathExtension].lowercaseString;
        NSString* sym = @"doc.fill";
        NSColor* iconColor = [NSColor secondaryLabelColor];

        if ([ext isEqualToString:@"mp3"] || [ext isEqualToString:@"wav"] || [ext isEqualToString:@"flac"] || [ext isEqualToString:@"aac"] || [ext isEqualToString:@"m4a"]) {
            sym = @"music.note";
            iconColor = [NSColor colorWithRed:0.65 green:0.35 blue:0.90 alpha:1.0];
        } else if ([ext isEqualToString:@"mp4"] || [ext isEqualToString:@"flv"] || [ext isEqualToString:@"mkv"] || [ext isEqualToString:@"avi"] || [ext isEqualToString:@"mov"] || [ext isEqualToString:@"webm"]) {
            sym = @"film.fill";
            iconColor = [NSColor colorWithRed:0.90 green:0.25 blue:0.25 alpha:1.0];
        } else if ([ext isEqualToString:@"zip"] || [ext isEqualToString:@"rar"] || [ext isEqualToString:@"7z"] || [ext isEqualToString:@"tar"] || [ext isEqualToString:@"gz"] || [ext isEqualToString:@"bin"] || [ext isEqualToString:@"dat"]) {
            sym = @"doc.zipper";
            iconColor = [NSColor colorWithRed:0.90 green:0.65 blue:0.10 alpha:1.0];
        } else if ([ext isEqualToString:@"pdf"] || [ext isEqualToString:@"doc"] || [ext isEqualToString:@"docx"] || [ext isEqualToString:@"txt"]) {
            sym = @"doc.text.fill";
            iconColor = [NSColor colorWithRed:0.20 green:0.55 blue:0.90 alpha:1.0];
        } else if ([ext isEqualToString:@"dmg"] || [ext isEqualToString:@"pkg"] || [ext isEqualToString:@"app"] || [ext isEqualToString:@"exe"]) {
            sym = @"macwindow";
            iconColor = [NSColor colorWithRed:0.10 green:0.65 blue:0.85 alpha:1.0];
        }

        if (@available(macOS 11.0, *)) {
            NSImage* iconImg = [NSImage imageWithSystemSymbolName:sym accessibilityDescription:ext];
            if (@available(macOS 12.0, *)) {
                iconImg = [iconImg imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[iconColor]]];
            }
            iv.image = iconImg;
            iv.contentTintColor = iconColor;
        }
    } else if ([identifier isEqualToString:@"size"]) {
        NSTextField* tf = cell.textField;
        double mb = static_cast<double>(dl.total_size) / (1024.0 * 1024.0);
        tf.stringValue = [NSString stringWithFormat:@"%.2f MB", mb];
        tf.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
        tf.textColor = [NSColor secondaryLabelColor];
        NSString* sizeTip = [NSString stringWithFormat:@"Size: %.2f MB (%lld bytes)\nDownloaded: %.2f MB",
                            mb, dl.total_size, static_cast<double>(dl.downloaded_size) / (1024.0 * 1024.0)];
        cell.toolTip = sizeTip;
        tf.toolTip = sizeTip;
    } else if ([identifier isEqualToString:@"status"]) {
        IDMTableCellProgressBar* prog = [cell viewWithTag:300];
        if (prog) {
            prog.progress = dl.progress;
            if (dl.status == "completed" || (dl.total_size > 0 && dl.downloaded_size >= dl.total_size && dl.status != "paused" && dl.status != "error")) {
                prog.statusText = @"Complete";
            } else if (dl.status == "paused") {
                prog.statusText = [NSString stringWithFormat:@"Paused (%.1f%%)", dl.progress];
            } else if (dl.status == "error") {
                prog.statusText = @"Error";
            } else if (dl.status == "downloading" && (dl.eta.find("Finalizing") != std::string::npos || dl.progress >= 99.8)) {
                prog.statusText = (dl.eta.find("Finalizing") != std::string::npos) ? @"Finalizing..." : [NSString stringWithFormat:@"Assembling... (%.1f%%)", dl.progress];
            } else {
                prog.statusText = [NSString stringWithFormat:@"%.2f%%", dl.progress];
            }
            [prog setNeedsDisplay:YES];
        }
        NSString* statusTip = [NSString stringWithFormat:@"Status: %s\nProgress: %.2f%%\nDownloaded: %.2f MB of %.2f MB",
                              dl.status.c_str(), dl.progress,
                              static_cast<double>(dl.downloaded_size) / (1024.0 * 1024.0),
                              static_cast<double>(dl.total_size) / (1024.0 * 1024.0)];
        cell.toolTip = statusTip;
    } else if ([identifier isEqualToString:@"eta"]) {
        NSTextField* tf = cell.textField;
        if (dl.status == "completed" || (dl.total_size > 0 && dl.downloaded_size >= dl.total_size && dl.status != "paused" && dl.status != "error")) {
            tf.stringValue = @"00:00:00";
        } else {
            tf.stringValue = [NSString stringWithUTF8String:dl.eta.c_str()];
        }
        tf.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
        tf.textColor = [NSColor labelColor];
        NSString* etaTip = [NSString stringWithFormat:@"Estimated Time Remaining: %s", dl.eta.c_str()];
        cell.toolTip = etaTip;
        tf.toolTip = etaTip;
    } else if ([identifier isEqualToString:@"speed"]) {
        NSTextField* tf = cell.textField;
        if (dl.status == "completed" || (dl.total_size > 0 && dl.downloaded_size >= dl.total_size && dl.status != "paused" && dl.status != "error")) {
            tf.stringValue = @"--";
            tf.textColor = [NSColor secondaryLabelColor];
        } else if (dl.status == "downloading" && dl.eta.find("Finalizing") != std::string::npos) {
            tf.stringValue = @"Finalizing...";
            tf.textColor = [NSColor systemBlueColor];
        } else {
            double kb_s = static_cast<double>(dl.speed_bps) / 1024.0;
            if (kb_s >= 1024.0) {
                tf.stringValue = [NSString stringWithFormat:@"%.2f MB/sec", kb_s / 1024.0];
            } else {
                tf.stringValue = [NSString stringWithFormat:@"%.1f KB/sec", kb_s];
            }
            tf.textColor = (dl.speed_bps > 0) ? [NSColor systemGreenColor] : [NSColor secondaryLabelColor];
        }
        tf.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightSemibold];
        NSString* speedTip = [NSString stringWithFormat:@"Current Speed: %s (%lld bytes/sec)", tf.stringValue.UTF8String, dl.speed_bps];
        cell.toolTip = speedTip;
        tf.toolTip = speedTip;
    } else if ([identifier isEqualToString:@"date"]) {
        NSTextField* tf = cell.textField;
        tf.stringValue = [NSString stringWithUTF8String:dl.created_at.c_str()];
        tf.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
        tf.textColor = [NSColor secondaryLabelColor];
        NSString* dateTip = [NSString stringWithFormat:@"Added on: %s", dl.created_at.c_str()];
        cell.toolTip = dateTip;
        tf.toolTip = dateTip;
    } else if ([identifier isEqualToString:@"url"]) {
        NSTextField* tf = cell.textField;
        tf.stringValue = [NSString stringWithUTF8String:dl.source_url.c_str()];
        tf.font = [NSFont systemFontOfSize:10 weight:NSFontWeightRegular];
        tf.textColor = [NSColor secondaryLabelColor];
        NSString* urlTip = [NSString stringWithFormat:@"Source URL:\n%s", dl.source_url.c_str()];
        cell.toolTip = urlTip;
        tf.toolTip = urlTip;
    }

    return cell;
}

- (void)onTreeNodeToggle:(id)sender {
    NSView* v = (NSView*)sender;
    NSInteger row = [_sidebarTableView rowForView:v];
    if (row >= 0 && row < static_cast<NSInteger>(_visibleTreeItems.count)) {
        CategoryTreeItem* item = _visibleTreeItems[row];
        if (item.isParent && item.children.count > 0) {
            item.isExpanded = !item.isExpanded;
            [self rebuildVisibleTree];
            [_sidebarTableView reloadData];
        }
    }
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification {
    if (_isUpdatingSelection) return;
    if (notification.object == _sidebarTableView) {
        NSInteger row = _sidebarTableView.selectedRow;
        if (row >= 0 && row < static_cast<NSInteger>(_visibleTreeItems.count)) {
            _selectedFilter = _visibleTreeItems[row].filterId;
            [self refreshDownloads];
        }
    }
}

// MARK: - NSSplitViewDelegate
- (BOOL)splitView:(NSSplitView *)splitView canCollapseSubview:(NSView *)subview {
    (void)splitView; (void)subview;
    return NO;
}

- (CGFloat)splitView:(NSSplitView *)splitView constrainMinCoordinate:(CGFloat)proposedMinimumPosition ofSubviewAt:(NSInteger)dividerIndex {
    (void)splitView; (void)dividerIndex;
    return 200.0;
}

- (CGFloat)splitView:(NSSplitView *)splitView constrainMaxCoordinate:(CGFloat)proposedMaximumPosition ofSubviewAt:(NSInteger)dividerIndex {
    (void)splitView; (void)dividerIndex;
    return 280.0;
}

- (void)splitView:(NSSplitView *)splitView resizeSubviewsWithOldSize:(NSSize)oldSize {
    (void)oldSize;
    NSRect bounds = splitView.bounds;
    CGFloat dividerThickness = splitView.dividerThickness;
    CGFloat sidebarW = 220.0;
    if (splitView.subviews.count >= 2) {
        NSView* left = splitView.subviews[0];
        NSView* right = splitView.subviews[1];
        if (left.isHidden) {
            right.frame = bounds;
        } else {
            left.frame = NSMakeRect(0, 0, sidebarW, bounds.size.height);
            CGFloat rightW = std::max((CGFloat)300.0, bounds.size.width - sidebarW - dividerThickness);
            right.frame = NSMakeRect(sidebarW + dividerThickness, 0, rightW, bounds.size.height);
        }
    }
}

@end
