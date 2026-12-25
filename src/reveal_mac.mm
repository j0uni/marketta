#include "reveal.h"
#import <AppKit/AppKit.h>

void revealInFileManager(const QString& path)
{
	@autoreleasepool
	{
		[NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[
			[NSURL fileURLWithPath:path.toNSString()]
		]];
	}
}
