#include "preferences.h"
#include <QHash>
#include <QRegularExpression>
#include <QSettings>
#include <QVariant>
#include <utility>

namespace
{
// These settings are older than the preferences and keep their names, so that
// the choices of existing users stay.
QString storedName(const QString& key)
{
	static const QStringList older{ "autoSave",
									"autoSaveSeconds",
									"wordsPerMinute",
									"imageFolder",
									"spelling" };
	return older.contains(key) ? key : "preferences/" + key;
}
} // namespace

std::optional<Preferences::Width> Preferences::width(const QString& text)
{
	static const QRegularExpression form(
	  R"(^\s*(\d{1,5}(?:\.\d{1,3})?)\s*(ch|px|%)\s*$)",
	  QRegularExpression::CaseInsensitiveOption);
	const auto match = form.match(text);
	if (!match.hasMatch())
		return std::nullopt;
	const Width result{ match.captured(1).toDouble(),
						match.captured(2).toLower() };
	const auto [low, high] = result.unit == "ch"   ? std::pair(20.0, 500.0)
							 : result.unit == "px" ? std::pair(200.0, 10000.0)
												   : std::pair(20.0, 100.0);
	if (result.value < low || result.value > high)
		return std::nullopt;
	return result;
}
void Preferences::repair()
{
	const Preferences usual;
	fontSize = qBound(minText, fontSize, maxText);
	codeFontSize = qBound(minText, codeFontSize, maxCodeText);
	// A comparison with NaN is false.
	if (!(lineHeight >= minLineHeight && lineHeight <= maxLineHeight))
		lineHeight = usual.lineHeight;
	if (!width(lineWidth))
		lineWidth.clear();
	tabWidth = qBound(1, tabWidth, maxTabWidth);
	autoSaveSeconds = qBound(1, autoSaveSeconds, maxSaveSeconds);
	if (wordsPerMinute < 1 || wordsPerMinute > maxReadingSpeed)
		wordsPerMinute = usual.wordsPerMinute;
	if (trailingNewline < 0 || trailingNewline > 2)
		trailingNewline = usual.trailingNewline;
	searchMaxMegabytes = qBound(1, searchMaxMegabytes, 1024);
}

PreferenceStore& PreferenceStore::instance()
{
	static PreferenceStore store;
	return store;
}
void PreferenceStore::set(const Preferences& next, bool persist)
{
	if (next == current)
		return;
	const auto before = std::exchange(current, next);
	if (persist)
	{
		QSettings settings;
		const Preferences usual;
		QHash<QString, QVariant> defaults;
		Preferences::visit(usual,
						   [&](const char* key, const auto& value)
						   { defaults.insert(key, QVariant(value)); });
		// Values equal to the default are not stored, so defaults can improve.
		Preferences::visit(current,
						   [&](const char* key, const auto& value)
						   {
							   const auto name = storedName(key);
							   if (QVariant(value) == defaults.value(key))
								   settings.remove(name);
							   else
								   settings.setValue(name, value);
						   });
		// load() read these, and the fields above replace them.
		settings.remove("restoreSession");
		settings.remove("copyImages");
	}
	emit changed(before);
}
void PreferenceStore::load()
{
	QSettings settings;
	// Commands that have another name or menu now. Their shortcuts move along.
	static constexpr std::pair<const char*, const char*> moved[]{
		{ "File › Auto Save Interval", "File › Auto Save Delay" },
		{ "File › Export › HTML without styles",
		  "File › Export › HTML Without Styles" },
		{ "File › Export › Plain text", "File › Export › Plain Text" },
		{ "Paragraph › Table › Center", "Paragraph › Table › Align Center" },
		{ "Paragraph › Ordered List", "Paragraph › List › Ordered List" },
		{ "Paragraph › Unordered List", "Paragraph › List › Unordered List" },
		{ "Paragraph › Task List", "Paragraph › List › Task List" },
		{ "Paragraph › Loose List Item", "Paragraph › List › Loose List Item" },
		{ "Paragraph › Toggle Task Status",
		  "Paragraph › List › Toggle Task Status" },
		{ "Paragraph › Indent", "Paragraph › List › Indent" },
		{ "Paragraph › Outdent", "Paragraph › List › Outdent" },
		{ "Paragraph › Block › Duplicate",
		  "Paragraph › Block › Duplicate Block" },
		{ "Paragraph › Block › Delete Paragraph",
		  "Paragraph › Block › Delete Block" },
		{ "Format › Insert Image", "Format › Image › Insert Image" },
		{ "Format › Copy Images Into Image Folder",
		  "Format › Image › Copy Images Into Image Folder" },
		{ "Format › Image Folder", "Format › Image › Image Folder" }
	};
	for (const auto& [before, after] : moved)
	{
		const auto old = QStringLiteral("shortcuts/") + before;
		if (!settings.contains(old))
			continue;
		settings.setValue(QStringLiteral("shortcuts/") + after,
						  settings.value(old));
		settings.remove(old);
	}
	Preferences next;
	Preferences::visit(next,
					   [&]<typename T>(const char* key, T& value)
					   {
						   const auto stored = settings.value(storedName(key));
						   if (stored.isValid() && stored.canConvert<T>())
							   value = stored.value<T>();
					   });
	if (!settings.contains("preferences/startUp") &&
		!settings.value("restoreSession", true).toBool())
		next.startUp = "blank";
	if (!settings.contains("preferences/imageAction") &&
		settings.value("copyImages", false).toBool())
		next.imageAction = "folder";
	next.repair();
	set(next, false);
}
