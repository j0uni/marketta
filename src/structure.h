#pragma once
#include "model.h"
#include <QTextBlock>

// Blocks of Markdown that need more than one line to understand: lists with
// letters or Roman numerals, outlines, HTML, and quotes between >>> lines.
namespace md
{
// The mark of an ordered list item. The style is one of MD4C's list styles.
struct ListMark
{
	int value = 1, style = 0;
	QChar delimiter = '.';
	bool parens = false;
	[[nodiscard]] bool sameList(const ListMark& other) const
	{
		return style == other.style && delimiter == other.delimiter &&
			   parens == other.parens;
	}
	// Digits followed by a period or parenthesis, as in every Markdown.
	[[nodiscard]] bool plain() const { return !style && !parens; }
	[[nodiscard]] QString text() const;
	// The mark with the spaces that it needs before the text.
	[[nodiscard]] QString spaced() const;
};
// Reads a mark and the text after it. With a style it continues a list that
// has this style, so v. can be five or a letter.
std::optional<ListMark> readListMark(QStringView text, int style = -1);
// The mark of a line as its list reads it. A # has the number it stands for.
std::optional<ListMark> listMark(const QTextBlock& block);
// As list.match, but without letters and numerals that are only text here.
QRegularExpressionMatch listItem(const QTextBlock& block);
// The marks before the innermost one, with their places in unzoomed pixels.
struct OuterMark
{
	qreal x, width;
	QString text;
};
QList<OuterMark> outerMarks(const QRegularExpressionMatch& item,
							qreal* end = nullptr);
// Whether a line is in a quote between >>> lines, or is one of them.
bool inQuote(const QTextBlock& block);
// Moves an item with the ones inside it one level in or out and gives the
// items their new marks. The lines are those of one list. Returns nothing when
// the list has only plain numbers and bullets.
std::optional<QStringList> shiftItem(const QStringList& lines,
									 int line,
									 bool out);

// The kind of an HTML block that begins on a line as CommonMark numbers them,
// without the last kind, or 0.
int htmlBegins(QStringView line);
bool htmlEnds(int kind, QStringView line);
inline constexpr int maxHtmlBlocks = 500;
QList<Diagram> htmlBlocks(const QString& text, int limit);

// A line that begins or ends a quote.
bool quoteFence(QStringView line);
// Number of the line that ends a quote after a >>> line, or -1.
qsizetype quoteEnd(const QList<QStringView>& lines, qsizetype first);
bool quoteCloses(const QTextBlock& opening);
// The first and last line of each quote.
QList<int> quoteFences(const QString& text);

// Position of the heading or HTML element with this name, or -1.
int anchorPosition(const QString& source, const QString& name);
// Whether the export keeps all elements of a block and it shows something.
bool showsHtml(const QString& source);
} // namespace md
