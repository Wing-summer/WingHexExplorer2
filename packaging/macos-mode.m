// Copyright (C) 2026 WingSummer
// SPDX-License-Identifier: AGPL-3.0-only

#import <AppKit/AppKit.h>

@interface ModeEntry : NSObject <NSApplicationDelegate>
@property(nonatomic, copy) NSArray<NSString *> *files;
@property(nonatomic) BOOL launching;
- (void)openTarget;
@end

@implementation ModeEntry

- (void)application:(NSApplication *)application
           openFiles:(NSArray<NSString *> *)files {
    self.files = [self.files arrayByAddingObjectsFromArray:files];
    [application replyToOpenOrPrint:NSApplicationDelegateReplySuccess];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    dispatch_async(dispatch_get_main_queue(), ^{
        [self openTarget];
    });
}

- (void)openTarget {
    if (self.launching) {
        return;
    }

    NSBundle *bundle = NSBundle.mainBundle;
    NSString *mode = [bundle objectForInfoDictionaryKey:@"WingHexMode"];
    if (!([mode isEqualToString:@"--diff"] ||
          [mode isEqualToString:@"--script"])) {
        [NSApp terminate:nil];
        return;
    }

    NSURL *directory = bundle.bundleURL.URLByDeletingLastPathComponent;
    NSURL *target = [directory URLByAppendingPathComponent:@"WingHexExplorer2.app"
                                                isDirectory:YES];
    NSWorkspaceOpenConfiguration *configuration =
        NSWorkspaceOpenConfiguration.configuration;
    configuration.createsNewApplicationInstance = YES;
    NSMutableArray<NSString *> *arguments =
        [NSMutableArray arrayWithObject:mode];
    if (self.files.count > 0) {
        [arguments addObject:@"--"];
        [arguments addObjectsFromArray:self.files];
        self.files = @[];
    }
    configuration.arguments = arguments;

    self.launching = YES;
    [NSWorkspace.sharedWorkspace
        openApplicationAtURL:target
                configuration:configuration
            completionHandler:^(NSRunningApplication *application,
                                NSError *error) {
                (void)application;
                dispatch_async(dispatch_get_main_queue(), ^{
                    self.launching = NO;
                    if (error != nil) {
                        [[NSAlert alertWithError:error] runModal];
                    }
                    if (self.files.count > 0) {
                        [self openTarget];
                    } else {
                        [NSApp terminate:nil];
                    }
                });
            }];
}

@end

int main(void) {
    @autoreleasepool {
        NSApplication *application = NSApplication.sharedApplication;
        [application setActivationPolicy:NSApplicationActivationPolicyAccessory];
        __attribute__((objc_precise_lifetime)) ModeEntry *delegate =
            [[ModeEntry alloc] init];
        delegate.files = @[];
        application.delegate = delegate;
        [application run];
    }
    return 0;
}
