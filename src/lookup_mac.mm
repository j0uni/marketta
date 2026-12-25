#include <QFont>
#include <QGuiApplication>
#include <QWidget>
#import <AppKit/AppKit.h>

// The same panel as Look Up in the menus of other programs.
bool showDefinition(QWidget& window,
					QPoint baseline,
					const QString& text,
					const QFont& font);
bool showDefinition(QWidget& window,
					QPoint baseline,
					const QString& text,
					const QFont& font)
{
	if (QGuiApplication::platformName() != "cocoa")
		return false;
	@autoreleasepool
	{
		auto view = (__bridge NSView*)reinterpret_cast<void*>(window.winId());
		NSFont* face =
		  [NSFont fontWithName:font.family().toNSString()
						  size:CGFloat(font.pixelSize())];
		if (!face)
			face = [NSFont systemFontOfSize:CGFloat(font.pixelSize())];
		auto word = [[NSAttributedString alloc]
		  initWithString:text.toNSString()
			  attributes:@{ NSFontAttributeName : face }];
		[view showDefinitionForAttributedString:word
										atPoint:NSMakePoint(baseline.x(),
															baseline.y())];
	}
	return true;
}
