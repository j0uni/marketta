// The Themes menu, and following the light or dark mode of the system.
#include "preferences.h"
#include "themes.h"
#include "window.h"
#include <QGuiApplication>
#include <QMenuBar>
#include <QSettings>
#include <QStyleHints>

int Window::initialTheme() const
{
	auto& store = PreferenceStore::instance();
	const QSettings settings;
	const auto scheme = QGuiApplication::styleHints()->colorScheme();
	const bool dark = scheme == Qt::ColorScheme::Dark;
	// Whoever has chosen a theme keeps it. A new user gets the one that suits
	// the system, now and later.
	if (!settings.contains("theme") &&
		!settings.contains("preferences/followSystemTheme"))
	{
		auto next = store.values();
		next.followSystemTheme = true;
		store.set(next);
	}
	if (store.values().followSystemTheme)
		return systemTheme(dark);
	return qBound(0, settings.value("theme").toInt(), int(themes().size() - 1));
}
void Window::buildThemes()
{
	appearance = submenu(menuBar(), QT_TR_NOOP("&Themes"));
	followAction =
	  action(appearance,
			 QT_TR_NOOP("Follow System Theme"),
			 {},
			 [](Window& w)
			 {
				 auto next = preferences();
				 next.followSystemTheme = w.followAction->isChecked();
				 PreferenceStore::instance().set(next, !w.isolated);
			 });
	followAction->setCheckable(true);
	followAction->setChecked(preferences().followSystemTheme);
	appearance->addSeparator();
	const auto light =
	  submenu(appearance, QT_TRANSLATE_NOOP3("", "Light", "themes"));
	const auto dark =
	  submenu(appearance, QT_TRANSLATE_NOOP3("", "Dark", "themes"));
	for (int i = 0; i < themes().size(); ++i)
	{
		const auto& entry = themes().at(i);
		// The menus were one list before, and shortcuts are stored by name.
		const auto before = "shortcuts/Themes › " + entry.name;
		if (QSettings settings; !isolated && settings.contains(before))
		{
			settings.setValue(
			  QStringLiteral("shortcuts/Themes › %1 › %2")
				.arg(isDark(entry) ? "Dark" : "Light", entry.name),
			  settings.value(before));
			settings.remove(before);
		}
		auto item = action(isDark(entry) ? dark : light,
						   Label::name(entry.name),
						   {},
						   [i](Window& w) { w.chooseTheme(i); });
		item->setCheckable(true);
		themeActions.append(item);
	}
	const auto hints = QGuiApplication::styleHints();
	connect(hints,
			&QStyleHints::colorSchemeChanged,
			this,
			[this](Qt::ColorScheme scheme)
			{
				if (preferences().followSystemTheme)
					setTheme(systemTheme(scheme == Qt::ColorScheme::Dark));
			});
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			[this, hints](const Preferences& before)
			{
				const auto& now = preferences();
				followAction->setChecked(now.followSystemTheme);
				if (now.followSystemTheme &&
					(!before.followSystemTheme ||
					 before.lightTheme != now.lightTheme ||
					 before.darkTheme != now.darkTheme))
					setTheme(systemTheme(hints->colorScheme() ==
										 Qt::ColorScheme::Dark));
			});
}
void Window::chooseTheme(int index)
{
	auto next = preferences();
	if (next.followSystemTheme)
	{
		const bool dark = isDark(themes().at(index));
		const auto scheme = QGuiApplication::styleHints()->colorScheme();
		// A theme that suits the system now becomes the one to use for this
		// mode. Any other choice contradicts the system and ends following it.
		if (dark == (scheme == Qt::ColorScheme::Dark))
			(dark ? next.darkTheme : next.lightTheme) = themes().at(index).name;
		else
			next.followSystemTheme = false;
		PreferenceStore::instance().set(next, !isolated);
	}
	setTheme(index);
}
