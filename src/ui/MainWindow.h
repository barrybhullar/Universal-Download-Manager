#pragma once

#import <Cocoa/Cocoa.h>
#include <memory>
#include "../core/Orchestrator.hpp"

#import "DownloadConfirmationDialog.h"

@interface MainWindowController : NSWindowController <NSWindowDelegate, NSTableViewDataSource, NSTableViewDelegate, NSSearchFieldDelegate, NSSplitViewDelegate, DownloadConfirmationDelegate>

- (instancetype)initWithOrchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator;
- (void)registerCallbacks;
- (void)refreshDownloads;
- (void)showConfirmationForDownloadId:(NSString*)downloadId url:(NSString*)url filename:(NSString*)filename destDir:(NSString*)destDir;
- (void)showMainWindow;

@end
