#pragma once

#import <Cocoa/Cocoa.h>
#include <memory>
#include <string>
#include "../core/Orchestrator.hpp"

@interface PopoutDownloader : NSWindowController

@property (nonatomic, readonly) NSString* downloadId;

- (instancetype)initWithDownloadId:(const std::string&)downloadId orchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator;
- (void)updateProgress;

@end
