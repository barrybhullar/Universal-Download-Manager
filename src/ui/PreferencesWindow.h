#pragma once

#import <Cocoa/Cocoa.h>
#include <memory>
#include "../core/Orchestrator.hpp"

@interface PreferencesWindow : NSWindowController

- (instancetype)initWithOrchestrator:(std::shared_ptr<turbobond::Orchestrator>)orchestrator;

@end
