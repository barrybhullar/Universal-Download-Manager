#import <Cocoa/Cocoa.h>
#include <memory>
#include <iostream>
#include <filesystem>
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

- (BOOL)applicationShouldHandleReopen:(NSApplication *)sender hasVisibleWindows:(BOOL)flag {
    if (_mainController) {
        [_mainController showMainWindow];
    }
    return YES;
}

- (BOOL)application:(NSApplication *)sender openFile:(NSString *)filename {
    if (!filename) return NO;
    if ([[filename pathExtension].lowercaseString isEqualToString:@"torrent"]) {
        if (_orchestrator) {
            std::string id = _orchestrator->add_torrent_file([filename UTF8String]);
            if (_mainController) {
                [_mainController showMainWindow];
                [_mainController refreshDownloads];
            }
            return !id.empty();
        }
    }
    return NO;
}

- (void)application:(NSApplication *)application openFiles:(NSArray<NSString *> *)filenames {
    for (NSString* fn in filenames) {
        [self application:application openFile:fn];
    }
}

- (void)application:(NSApplication *)application openURLs:(NSArray<NSURL *> *)urls {
    for (NSURL* url in urls) {
        if ([url.scheme.lowercaseString isEqualToString:@"magnet"]) {
            if (_orchestrator) {
                _orchestrator->add_magnet([url.absoluteString UTF8String]);
                if (_mainController) {
                    [_mainController showMainWindow];
                    [_mainController refreshDownloads];
                }
            }
        } else if (url.isFileURL) {
            [self application:application openFile:url.path];
        }
    }
}

- (void)applicationWillTerminate:(NSNotification *)notification {
    if (_bridge) {
        _bridge->stop();
    }
}

@end

int main(int argc, const char * argv[]) {
    bool headless = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--headless" || std::string(argv[i]) == "-d" || std::string(argv[i]) == "daemon") {
            headless = true;
            break;
        }
    }

    if (headless) {
        std::cout << "[UDM Daemon] Running in headless mode on 127.0.0.1:41785" << std::endl;
        const char* home = getenv("HOME");
        std::string app_support = home ? (std::string(home) + "/Library/Application Support/UDM") : ".";
        std::error_code ec;
        std::filesystem::create_directories(app_support, ec);
        std::string db_path = app_support + "/udm.db";
        auto orchestrator = std::make_shared<turbobond::Orchestrator>(db_path);
        if (!orchestrator->init()) {
            std::cerr << "[CRITICAL] Failed to initialize Orchestrator" << std::endl;
            return 1;
        }
        auto bridge = std::make_unique<turbobond::ExtensionBridge>(orchestrator, 41785);
        if (!bridge->start()) {
            std::cerr << "[CRITICAL] Failed to start ExtensionBridge on 41785" << std::endl;
            return 1;
        }
        std::cout << "[UDM Daemon] Ready and listening on http://127.0.0.1:41785" << std::endl;
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        return 0;
    }

    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];

        AppDelegate *delegate = [[AppDelegate alloc] init];
        [app setDelegate:delegate];
        [app run];
    }
    return 0;
}
