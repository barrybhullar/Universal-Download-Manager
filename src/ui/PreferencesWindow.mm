#import "PreferencesWindow.h"

@implementation PreferencesWindow {
    std::shared_ptr<turbobond::Orchestrator> _orchestrator;
    NSTextField* _folderField;
    NSPopUpButton* _connPopup;
    NSButton* _suggestFolderCheck;
    NSButton* _retryFailedCheck;
    NSButton* _removeCompletedCheck;
    NSTextField* _fileTypesField;
    NSTabView* _tabView;
}

- (instancetype)initWithOrchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator {
    NSRect frame = NSMakeRect(240, 240, 560, 390);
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

    // Tab View (IDM style multi-tab options)
    _tabView = [[NSTabView alloc] initWithFrame:NSMakeRect(16, 60, 528, 310)];
    _tabView.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;

    // TAB 1: General
    NSTabViewItem* tabGeneral = [[NSTabViewItem alloc] initWithIdentifier:@"general"];
    tabGeneral.label = @"General";
    NSView* viewGeneral = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* genHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 220, 480, 20)];
    genHeader.stringValue = @"⚡ Browser Integration & Capture";
    genHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    genHeader.editable = NO;
    genHeader.bezeled = NO;
    genHeader.drawsBackground = NO;
    [viewGeneral addSubview:genHeader];

    NSButton* clipCheck = [NSButton checkboxWithTitle:@"Monitor clipboard for downloadable media URLs"
                                               target:nil
                                               action:nil];
    clipCheck.frame = NSMakeRect(20, 180, 480, 22);
    clipCheck.state = NSControlStateValueOn;
    [viewGeneral addSubview:clipCheck];

    NSButton* extCheck = [NSButton checkboxWithTitle:@"Capture media from UDM Chrome & Safari Extensions"
                                              target:nil
                                              action:nil];
    extCheck.frame = NSMakeRect(20, 145, 480, 22);
    extCheck.state = NSControlStateValueOn;
    [viewGeneral addSubview:extCheck];

    tabGeneral.view = viewGeneral;
    [_tabView addTabViewItem:tabGeneral];

    // TAB 2: Connection & Bonding
    NSTabViewItem* tabConn = [[NSTabViewItem alloc] initWithIdentifier:@"connection"];
    tabConn.label = @"Connection & Bonding";
    NSView* viewConn = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* connHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 220, 480, 20)];
    connHeader.stringValue = @"⚡ Multi-NIC Bonded Streams (Acceleration)";
    connHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    connHeader.editable = NO;
    connHeader.bezeled = NO;
    connHeader.drawsBackground = NO;
    [viewConn addSubview:connHeader];

    NSTextField* connLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 180, 220, 22)];
    connLabel.stringValue = @"Max Connections Per Download:";
    connLabel.font = [NSFont systemFontOfSize:12 weight:NSFontWeightMedium];
    connLabel.editable = NO;
    connLabel.bezeled = NO;
    connLabel.drawsBackground = NO;
    [viewConn addSubview:connLabel];

    _connPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(240, 178, 220, 26) pullsDown:NO];
    [_connPopup addItemsWithTitles:@[@"Auto (Adaptive Bonding)", @"4 Streams", @"8 Streams", @"16 Streams", @"32 Streams"]];
    switch (settings.max_connections) {
        case 4: [_connPopup selectItemAtIndex:1]; break;
        case 8: [_connPopup selectItemAtIndex:2]; break;
        case 16: [_connPopup selectItemAtIndex:3]; break;
        case 32: [_connPopup selectItemAtIndex:4]; break;
        default: [_connPopup selectItemAtIndex:0]; break;
    }
    [viewConn addSubview:_connPopup];

    // Detected Adapters
    auto adapters = _orchestrator->get_adapters();
    NSMutableString* adapterStr = [NSMutableString stringWithString:@"Active Bonded Network Adapters:\n"];
    if (adapters.empty()) {
        [adapterStr appendString:@"• Default System Gateway"];
    } else {
        for (const auto& a : adapters) {
            [adapterStr appendFormat:@"• %s (%s) — IP: %s\n", a.name.c_str(), a.type.c_str(), a.ip.c_str()];
        }
    }

    NSTextField* ifaceLabel = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 75, 480, 85)];
    ifaceLabel.stringValue = adapterStr;
    ifaceLabel.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    ifaceLabel.textColor = [NSColor secondaryLabelColor];
    ifaceLabel.editable = NO;
    ifaceLabel.bezeled = NO;
    ifaceLabel.drawsBackground = NO;
    [viewConn addSubview:ifaceLabel];

    tabConn.view = viewConn;
    [_tabView addTabViewItem:tabConn];

    // TAB 3: Save To / Folders
    NSTabViewItem* tabSave = [[NSTabViewItem alloc] initWithIdentifier:@"saveto"];
    tabSave.label = @"Save To";
    NSView* viewSave = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* saveHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 220, 480, 20)];
    saveHeader.stringValue = @"📁 Default Download Directory";
    saveHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    saveHeader.editable = NO;
    saveHeader.bezeled = NO;
    saveHeader.drawsBackground = NO;
    [viewSave addSubview:saveHeader];

    _folderField = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 180, 360, 24)];
    _folderField.stringValue = [NSString stringWithUTF8String:settings.default_download_dir.c_str()];
    _folderField.editable = NO;
    [viewSave addSubview:_folderField];

    NSButton* browseBtn = [[NSButton alloc] initWithFrame:NSMakeRect(390, 176, 110, 32)];
    browseBtn.title = @"Choose...";
    browseBtn.bezelStyle = NSBezelStyleRounded;
    browseBtn.target = self;
    browseBtn.action = @selector(onBrowseClicked);
    [viewSave addSubview:browseBtn];

    _suggestFolderCheck = [NSButton checkboxWithTitle:@"Automatically categorize into subfolders (Video, Music, Documents, etc.)"
                                               target:nil
                                               action:nil];
    _suggestFolderCheck.frame = NSMakeRect(20, 135, 480, 22);
    _suggestFolderCheck.state = settings.auto_suggest_folder ? NSControlStateValueOn : NSControlStateValueOff;
    [viewSave addSubview:_suggestFolderCheck];

    NSTextField* catHint = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 50, 480, 70)];
    catHint.stringValue = @"Auto-Categorization Rules:\n• Videos (.mp4, .mkv, .webm) ➔ Video/\n• Audio (.mp3, .wav, .flac) ➔ Music/\n• Archives (.zip, .rar, .7z) ➔ Compressed/\n• Documents (.pdf, .doc, .txt) ➔ Documents/";
    catHint.font = [NSFont systemFontOfSize:11 weight:NSFontWeightRegular];
    catHint.textColor = [NSColor secondaryLabelColor];
    catHint.editable = NO;
    catHint.bezeled = NO;
    catHint.drawsBackground = NO;
    [viewSave addSubview:catHint];

    tabSave.view = viewSave;
    [_tabView addTabViewItem:tabSave];

    // TAB 4: Automation
    NSTabViewItem* tabAuto = [[NSTabViewItem alloc] initWithIdentifier:@"automation"];
    tabAuto.label = @"Downloads";
    NSView* viewAuto = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* autoHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 220, 480, 20)];
    autoHeader.stringValue = @"⚙ Automation & Queue Rules";
    autoHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    autoHeader.editable = NO;
    autoHeader.bezeled = NO;
    autoHeader.drawsBackground = NO;
    [viewAuto addSubview:autoHeader];

    _retryFailedCheck = [NSButton checkboxWithTitle:@"Automatically retry interrupted downloads upon network reconnect"
                                             target:nil
                                             action:nil];
    _retryFailedCheck.frame = NSMakeRect(20, 175, 480, 22);
    _retryFailedCheck.state = settings.auto_retry_failed ? NSControlStateValueOn : NSControlStateValueOff;
    [viewAuto addSubview:_retryFailedCheck];

    _removeCompletedCheck = [NSButton checkboxWithTitle:@"Automatically clear completed tasks from the active download list"
                                                 target:nil
                                                 action:nil];
    _removeCompletedCheck.frame = NSMakeRect(20, 140, 480, 22);
    _removeCompletedCheck.state = settings.auto_remove_completed ? NSControlStateValueOn : NSControlStateValueOff;
    [viewAuto addSubview:_removeCompletedCheck];

    tabAuto.view = viewAuto;
    [_tabView addTabViewItem:tabAuto];

    // TAB 5: File Types
    NSTabViewItem* tabTypes = [[NSTabViewItem alloc] initWithIdentifier:@"filetypes"];
    tabTypes.label = @"File Types";
    NSView* viewTypes = [[NSView alloc] initWithFrame:_tabView.bounds];

    NSTextField* typesHeader = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 220, 480, 20)];
    typesHeader.stringValue = @"⚡ Automatically Capture Files from Browser";
    typesHeader.font = [NSFont systemFontOfSize:13 weight:NSFontWeightBold];
    typesHeader.editable = NO;
    typesHeader.bezeled = NO;
    typesHeader.drawsBackground = NO;
    [viewTypes addSubview:typesHeader];

    NSTextField* typesDesc = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 165, 480, 50)];
    typesDesc.stringValue = @"UDM will automatically take over downloads from Chrome, Brave, Edge & Safari for the following file extensions (space-separated):";
    typesDesc.font = [NSFont systemFontOfSize:12 weight:NSFontWeightRegular];
    typesDesc.textColor = [NSColor secondaryLabelColor];
    typesDesc.editable = NO;
    typesDesc.bezeled = NO;
    typesDesc.drawsBackground = NO;
    [viewTypes addSubview:typesDesc];

    _fileTypesField = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 95, 480, 65)];
    _fileTypesField.stringValue = [NSString stringWithUTF8String:settings.capture_file_types.c_str()];
    _fileTypesField.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightMedium];
    [viewTypes addSubview:_fileTypesField];

    NSButton* resetBtn = [[NSButton alloc] initWithFrame:NSMakeRect(20, 55, 140, 30)];
    resetBtn.title = @"Reset to Default";
    resetBtn.bezelStyle = NSBezelStyleRounded;
    resetBtn.target = self;
    resetBtn.action = @selector(onResetFileTypesClicked);
    [viewTypes addSubview:resetBtn];

    tabTypes.view = viewTypes;
    [_tabView addTabViewItem:tabTypes];

    [window.contentView addSubview:_tabView];

    // Bottom Action Buttons
    NSButton* saveBtn = [[NSButton alloc] initWithFrame:NSMakeRect(430, 16, 100, 32)];
    saveBtn.title = @"OK";
    saveBtn.bezelStyle = NSBezelStyleRounded;
    saveBtn.target = self;
    saveBtn.action = @selector(onSaveClicked);
    saveBtn.keyEquivalent = @"\r";
    [window.contentView addSubview:saveBtn];

    NSButton* cancelBtn = [[NSButton alloc] initWithFrame:NSMakeRect(320, 16, 100, 32)];
    cancelBtn.title = @"Cancel";
    cancelBtn.bezelStyle = NSBezelStyleRounded;
    cancelBtn.target = self;
    cancelBtn.action = @selector(onCancelClicked);
    [window.contentView addSubview:cancelBtn];
}

- (void)onResetFileTypesClicked {
    _fileTypesField.stringValue = @"EXE ZIP RAR 7Z DMG ISO TAR GZ PKG BIN APK MSI PDF DOC DOCX XLS XLSX PPT PPTX TORRENT";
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
    if (_fileTypesField) {
        s.capture_file_types = std::string([_fileTypesField.stringValue UTF8String]);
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
