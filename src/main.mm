#import <Cocoa/Cocoa.h>
#include <memory>
#include <iostream>
#include "core/Orchestrator.hpp"
#include "net/ExtensionBridge.hpp"
#import "ui/MainWindow.h"

@interface AppDelegate : NSObject <NSApplicationDelegate>
@end

@implementation AppDelegate {
    std::shared_ptr<turbobond::Orchestrator> _orchestrator;
    std::unique_ptr<turbobond::ExtensionBridge> _bridge;
    MainWindowController* _mainController;
}

- (void)applicationDidFinishLaunching:(NSNotification *)aNotification {
    // Locate application support directory for SQLite database
    NSArray *paths = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES);
    NSString *appSupportDir = [[paths firstObject] stringByAppendingPathComponent:@"UDM"];
    [[NSFileManager defaultManager] createDirectoryAtPath:appSupportDir withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *dbPath = [appSupportDir stringByAppendingPathComponent:@"udm.db"];

    // Auto-migrate from TurboBond database if existing
    NSString *oldDbPath = [[[paths firstObject] stringByAppendingPathComponent:@"TurboBond"] stringByAppendingPathComponent:@"turbobond.db"];
    if (![[NSFileManager defaultManager] fileExistsAtPath:dbPath] && [[NSFileManager defaultManager] fileExistsAtPath:oldDbPath]) {
        [[NSFileManager defaultManager] copyItemAtPath:oldDbPath toPath:dbPath error:nil];
    }

    std::cout << "[UDM] Initializing database at: " << [dbPath UTF8String] << std::endl;

    // Initialize core orchestrator
    _orchestrator = std::make_shared<turbobond::Orchestrator>(std::string([dbPath UTF8String]));
    if (!_orchestrator->init()) {
        std::cerr << "[CRITICAL] Failed to initialize Orchestrator" << std::endl;
    }

    // Launch extension bridge on 41785
    _bridge = std::make_unique<turbobond::ExtensionBridge>(_orchestrator, 41785);
    _bridge->start();

    // Launch native macOS window
    _mainController = [[MainWindowController alloc] initWithOrchestrator:_orchestrator];
    [_mainController registerCallbacks];
    [_mainController showWindow:nil];
    [_mainController.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    return NO;
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    if (_bridge) {
        _bridge->stop();
    }
}

@end

int main(int argc, const char * argv[]) {
    (void)argc;
    (void)argv;
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];

        AppDelegate *delegate = [[AppDelegate alloc] init];
        [app setDelegate:delegate];
        [app run];
    }
    return 0;
}
