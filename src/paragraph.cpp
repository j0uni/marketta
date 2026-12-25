// Inline Markdown can continue on the next line of a paragraph, but the editor
// formats and paints one line at a time. This finds the lines that belong
// together and splits their tokens at the line ends.
#include "editor.h"
#include "preferences.h"
#include "structure.h"

namespace
{
// Longer paragraphs are read line by line, so that typing stays fast.
constexpr int maxLines = 200;
constexpr int maxLength = 16000;

struct Content
{
	QStringView text;
	// Depth of the quotes around it.
	qsizetype quotes = 0;
	bool item = false;
};
Content contentOf(const QString& line)
{
	if (!line.contains('>'))
		return { line };
	const auto item = md::list.match(line);
	const bool quote = item.capturedView(2) == u">";
	const auto quotes = item.capturedView(1).count('>') + int(quote);
	if (!quotes)
		return { line };
	return { QStringView(line).sliced(item.capturedEnd()), quotes, !quote };
}
// Lines that never share a paragraph with another line.
bool alone(QStringView text)
{
	const auto line = text.trimmed();
	if (line.isEmpty())
		return true;
	switch (line.front().unicode())
	{
		case '#':
			return md::header.matchView(text).hasMatch();
		case '-':
		case '*':
		case '_':
			return md::rule.matchView(text).hasMatch();
		case '`':
		case '~':
			return md::marker.matchView(text).hasMatch();
		case '$':
			return line == u"$$";
		case '\\':
			return md::nextState(0, line, {}) > 0;
		case '<':
			// HTML blocks end at an empty line, but they may follow text.
			return preferences().renderHtml && md::htmlBegins(text) > 0;
		case '>':
			return md::quoteFence(text);
		case '!':
			return md::imageLine.matchView(text).hasMatch();
		case '[':
			return line.startsWith(u"[!") || md::isContents(text.toString()) ||
				   md::inlineStart(text.toString()) == text.size();
		case '|':
			return md::tableLine(text.toString());
		default:
			return false;
	}
}
bool continues(const Editor& editor,
			   const QTextBlock& previous,
			   const QTextBlock& block)
{
	if (!previous.isValid() || !block.isValid() ||
		block.blockNumber() <= editor.frontLines || block.length() > maxLength ||
		previous.length() > maxLength)
		return false;
	const auto line = block.text(), above = previous.text();
	const auto now = contentOf(line), before = contentOf(above);
	if (alone(now.text) || alone(before.text) || now.item ||
		now.quotes > before.quotes)
		return false;
	const auto first = now.text.trimmed().front();
	if (!now.quotes && (!first.isLetter() || preferences().fancyLists) &&
		md::listItem(block).hasMatch())
		return false;
	if (first.isLetter())
		return !editor.indentedCode(previous);
	if (md::underlined(before.text, now.text))
		return false;
	// The label of a footnote.
	if (first == '[' && md::inlineStart(line) > 0 && !now.quotes)
		return false;
	return !editor.indentedCode(previous);
}
} // namespace

bool Editor::indentedCode(const QTextBlock& block) const
{
	const auto indented = [](const QString& line)
	{ return line.startsWith("    ") || line.startsWith('\t'); };
	const auto text = block.text();
	if (!indented(text) || text.trimmed().isEmpty() ||
		block.blockNumber() < frontLines || block.previous().userState() > 0)
		return false;
	auto above = block.previous();
	bool gap = !above.isValid() || above.blockNumber() < frontLines;
	for (int i = 0; i < maxLines && above.isValid(); ++i)
	{
		const auto line = above.text();
		if (line.trimmed().isEmpty())
			gap = true;
		else if (md::list.match(line).hasMatch() && !line.trimmed().startsWith('>'))
			// Indented text belongs to the list item above it.
			return false;
		else if (!indented(line))
			return gap || md::header.match(line).hasMatch() ||
				   md::rule.match(line).hasMatch();
		above = above.previous();
	}
	return gap;
}
QTextBlock Editor::paragraphEdge(QTextBlock block, bool down) const
{
	for (int i = 0; i < maxLines && block.isValid(); ++i)
	{
		const auto next = down ? block.next() : block.previous();
		if (!next.isValid() || (!down && next.userState() > 0) ||
			!(down ? continues(*this, block, next)
				   : continues(*this, next, block)))
			break;
		block = next;
	}
	return block;
}
void Editor::forgetInline()
{
	paragraph = {};
}
bool Editor::sharesParagraph(const QTextBlock& block) const
{
	(void)inlineTokens(block);
	return paragraph.lines.size() > 1;
}
const QList<md::InlineToken>& Editor::inlineTokens(const QTextBlock& block) const
{
	const int number = block.blockNumber();
	const int revision = document()->revision();
	if (paragraph.revision == revision && number >= paragraph.first &&
		number < paragraph.first + paragraph.lines.size())
		return paragraph.lines.at(number - paragraph.first);
	if (paragraph.revision != revision)
		paragraph = {};
	paragraph.revision = revision;
	paragraph.lines.clear();
	struct Line
	{
		int start, from, length;
	};
	const bool known =
	  number >= paragraph.longFirst && number <= paragraph.longLast;
	const auto begin = known ? block : paragraphEdge(block, false);
	const auto end = known ? block : paragraphEdge(block, true);
	QList<Line> lines;
	QString text;
	const bool shared = begin != end && end.blockNumber() - begin.blockNumber() <
										  maxLines &&
						end.position() + end.length() - begin.position() <
						  maxLength;
	if (!shared && begin != end)
	{
		paragraph.longFirst = begin.blockNumber();
		paragraph.longLast = end.blockNumber();
	}
	for (auto line = shared ? begin : block; line.isValid();
		 line = line.next())
	{
		const auto source = line.text();
		int from = md::inlineStart(source);
		if (from == 0 && !lines.isEmpty())
			while (from < source.size() && source.at(from).isSpace())
				++from;
		if (!lines.isEmpty())
			text += '\n';
		lines.append({ int(text.size()), from, int(source.size()) - from });
		text += QStringView(source).sliced(from);
		if (!shared || line == end)
			break;
	}
	paragraph.first = shared ? begin.blockNumber() : number;
	paragraph.lines.resize(lines.size());
	const auto tokens = md::inlineTokens(text, 0, references);
	qsizetype first = 0;
	for (const auto& token : tokens)
	{
		while (first + 1 < lines.size() &&
			   lines.at(first + 1).start <= token.start)
			++first;
		const int stop = token.start + token.length;
		for (auto i = first; i < lines.size() && lines.at(i).start < stop; ++i)
		{
			const auto& line = lines.at(i);
			const int from = qMax(token.start, line.start);
			const int to = qMin(stop, line.start + line.length);
			if (to <= from)
				continue;
			auto part = token;
			part.start = from - line.start + line.from;
			part.length = to - from;
			part.left = qBound(0, token.start + token.left - from, to - from);
			part.right = qBound(0, to - (stop - token.right), to - from);
			paragraph.lines[i].append(part);
		}
	}
	return paragraph.lines.at(number - paragraph.first);
}
