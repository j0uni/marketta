#pragma once
#include <QHash>
#include <QString>

// The names that TeX math gives to characters, and shorthands for longer TeX.
namespace tex
{
enum class Face
{
	Main,
	Bold,
	Italic,
	Symbols,
	Size1,
	Size2,
	Size3,
	Size4,
	Calligraphic,
	Fraktur,
	Sans,
	Mono
};
// The classes decide the space between neighbors.
enum class Class
{
	Ordinary,
	Operator,
	Binary,
	Relation,
	Opening,
	Closing,
	Punctuation,
	Inner,
	Space
};
struct Symbol
{
	char32_t code;
	Class kind;
	Face face = Face::Main;
};
const QHash<QString, Symbol>& symbols();
// The symbol for a character typed as such, or nothing.
const Symbol* symbolFor(char32_t code);
// The command for a character that is composed of others, such as ≠.
QString commandFor(char32_t code);
const QHash<QString, char32_t>& bigOperators();
// The character of a delimiter that \left and \big accept, or 0.
char32_t delimiterCode(const QString& token);
// Commands that stand for other TeX, with #1 to #9 for their arguments.
const QHash<QString, QString>& shorthands();
} // namespace tex
