#include "translation.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QTranslator>
#include <algorithm>
#include <array>

namespace
{
// Texts that Qt shows. Its own translations are not part of the program.
[[maybe_unused]] constexpr Marked qtTexts[]{
	//: Button in dialogs
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "OK") },
	//: Button in dialogs
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "Save") },
	//: Button in dialogs
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "Cancel") },
	//: Button in dialogs
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "Close") },
	//: Button in dialogs: closes a note without saving it
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "Discard") },
	//: Button in dialogs on macOS: closes a note without saving it
	{ QT_TRANSLATE_NOOP("QCocoaTheme", "Don't Save") },
	//: Button in dialogs
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "&Yes") },
	//: Button in dialogs
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "&No") },
	//: Button in dialogs
	{ QT_TRANSLATE_NOOP("QPlatformTheme", "Restore Defaults") },
	//: Context menu of a text field
	{ QT_TRANSLATE_NOOP("QLineEdit", "&Undo") },
	//: Context menu of a text field
	{ QT_TRANSLATE_NOOP("QLineEdit", "&Redo") },
	//: Context menu of a text field
	{ QT_TRANSLATE_NOOP("QLineEdit", "Cu&t") },
	//: Context menu of a text field
	{ QT_TRANSLATE_NOOP("QLineEdit", "&Copy") },
	//: Context menu of a text field
	{ QT_TRANSLATE_NOOP("QLineEdit", "&Paste") },
	//: Context menu of a text field
	{ QT_TRANSLATE_NOOP("QLineEdit", "Delete") },
	//: Context menu of a text field
	{ QT_TRANSLATE_NOOP("QLineEdit", "Select All") },
	//: Context menu of a number field
	{ QT_TRANSLATE_NOOP("QAbstractSpinBox", "&Select All") },
	//: Context menu of a number field: makes the number larger
	{ QT_TRANSLATE_NOOP("QAbstractSpinBox", "&Step up") },
	//: Context menu of a number field: makes the number smaller
	{ QT_TRANSLATE_NOOP("QAbstractSpinBox", "Step &down") },
	//: Hint in the field that records a keyboard shortcut
	{ QT_TRANSLATE_NOOP("QKeySequenceEdit", "Press shortcut") },
	//: Tooltip of the cross on a tab
	{ QT_TRANSLATE_NOOP("CloseButton", "Close Tab") },
	//: Read aloud by screen readers: button that shows more tabs
	{ QT_TRANSLATE_NOOP("QTabBar", "Scroll Left") },
	//: Read aloud by screen readers: button that shows more tabs
	{ QT_TRANSLATE_NOOP("QTabBar", "Scroll Right") },
	//: Context menu of a scroll bar
	{ QT_TRANSLATE_NOOP("QScrollBar", "Scroll here") },
	//: Context menu of a scroll bar: go to the start of the text
	{ QT_TRANSLATE_NOOP("QScrollBar", "Top") },
	//: Context menu of a scroll bar: go to the end of the text
	{ QT_TRANSLATE_NOOP("QScrollBar", "Bottom") },
	//: Context menu of a scroll bar
	{ QT_TRANSLATE_NOOP("QScrollBar", "Page up") },
	//: Context menu of a scroll bar
	{ QT_TRANSLATE_NOOP("QScrollBar", "Page down") },
	//: Context menu of a scroll bar
	{ QT_TRANSLATE_NOOP("QScrollBar", "Scroll up") },
	//: Context menu of a scroll bar
	{ QT_TRANSLATE_NOOP("QScrollBar", "Scroll down") },
	//: Application menu of macOS. %1 is Marketta
	{ QT_TRANSLATE_NOOP("MAC_APPLICATION_MENU", "About %1") },
	//: Application menu of macOS
	{ QT_TRANSLATE_NOOP("MAC_APPLICATION_MENU", "Preferences...") },
	//: Application menu of macOS
	{ QT_TRANSLATE_NOOP("MAC_APPLICATION_MENU", "Services") },
	//: Application menu of macOS. %1 is Marketta
	{ QT_TRANSLATE_NOOP("MAC_APPLICATION_MENU", "Hide %1") },
	//: Application menu of macOS
	{ QT_TRANSLATE_NOOP("MAC_APPLICATION_MENU", "Hide Others") },
	//: Application menu of macOS
	{ QT_TRANSLATE_NOOP("MAC_APPLICATION_MENU", "Show All") },
	//: Application menu of macOS. %1 is Marketta
	{ QT_TRANSLATE_NOOP("MAC_APPLICATION_MENU", "Quit %1") },
	//: Error with a file
	{ QT_TRANSLATE_NOOP("QIODevice", "Permission denied") },
	//: Error with a file
	{ QT_TRANSLATE_NOOP("QIODevice", "Too many open files") },
	//: Error with a file
	{ QT_TRANSLATE_NOOP("QIODevice", "No such file or directory") },
	//: Error with a file
	{ QT_TRANSLATE_NOOP("QIODevice", "No space left on device") },
};
// The names on the keys of a keyboard, which differ from the same words in a
// menu.
[[maybe_unused]] constexpr Marked keyNames[]{
	QT_TRANSLATE_NOOP3("QShortcut", "Ctrl", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Shift", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Alt", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Meta", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Space", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Tab", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Backspace", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Return", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Enter", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Del", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Home", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "End", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "PgUp", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "PgDown", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Left", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Right", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Up", "key"),
	QT_TRANSLATE_NOOP3("QShortcut", "Down", "key"),
};

// Which of one, few, many and other a number needs.
QByteArray form(const QString& code, int n)
{
	const auto language = code.section('-', 0, 0);
	if (language == "ja" || language == "ko" || language == "zh" ||
		language == "tr")
		return "other";
	if (language == "pl" || language == "ru")
	{
		const int last = n % 10, two = n % 100;
		if (language == "pl" ? n == 1 : last == 1 && two != 11)
			return "one";
		return last >= 2 && last <= 4 && (two < 12 || two > 14) ? "few"
																: "many";
	}
	if (language == "fr" || language == "pt")
		return n < 2 ? "one" : "other";
	return n == 1 ? "one" : "other";
}

struct Catalog
{
	using Entry = QHash<QByteArray, QString>;
	QString code;
	QHash<std::pair<QByteArray, QByteArray>, Entry> entries;

	// Blocks of lines such as "en: Save", with an empty line between them.
	void read(const QByteArray& file)
	{
		QByteArray text, comment;
		Entry forms;
		const auto keep = [&]
		{
			if (!text.isEmpty() && !forms.isEmpty())
				entries.insert({ text, comment }, forms);
			text.clear();
			comment.clear();
			forms.clear();
		};
		for (const auto& raw : file.split('\n'))
		{
			const auto line = raw.trimmed();
			if (line.isEmpty())
				keep();
			const auto colon = line.indexOf(':');
			if (line.startsWith('#') || colon < 0)
				continue;
			const auto key = line.first(colon);
			const auto value = plain(line.sliced(colon + 1).trimmed());
			if (key == "en")
				text = value;
			else if (key == "context")
				comment = value;
			else if (!value.isEmpty())
				forms.insert(key, QString::fromUtf8(value));
		}
		keep();
	}
	static QByteArray plain(const QByteArray& value)
	{
		QByteArray result;
		for (qsizetype i = 0; i < value.size(); ++i)
			if (value.at(i) == '\\' && i + 1 < value.size())
			{
				++i;
				result += value.at(i) == 'n' ? '\n' : value.at(i);
			}
			else
				result += value.at(i);
		return result;
	}
	[[nodiscard]] QString find(const QByteArray& text,
							   const QByteArray& comment,
							   int n) const
	{
		const auto entry = entries.constFind({ text, comment });
		if (entry == entries.cend())
			return {};
		return entry->value(n < 0 ? "to" : form(code, n));
	}
};

class Texts final : public QTranslator
{
  public:
	using QTranslator::QTranslator;
	[[nodiscard]] bool isEmpty() const override { return false; }
	[[nodiscard]] QString translate(const char* context,
									const char* text,
									const char* comment,
									int n) const override
	{
		// A text means the same wherever it is, so its class does not matter.
		QByteArray about(comment);
		if (qstrcmp(context, "QShortcut") == 0)
			about = "key";
		if (auto found = chosen.find(text, about, n); !found.isNull())
			return found;
		// English has only the forms for numbers. The rest is in the code.
		return n < 0 ? QString{} : english.find(text, about, n);
	}
	Catalog chosen, english;
};

QByteArray contents(const QString& path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
}
QString place(const QString& code)
{
	return ":/translations/" + code + ".txt";
}
Texts& texts()
{
	// The application is the owner, and tests make only one.
	static Texts* const all = []
	{
		auto result = new Texts(QCoreApplication::instance());
		result->english.code = result->chosen.code = "en";
		result->english.read(contents(place("en")));
		QCoreApplication::installTranslator(result);
		return result;
	}();
	return *all;
}
void begin()
{
	texts();
}
} // namespace
// Even without a choice of language, numbers need their English forms.
Q_COREAPP_STARTUP_FUNCTION(begin)

Label Label::name(const QString& text)
{
	Label result;
	result.english = result.shown = text;
	return result;
}
Label Label::arg(const QString& value) const
{
	return arg(name(value));
}
Label Label::arg(const Label& value) const
{
	Label result;
	result.english = english.arg(value.english);
	result.shown = shown.arg(value.shown);
	return result;
}
QString Label::words() const
{
	return shown == english ? english : shown + ' ' + english;
}

namespace translation
{
const QList<Language>& languages()
{
	static const QList<Language> all = []
	{
		static constexpr std::array<std::pair<const char*, const char*>, 14>
		  names{ { { "de", "Deutsch" },
				   { "en", "English" },
				   { "es", "Español" },
				   { "fr", "Français" },
				   { "it", "Italiano" },
				   { "ja", "日本語" },
				   { "ko", "한국어" },
				   { "nl", "Nederlands" },
				   { "pl", "Polski" },
				   { "pt", "Português (Brasil)" },
				   { "ru", "Русский" },
				   { "tr", "Türkçe" },
				   { "zh-CN", "简体中文" },
				   { "zh-TW", "繁體中文" } } };
		QList<Language> result;
		for (const auto& file : QDir(":/translations").entryList({ "*.txt" }))
		{
			const auto code = QFileInfo(file).completeBaseName();
			const auto known = std::ranges::find_if(
			  names, [&](const auto& entry) { return code == entry.first; });
			result.append({ code,
							known == names.end()
							  ? QLocale(code).nativeLanguageName()
							  : QString::fromUtf8(known->second) });
		}
		std::ranges::sort(result,
						  [](const Language& a, const Language& b)
						  { return a.name.localeAwareCompare(b.name) < 0; });
		return result;
	}();
	return all;
}
QString best(const QStringList& wanted)
{
	for (const auto& entry : wanted)
	{
		const auto parts = QString(entry).replace('_', '-').split('-');
		auto code = parts.first().toLower();
		if (code == "zh")
		{
			const auto has = [&](const char* part)
			{
				return parts.contains(QLatin1StringView(part),
									  Qt::CaseInsensitive);
			};
			const bool traditional =
			  has("Hant") ||
			  (!has("Hans") && (has("TW") || has("HK") || has("MO")));
			code = traditional ? "zh-TW" : "zh-CN";
		}
		if (std::ranges::any_of(languages(),
								[&](const Language& known)
								{ return known.code == code; }))
			return code;
	}
	return "en";
}
void use(const QString& code, const QByteArray& file)
{
	auto& all = texts();
	all.chosen = {};
	all.chosen.code = code;
	all.chosen.read(file);
	// Someone who reads English in Finland wants the dates of Finland.
	const auto system = QLocale::system();
	const QLocale own(code);
	QLocale::setDefault(code == "en" || own.language() == QLocale::C ||
							own.language() == system.language()
						  ? system
						  : own);
}
void use(const QString& code)
{
	if (code.endsWith(".txt"))
	{
		use(QFileInfo(code).completeBaseName(), contents(code));
		return;
	}
	// A settings file can name a language that this build does not have.
	const auto wanted =
	  code.isEmpty() ? best(QLocale::system().uiLanguages()) : best({ code });
	use(wanted, contents(place(wanted)));
}
QString current()
{
	return texts().chosen.code;
}
} // namespace translation
