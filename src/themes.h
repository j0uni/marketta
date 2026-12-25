#pragma once
#include "model.h"

// WCAG contrast between two opaque colors, from 1 to 21.
double contrast(const QColor& a, const QColor& b);
// The color itself when it stands out enough from every background, or else
// the nearest lighter or darker shade that does.
QColor legible(QColor color, const QList<QColor>& backgrounds, double ratio);
inline bool isDark(const Theme& theme)
{
	return theme.paper.lightness() < 128;
}
// The themes added after the first six.
QList<Theme> colorSchemes();
// The index of a theme, or -1.
int themeNamed(const QString& name);
// The theme to use when the system is light or dark.
int systemTheme(bool dark);
