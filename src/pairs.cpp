// Types the closing half of brackets, quotes and Markdown markers. Nothing is
// remembered between keys: the text around the cursor decides what a key does.
#include "editor.h"
#include "preferences.h"
#include <numeric>

namespace
{
const QString opening = "([{", closing = ")]}", quoteMarks = "\"'", marks = "*_`~=$";

bool word(QChar c)
{
	return c.isLetterOrNumber();
}
int runBefore(const QString& line, int at, QChar c)
{
	int count = 0;
	while (count < at && line.at(at - count - 1) == c)
		++count;
	return count;
}
int runAfter(const QString& line, int at, QChar c)
{
	int count = 0;
	while (at + count < line.size() && line.at(at + count) == c)
		++count;
	return count;
}
bool escaped(const QString& line, int at)
{
	return runBefore(line, at, '\\') % 2 == 1;
}
// The lengths of the runs of this marker before the cursor that nothing closes
// yet. The run that touches the cursor counts as an opening one.
QList<int> openRuns(const QString& line, int from, int at, QChar c)
{
	QList<int> open;
	for (int i = from; i < at;)
	{
		if (line.at(i) != c || escaped(line, i))
		{
			++i;
			continue;
		}
		const int size = qMin(runAfter(line, i, c), at - i);
		// Markers inside words are text, and so are ones between spaces.
		const bool before = i > from && !line.at(i - 1).isSpace();
		const bool after = i + size < line.size() &&
						   !line.at(i + size).isSpace();
		const bool touching = i + size == at;
		if (before && open.contains(size))
			open.remove(open.lastIndexOf(size), open.size() -
												  open.lastIndexOf(size));
		else if (touching || (after && !(before && word(line.at(i - 1)) &&
										 (c == '_' || c == '\''))))
			open.append(size);
		i += size;
	}
	return open;
}
// The innermost of them, or 0.
int unclosed(const QString& line, int from, int at, QChar c)
{
	const auto open = openRuns(line, from, at, c);
	return open.isEmpty() ? 0 : open.last();
}
// Whether the cursor is between backticks or dollar signs.
bool verbatim(const QString& line, int from, int at)
{
	for (const QChar c : { u'`', u'$' })
	{
		const int open = unclosed(line, from, at, c);
		if (!open)
			continue;
		for (int i = at; i < line.size(); ++i)
			if (const int size = runAfter(line, i, c); size)
			{
				if (size == open && !(c == '$' && i > 0 && i > at &&
									  line.at(i - 1).isSpace()))
					return true;
				i += size;
			}
	}
	return false;
}
bool enabled(QChar c)
{
	const auto& wanted = preferences();
	return opening.contains(c) || closing.contains(c) ? wanted.pairBrackets
		   : quoteMarks.contains(c)						 ? wanted.pairQuotes
		   : marks.contains(c)						 ? wanted.pairMarkdown
													 : false;
}
} // namespace

bool Editor::pairable(const QTextBlock& block) const
{
	// Four waves are a fence, or an empty pair that the user is about to fill.
	static const QRegularExpression waves(R"(^\s*~~~~$)");
	return !raw && !isReadOnly() &&
		   (block.userState() <= 0 || waves.match(block.text()).hasMatch()) &&
		   block.previous().userState() <= 0 && block.length() < 16000 &&
		   block.blockNumber() >= frontLines;
}
bool Editor::inVerbatim() const
{
	const auto cursor = textCursor();
	const auto line = cursor.block().text();
	return verbatim(line, md::inlineStart(line), cursor.positionInBlock());
}
bool Editor::pairKey(QChar c)
{
	auto cursor = textCursor();
	const auto block = cursor.block();
	if (!enabled(c) || !pairable(block))
		return false;
	const auto line = block.text();
	const int start = block.position();
	const int from = md::inlineStart(line);
	const auto put = [&](int at)
	{
		cursor.setPosition(start + at);
		setTextCursor(cursor);
	};
	if (cursor.hasSelection())
		return wrapSelection(c);
	const int at = cursor.positionInBlock();
	const auto next = at < line.size() ? line.at(at) : QChar(' ');
	const auto previous = at > 0 ? line.at(at - 1) : QChar(' ');
	const bool code = verbatim(line, from, at);
	const int before = runBefore(line, at, c);
	const int after = runAfter(line, at, c);
	const bool lone = QStringView(line).first(at - before).trimmed().isEmpty();
	if (!code && escaped(line, at))
		return false;
	if (closing.contains(c))
	{
		if (next != c || code)
			return false;
		put(at + 1);
		return true;
	}
	// Characters after which a pair cannot start in the middle of something.
	const auto closes = [&]
	{
		if (quoteMarks.contains(next))
			return QStringView(line).first(at).count(next) % 2 == 1;
		return marks.contains(next) &&
			   unclosed(line, from, at - runBefore(line, at, next), next) +
				   runBefore(line, at, next) >
				 0;
	};
	const bool clear = next.isSpace() || closing.contains(next) ||
					   QStringView(u".,;:!?…").contains(next) || closes();
	const auto insert = [&](const QString& left, const QString& right)
	{
		// Only a grouped step can take in the change of an indent.
		cursor.beginEditBlock();
		cursor.insertText(left + right);
		cursor.endEditBlock();
		put(at + int(left.size()));
		return true;
	};
	if (const auto kind = opening.indexOf(c); kind >= 0)
		return !code && clear && insert(c, closing.at(kind));
	if (quoteMarks.contains(c))
	{
		if (code)
			return false;
		// An apostrophe has letters on both sides, a quote does not.
		int open = 0;
		for (int i = from; i < at; ++i)
			if (line.at(i) == c && !(i > 0 && word(line.at(i - 1)) &&
									 i + 1 < line.size() &&
									 word(line.at(i + 1))))
				++open;
		if (next == c && open % 2)
		{
			put(at + 1);
			return true;
		}
		const bool starts = previous.isSpace() || opening.contains(previous) ||
							(quoteMarks.contains(previous) && previous != c) ||
							QStringView(u"<=*_~-–—/„“”").contains(previous);
		return starts && clear && open % 2 == 0 && insert(c, c);
	}
	if (after && (code || before || !previous.isSpace()))
	{
		// The first or a later character of the closing markers.
		const auto open = openRuns(line, from, at - before, c);
		const int inner = open.isEmpty() ? 0 : open.last();
		const int all = std::accumulate(open.cbegin(), open.cend(), 0);
		if (all && (before + after == inner || before + after == all))
		{
			put(at + 1);
			return true;
		}
	}
	const int open = unclosed(line, from, at, c);
	const bool empty = before && before == after && open == before;
	if (empty)
	{
		// The user goes on with the opening marker.
		cursor.beginEditBlock();
		if (lone && at + after == line.size() && before == (c == '`' ? 1 : 2))
		{
			// Three of these start a fence, draw a line or underline a heading.
			// Four backticks would already be a fence.
			cursor.setPosition(start + at + after, QTextCursor::KeepAnchor);
			cursor.insertText(c);
		}
		else if (before >= (c == '*' || c == '_' ? 3 : c == '`' ? 9 : 2))
		{
			cursor.endEditBlock();
			put(at + 1);
			return true;
		}
		else
			cursor.insertText(QString(2, c));
		cursor.endEditBlock();
		put(at + 1);
		return true;
	}
	if (code || (after && !previous.isSpace()))
		return false;
	if (c == '=')
	{
		// One sign is only a sign. A row of them underlines a heading.
		if (before != 1 || (lone && !block.previous().text().trimmed().isEmpty()))
			return false;
		const auto outer = at > 1 ? line.at(at - 2) : QChar(' ');
		return !word(outer) && clear && insert(c, "==");
	}
	// Two dollar signs alone on a line start a block, so do not type both.
	if (before || word(previous) || !clear || (open && !previous.isSpace()) ||
		(c == '$' && lone && at == line.size()))
		return false;
	return insert(c, c);
}
bool Editor::wrapSelection(QChar c)
{
	auto cursor = textCursor();
	const auto first = document()->findBlock(cursor.selectionStart());
	const auto end = document()->findBlock(cursor.selectionEnd());
	const auto kind = opening.indexOf(c);
	if (closing.contains(c) || !pairable(first) || !pairable(end) ||
		(first != end && marks.contains(c)))
		return false;
	const auto text = cursor.selectedText();
	const int a = cursor.selectionStart(), b = cursor.selectionEnd();
	const auto line = first.text();
	if (verbatim(line, md::inlineStart(line), a - first.position()) ||
		(gridRow(first) &&
		 (first != end || md::cellDelimiters(line) !=
							 md::cellDelimiters(QString(line).replace(
							   a - first.position(), b - a, QString(b - a, 'x'))))))
		return false;
	cursor.insertText(c + text + (kind < 0 ? c : closing.at(kind)));
	cursor.setPosition(a + 1);
	cursor.setPosition(b + 1, QTextCursor::KeepAnchor);
	setTextCursor(cursor);
	return true;
}
bool Editor::unpair()
{
	auto cursor = textCursor();
	const auto block = cursor.block();
	if (cursor.hasSelection() || !pairable(block))
		return false;
	const auto line = block.text();
	const int at = cursor.positionInBlock();
	if (at < 1 || at >= line.size() || escaped(line, at - 1))
		return false;
	const auto c = line.at(at - 1);
	int extra = 1;
	if (!enabled(c) || closing.contains(c))
		return false;
	if (const auto kind = opening.indexOf(c); kind >= 0)
	{
		if (line.at(at) != closing.at(kind))
			return false;
	}
	else
	{
		const int before = runBefore(line, at, c);
		if (runAfter(line, at, c) != before)
			return false;
		if (quoteMarks.contains(c) ? before != 1
							   : unclosed(line, md::inlineStart(line), at, c) !=
								   before)
			return false;
		if (c == '=')
			extra = before;
	}
	cursor.setPosition(block.position() + at - 1);
	cursor.setPosition(block.position() + at + extra, QTextCursor::KeepAnchor);
	cursor.removeSelectedText();
	setTextCursor(cursor);
	return true;
}
// A space or a digit shows that the last marker was not meant to open a pair:
// "* " starts a list and "$5" is a price.
bool Editor::dropPair(QChar typed)
{
	auto cursor = textCursor();
	const auto line = cursor.block().text();
	const int at = cursor.positionInBlock();
	if (cursor.hasSelection() || at < 1 || at >= line.size() ||
		!pairable(cursor.block()))
		return false;
	const auto c = line.at(at - 1);
	const bool fits =
	  typed == ' ' ? marks.contains(c) : typed.isDigit() && (c == '$' || c == '\'');
	const int count = runBefore(line, at, c);
	if (!fits || !enabled(c) || runAfter(line, at, c) != count ||
		(c != '\'' &&
		 unclosed(line, md::inlineStart(line), at, c) != count))
		return false;
	cursor.setPosition(cursor.position() + count, QTextCursor::KeepAnchor);
	cursor.insertText(typed);
	setTextCursor(cursor);
	return true;
}
