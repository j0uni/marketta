#include "openwith.h"
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <atomic>

namespace
{
// Other apps can give these endings types of their own.
NSSet<UTType*>* markdownTypes()
{
	auto types = [NSMutableSet<UTType*> set];
	for (NSString* ending in @[ @"md", @"markdown", @"mdown" ])
		if (UTType* type = [UTType typeWithFilenameExtension:ending])
			[types addObject:type];
	return types;
}
} // namespace

MarkdownHandler MarkdownHandler::system()
{
	MarkdownHandler result;
	result.available = []
	{
		// Only an app bundle can be registered, and tests are none.
		if (@available(macOS 12.0, *))
			return QGuiApplication::platformName() == "cocoa" &&
				   NSBundle.mainBundle.bundleIdentifier != nil &&
				   [NSBundle.mainBundle.bundlePath hasSuffix:@".app"];
		return false;
	};
	result.chosen = []
	{
		@autoreleasepool
		{
			if (@available(macOS 12.0, *))
			{
				NSString* own = NSBundle.mainBundle.bundleIdentifier;
				for (UTType* type in markdownTypes())
				{
					NSURL* app = [NSWorkspace.sharedWorkspace
					  URLForApplicationToOpenContentType:type];
					if (!app || ![[NSBundle bundleWithURL:app].bundleIdentifier
								  isEqualToString:own])
						return false;
				}
				return true;
			}
			return false;
		}
	};
	result.choose = [](const std::function<void(bool)>& done)
	{
		@autoreleasepool
		{
			if (@available(macOS 12.0, *))
			{
				const auto worked = std::make_shared<std::atomic<bool>>(true);
				const auto finish = done;
				auto group = dispatch_group_create();
				for (UTType* type in markdownTypes())
				{
					dispatch_group_enter(group);
					[NSWorkspace.sharedWorkspace
					  setDefaultApplicationAtURL:NSBundle.mainBundle.bundleURL
							   toOpenContentType:type
							   completionHandler:^(NSError* problem) {
								 if (problem)
									 *worked = false;
								 dispatch_group_leave(group);
							   }];
				}
				dispatch_group_notify(group, dispatch_get_main_queue(), ^{
				  finish(*worked);
				});
				return;
			}
			done(false);
		}
	};
	return result;
}
