#pragma once
#include "model.h"

// Colors the common parts of source code, line by line.
namespace code
{
enum class Kind
{
	Comment,
	String,
	Keyword,
	Number,
	Type,
	Meta,
	Added,
	Removed
};
struct Span
{
	int start, length;
	Kind kind;
};
// Number of the language in the first word after a fence. 0 means plain text.
int language(QStringView info);
// Highest value that state can take, for comments and strings over many lines.
inline constexpr int maxState = 15;
QList<Span> spans(int language, const QString& line, int& state);
QColor color(Kind kind, const Theme& theme);
} // namespace code
