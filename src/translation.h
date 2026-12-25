#pragma once
#include <QCoreApplication>
#include <QList>
#include <QString>

// The language of the window. Texts in the code are English and are marked with
// tr(), or with QT_TR_NOOP() where a table or a Label translates them later.
// src/translations/README.md describes the files with the other languages.

// Free functions have no tr() of their own.
inline QString tr(const char* text, const char* comment = nullptr, int n = -1)
{
	return QCoreApplication::translate("Marketta", text, comment, n);
}

// A text in a table, which is translated where it is shown.
struct Marked
{
	const char* text;
	const char* comment = nullptr;
};

// A text together with its English original. Shortcuts are stored under the
// English name of a command, and a search finds both.
struct Label
{
	Label() = default;
	Label(const char* text, const char* comment = nullptr)
	  : english(QString::fromUtf8(text))
	  , shown(tr(text, comment))
	{
	}
	Label(const Marked& text)
	  : Label(text.text, text.comment)
	{
	}
	// Something that has the same name in every language, such as a theme.
	static Label name(const QString& text);
	[[nodiscard]] Label arg(const QString& value) const;
	[[nodiscard]] Label arg(const Label& value) const;
	[[nodiscard]] bool isEmpty() const { return english.isEmpty(); }
	// For a search.
	[[nodiscard]] QString words() const;
	QString english, shown;
};

namespace translation
{
struct Language
{
	QString code, name;
};
// The languages in this build by their own names, sorted by them.
const QList<Language>& languages();
// The language for the wishes of a system, such as de-AT, or English.
QString best(const QStringList& wanted);
// Changes the language of texts that are made from now on, and the format of
// dates and numbers. An empty code follows the system. The path of a
// translation file works too, so that a translator can try it without building.
void use(const QString& code);
// Tests give the contents of a translation file for a code.
void use(const QString& code, const QByteArray& file);
// The code in use.
QString current();
} // namespace translation
