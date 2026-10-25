#pragma once

#import <Cocoa/Cocoa.h>
#include <memory>
#include <string>
#include "../core/Orchestrator.hpp"

@protocol DownloadConfirmationDelegate <NSObject>
- (void)downloadDidStartWithId:(NSString*)dlId;
- (void)downloadDidSaveLaterWithId:(NSString*)dlId;
- (void)downloadDidCancelWithId:(NSString*)dlId;
@end

@interface DownloadConfirmationDialog : NSWindowController

@property (nonatomic, weak) id<DownloadConfirmationDelegate> delegate;
@property (nonatomic, readonly) std::string downloadId;
@property (nonatomic, readonly) std::string url;

- (instancetype)initWithDownloadId:(const std::string&)downloadId
                               url:(const std::string&)url
                          filename:(const std::string&)filename
                           destDir:(const std::string&)destDir
                      orchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator;

@end
