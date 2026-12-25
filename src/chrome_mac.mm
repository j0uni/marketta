#include "chrome.h"
#import <AppKit/AppKit.h>
#include <QGuiApplication>
#include <QWidget>

namespace chrome
{
bool motion()
{
	return ![NSWorkspace sharedWorkspace].accessibilityDisplayShouldReduceMotion;
}
void matchTitleBar(QWidget& window, const Theme& theme)
{
	if (QGuiApplication::platformName() != "cocoa" || !window.isWindow() ||
		!window.testAttribute(Qt::WA_WState_Created))
		return;
	NSWindow* native =
	  ((__bridge NSView*)reinterpret_cast<void*>(window.winId())).window;
	native.appearance = [NSAppearance
	  appearanceNamed:theme.paper.lightness() < 128 ? NSAppearanceNameDarkAqua
													: NSAppearanceNameAqua];
}
} // namespace chrome
