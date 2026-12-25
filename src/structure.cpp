#include "structure.h"
#include "preferences.h"
#include <algorithm>
#include <utility>
extern "C"
{
#include "../third_party/md4c/md4c.h"
}

using namespace Qt::StringLiterals;

namespace
{
constexpr int maxLines = 1000;

QStringView textOf(const QRegularExpressionMatch& item)
{
	return item.capturedView(2);
}
bool fancy(QStringView mark)
{
	return !mark.isEmpty() && mark != u">" &&
		   (mark.front() == '(' || mark.front() == '#' ||
			mark.front().isLetter());
}
int columns(QStringView text)
{
	int result = 0;
	for (const auto c : text)
		result = c == '\t' ? (result / 4 + 1) * 4 : result + 1;
	return result;
}
int indentation(QStringView line)
{
	const auto end = std::find_if(
	  line.begin(), line.end(), [](QChar c) { return !c.isSpace(); });
	return columns(line.first(end - line.begin()));
}
struct Place
{
	// Columns where the mark and the text begin.
	int mark, text;
};
Place placeOf(const QString& line, const QRegularExpressionMatch& item)
{
	return { columns(QStringView(line).first(item.capturedStart(2))),
			 columns(QStringView(line).first(item.capturedEnd(3))) };
}
QString alphabetic(int value, bool upper)
{
	return QChar((upper ? 'A' : 'a') + (value - 1) % 26);
}
QString roman(int value, bool upper)
{
	static const QList<std::pair<int, QString>> parts{
		{ 1000, "m" }, { 900, "cm" }, { 500, "d" }, { 400, "cd" }, { 100, "c" },
		{ 90, "xc" },  { 50, "l" },	  { 40, "xl" }, { 10, "x" },   { 9, "ix" },
		{ 5, "v" },	   { 4, "iv" },	  { 1, "i" }
	};
	QString result;
	value = qBound(1, value, 100000);
	for (const auto& [weight, letters] : parts)
		for (; value >= weight; value -= weight)
			result += letters;
	return upper ? result.toUpper() : result;
}
} // namespace

namespace md
{
const QRegularExpression& ListPattern::pattern()
{
	static const auto build = [](bool letters)
	{
		QString mark = R"([-+*]|\d{1,8}[.)])"_L1;
		if (letters)
		{
			// A capital letter and a period need two spaces, because they are
			// often an initial. So does p. before the number of a page.
			const auto numerals =
			  R"((?=[mdclxvi])m*+(?:cm)?+d?+(?:cd)?+c*+(?:xc)?+l?+(?:xl)?+x*+(?:ix)?+v?+(?:iv)?+i*+)"_L1;
			const QString number = R"((?:\d{1,9}|#|[a-zA-Z]|%1|%2))"_L1;
			const auto body =
			  number.arg(numerals, QString(numerals).toUpper());
			mark += R"(|\(%1\)|(?![A-Z]\.(?: \S))(?!p\. \d)%1[.)])"_L1;
			mark.replace("%1"_L1, body);
		}
		const auto after = R"((?=[ \t]))"_L1;
		return QRegularExpression(
		  R"(^(\s*(?:(?:>|(?:)" + mark + ')' + after +
		  R"()[ \t]*)*)((?:)" + mark + ')' + after +
		  R"(|>)([ \t]*)(\[[ xX]\][ \t]+)?)");
	};
	static const QRegularExpression usual = build(false);
	static const QRegularExpression extended = build(true);
	return preferences().fancyLists ? extended : usual;
}

QString ListMark::text() const
{
	QString body;
	switch (style)
	{
		case MD_LIST_LOWER_ALPHA:
		case MD_LIST_UPPER_ALPHA:
			body = alphabetic(value, style == MD_LIST_UPPER_ALPHA);
			break;
		case MD_LIST_LOWER_ROMAN:
		case MD_LIST_UPPER_ROMAN:
			body = roman(value, style == MD_LIST_UPPER_ROMAN);
			break;
		case MD_LIST_HASH:
			body = '#';
			break;
		default:
			body = QString::number(value);
	}
	return parens ? '(' + body + ')' : body + delimiter;
}
QString ListMark::spaced() const
{
	const auto mark = text();
	const bool initial =
	  mark.size() == 2 && mark.at(1) == '.' && mark.at(0).isUpper();
	return mark + (initial ? "  "_L1 : " "_L1);
}
std::optional<ListMark> readListMark(QStringView text, int style)
{
	const auto bytes = text.first(qMin(text.size(), qsizetype(40))).toLatin1();
	MD_LIST_MARK mark;
	const auto length =
	  md_read_list_mark(bytes.constData(), MD_SIZE(bytes.size()), style, &mark);
	if (!length)
		return std::nullopt;
	return ListMark{ int(mark.value),
					 mark.style,
					 QLatin1Char(mark.delimiter),
					 mark.has_parens != 0 };
}
std::optional<ListMark> listMark(const QTextBlock& block)
{
	const auto line = block.text();
	const auto item = listItem(block);
	if (!item.hasMatch())
		return std::nullopt;
	const auto own = QStringView(line).sliced(item.capturedStart(2));
	if (!preferences().fancyLists)
		return readListMark(own);
	const int column = placeOf(line, item).mark;
	QStringList before;
	auto above = block.previous();
	for (int i = 0; i < maxLines && above.isValid(); ++i, above = above.previous())
	{
		const auto text = above.text();
		if (text.trimmed().isEmpty())
			continue;
		if (lineState(above.userState()) || lineState(above.previous().userState()))
		{
			if (indentation(text) <= column)
				break;
			continue;
		}
		const auto other = list.match(text);
		if (!other.hasMatch())
		{
			const bool ends = above.previous().text().trimmed().isEmpty() ||
							  text.startsWith('#');
			if (ends && indentation(text) <= column)
				break;
			continue;
		}
		const auto place = placeOf(text, other);
		if (place.mark > column)
			continue;
		if (place.mark < column && place.text <= column)
			break;
		before.prepend(text.sliced(other.capturedStart(2)));
	}
	std::optional<ListMark> first;
	int count = 0;
	const auto add = [&](QStringView text)
	{
		auto next = first ? readListMark(text, first->style) : std::nullopt;
		if (!next || !next->sameList(*first))
		{
			next = readListMark(text);
			first = next;
			count = 0;
		}
		else
			++count;
		if (next && text.contains('#') && (next->parens ? text.at(1) : text.at(0)) == '#')
			next->value = first->value + count;
		return next;
	};
	for (const auto& text : std::as_const(before))
		add(text);
	return add(own);
}
QRegularExpressionMatch listItem(const QTextBlock& block)
{
	const auto line = block.text();
	const auto item = list.match(line);
	if (!item.hasMatch() || !preferences().fancyLists || !fancy(textOf(item)))
		return item;
	const auto wrong = QRegularExpressionMatch{};
	auto above = block.previous();
	if (above.isValid() && !above.text().trimmed().isEmpty() &&
		!lineState(above.userState()) &&
		!lineState(above.previous().userState()))
	{
		// Only a list lets such a mark interrupt a paragraph.
		bool allowed = false;
		QString top;
		for (int i = 0; above.isValid() && !allowed; ++i)
		{
			// So many lines with marks are surely a list.
			if (i == 100)
				return item;
			top = above.text();
			if (top.trimmed().isEmpty() || lineState(above.userState()))
				break;
			const auto other = list.match(top);
			allowed = other.hasMatch()
						? !fancy(textOf(other)) && textOf(other) != u">"
						: header.match(top).hasMatch() ||
							rule.match(top).hasMatch();
			above = above.previous();
			if (!above.isValid() || above.text().trimmed().isEmpty() ||
				lineState(above.userState()))
			{
				// Indented text continues an item too.
				allowed = allowed || other.hasMatch() ||
						  indentation(top) > placeOf(line, item).mark + 1;
				break;
			}
		}
		if (!allowed)
			return wrong;
	}
	const auto mark = readListMark(textOf(item));
	if (!mark || mark->value == 1)
		return item;
	// A list inside an item begins at one. Other numbers there are text.
	const auto outer = item.capturedView(1).trimmed();
	if (std::any_of(
		  outer.begin(), outer.end(), [](QChar c) { return c != '>' && !c.isSpace(); }))
		return wrong;
	const int column = placeOf(line, item).mark;
	above = block.previous();
	for (int i = 0; i < maxLines && above.isValid(); ++i, above = above.previous())
	{
		const auto text = above.text();
		if (text.trimmed().isEmpty())
			continue;
		const auto other = list.match(text);
		if (!other.hasMatch())
		{
			if (indentation(text) == 0)
				break;
			continue;
		}
		const auto place = placeOf(text, other);
		if (textOf(other) == u">" || place.mark > column)
			continue;
		return place.text <= column ? wrong : item;
	}
	return item;
}
QList<OuterMark> outerMarks(const QRegularExpressionMatch& item, qreal* end)
{
	QList<OuterMark> result;
	const auto text = item.capturedView(1);
	qreal x = 0;
	for (qsizetype i = 0; i < text.size();)
	{
		if (text.at(i).isSpace())
		{
			x += text.at(i++) == '\t' ? 17 : 4.5;
			continue;
		}
		auto last = i + 1;
		while (text.at(i) != '>' && last < text.size() &&
			   !text.at(last).isSpace())
			++last;
		const auto mark = text.sliced(i, last - i).toString();
		const int width = mark == ">"		 ? 19
						  : mark.size() == 1 ? 30
											 : 10 * int(mark.size()) + 4;
		result.append({ x, qreal(width), mark });
		x += width;
		// One space belongs to the mark.
		i = last + int(last < text.size() && text.at(last).isSpace());
	}
	if (end)
		*end = x;
	return result;
}

namespace
{
struct Item
{
	int line, end;
	int column, contents;
	int depth = 0;
	bool moved = false;
	QStringView outer = {};
	QString mark = {};
	int spaces = 1;
	std::optional<ListMark> number = {};
};
// How each level of an outline is numbered.
ListMark outlineMark(int depth, int value)
{
	static const QList<ListMark> levels{ { 1, MD_LIST_UPPER_ROMAN, '.', false },
										 { 1, MD_LIST_UPPER_ALPHA, '.', false },
										 { 1, MD_LIST_DECIMAL, '.', false },
										 { 1, MD_LIST_LOWER_ALPHA, '.', false },
										 { 1, MD_LIST_LOWER_ROMAN, '.', false },
										 { 1, MD_LIST_DECIMAL, ')', true },
										 { 1, MD_LIST_LOWER_ALPHA, ')', true } };
	auto mark = levels.at(qBound(0, depth, int(levels.size()) - 1));
	mark.value = value;
	return mark;
}
// The items of a list with their depths. Numbers are read in their lists.
QList<Item> itemsOf(const QStringList& lines)
{
	QList<Item> items;
	QList<int> open;
	QHash<int, std::optional<ListMark>> styles;
	for (int i = 0; i < lines.size(); ++i)
	{
		const auto& line = lines.at(i);
		const auto match = list.match(line);
		if (!match.hasMatch() || rule.match(line).hasMatch() ||
			!match.capturedView(1).trimmed().isEmpty() || textOf(match) == u">")
			continue;
		const auto place = placeOf(line, match);
		while (!open.isEmpty() && items.at(open.last()).contents > place.mark)
			open.removeLast();
		if (!items.isEmpty() && open.isEmpty() &&
			place.mark > items.first().column + 3)
			continue;
		Item item{ i, 0, place.mark, place.text, int(open.size()) };
		item.mark = textOf(match).toString();
		item.spaces = int(qMax(qsizetype(1), match.capturedLength(3)));
		const auto text = QStringView(line).sliced(match.capturedStart(2));
		if (item.mark.size() > 1)
		{
			const auto list = styles.value(item.depth);
			item.number =
			  list ? readListMark(text, list->style) : std::nullopt;
			if (!item.number || !item.number->sameList(*list))
				item.number = readListMark(text);
		}
		styles.insert(item.depth, item.number);
		styles.removeIf([&](const auto& entry)
						{ return entry.key() > item.depth; });
		open.append(int(items.size()));
		items.append(item);
	}
	for (int i = 0; i < items.size(); ++i)
		items[i].end =
		  i + 1 < items.size() ? items.at(i + 1).line : int(lines.size());
	return items;
}
} // namespace

std::optional<QStringList> shiftItem(const QStringList& lines,
									 int line,
									 bool out)
{
	auto items = itemsOf(lines);
	qsizetype at = -1;
	for (qsizetype i = 0; i < items.size() && items.at(i).line <= line; ++i)
		at = i;
	if (at < 0 || !preferences().fancyLists)
		return std::nullopt;
	// The list and the ones around it decide whether this has to be done here.
	qsizetype root = at;
	bool letters = false;
	int depth = items.at(at).depth;
	for (auto i = at; i >= 0; --i)
	{
		if (items.at(i).depth > depth)
			continue;
		depth = items.at(i).depth;
		letters = letters ||
				  (items.at(i).number && !items.at(i).number->plain());
		if (depth == 0)
			root = i;
	}
	if (!letters)
		return std::nullopt;
	const auto& first = items.at(root);
	const bool outlined =
	  first.number && first.number->style == MD_LIST_UPPER_ROMAN &&
	  first.number->value == 1 && first.number->delimiter == '.';
	const int own = items.at(at).depth;
	const bool inner = at > 0 && items.at(at - 1).depth >= own;
	if (out ? own == 0 : !inner)
		return lines;
	for (auto i = at; i < items.size() && (i == at || items.at(i).depth > own); ++i)
	{
		items[i].moved = true;
		items[i].depth += out ? -1 : 1;
	}

	struct Level
	{
		std::optional<ListMark> mark;
		int contents = 0, oldContents = 0, column = 0;
	};
	QList<Level> levels;
	auto result = lines;
	bool changed = false;
	for (qsizetype i = root; i < items.size(); ++i)
	{
		auto& item = items[i];
		item.depth = qMin(item.depth, int(levels.size()));
		const bool begins = levels.size() <= item.depth;
		levels.resize(qMin(levels.size(), qsizetype(item.depth) + 1));
		const Level parent =
		  item.depth ? levels.at(item.depth - 1) : Level{};
		auto mark = item.number;
		if (mark && begins)
		{
			if (outlined)
				mark = outlineMark(item.depth, 1);
			else if (item.moved && i == at && parent.mark)
			{
				mark = parent.mark;
				mark->value = 1;
			}
		}
		else if (mark)
		{
			const auto& before = levels.last().mark;
			if (before && (item.moved || outlined || before->sameList(*mark)))
			{
				mark = before;
				++mark->value;
			}
		}
		else if (item.moved && i == at && !begins && levels.last().mark)
		{
			mark = levels.last().mark;
			++mark->value;
		}
		const auto text = mark ? mark->text() : item.mark;
		int column = item.column;
		if (item.moved || (item.depth && parent.contents != parent.oldContents))
			column = !begins		? levels.last().column
					 : item.depth	? parent.contents
									: first.column;
		int spaces = item.spaces;
		if (text != item.mark)
		{
			spaces = mark ? int(mark->spaced().size() - text.size()) : 1;
			const bool wide = mark && !mark->parens && mark->delimiter == '.' &&
							  text.at(0).isUpper();
			if (wide)
				spaces = qMax(spaces, 4 - int(text.size()));
		}
		const int contents = column + int(text.size()) + spaces;
		if (column != item.column || text != item.mark ||
			spaces != item.spaces)
		{
			changed = true;
			const auto& source = lines.at(item.line);
			const auto match = list.match(source);
			result[item.line] = QString(column, ' ') + text +
								QString(spaces, ' ') +
								source.sliced(match.capturedEnd(3));
			const int by = contents - item.contents;
			for (int k = item.line + 1; k < item.end; ++k)
			{
				const auto& more = lines.at(k);
				const int old = indentation(more);
				if (more.trimmed().isEmpty() || old == 0)
					continue;
				result[k] = QString(qMax(0, old + by), ' ') + more.trimmed();
			}
		}
		if (begins)
			levels.append(Level{});
		levels.last() = { mark, contents, item.contents, column };
		// Lists after this one keep their numbers.
		if (changed && i > at && item.depth == 0 && i + 1 < items.size() &&
			items.at(i + 1).depth == 0 && mark && items.at(i + 1).number &&
			!outlined && !items.at(i + 1).number->sameList(*mark))
			break;
	}
	return result;
}

int htmlBegins(QStringView line)
{
	const auto start = std::find_if(
	  line.begin(), line.end(), [](QChar c) { return c != ' '; });
	if (start - line.begin() > 3 || start == line.end() || *start != '<')
		return 0;
	const auto text = line.sliced(start - line.begin() + 1);
	if (text.startsWith(u"!--"))
		return 2;
	if (text.startsWith('?'))
		return 3;
	if (text.startsWith(u"![CDATA["))
		return 5;
	if (text.size() > 1 && text.front() == '!' && text.at(1).isLetter())
		return 4;
	static const QRegularExpression code(
	  R"(^(?:pre|script|style|textarea)(?:[\s>]|$))",
	  QRegularExpression::CaseInsensitiveOption);
	if (code.matchView(text).hasMatch())
		return 1;
	static const QRegularExpression block(
	  R"(^/?(?:address|article|aside|base|basefont|blockquote|body|caption|center|col|colgroup|dd|details|dialog|dir|div|dl|dt|fieldset|figcaption|figure|footer|form|frame|frameset|h[1-6]|head|header|hr|html|iframe|legend|li|link|main|menu|menuitem|nav|noframes|ol|optgroup|option|p|param|search|section|summary|table|tbody|td|tfoot|th|thead|title|tr|track|ul)(?:\s|/?>|$))",
	  QRegularExpression::CaseInsensitiveOption);
	return block.matchView(text).hasMatch() ? 6 : 0;
}
bool htmlEnds(int kind, QStringView line)
{
	static const QRegularExpression code(
	  R"(</(?:pre|script|style|textarea)>)",
	  QRegularExpression::CaseInsensitiveOption);
	switch (kind)
	{
		case 1:
			return code.matchView(line).hasMatch();
		case 2:
			return line.contains(u"-->");
		case 3:
			return line.contains(u"?>");
		case 4:
			return line.contains('>');
		case 5:
			return line.contains(u"]]>");
		default:
			return line.trimmed().isEmpty();
	}
}
QList<Diagram> htmlBlocks(const QString& text, int limit)
{
	QList<Diagram> result;
	if (!preferences().renderHtml || !text.contains('<'))
		return result;
	// A tag alone on its line begins a block too, but not within a paragraph.
	static const QRegularExpression single(
	  R"re(^ {0,3}<(?!img\s)(?:[A-Za-z][A-Za-z0-9-]*+(?:\s++[A-Za-z_:][\w:.-]*+(?:\s*+=\s*+(?:"[^"]*+"|'[^']*+'|[^\s"'=<>`]++))?+)*+\s*+/?|/[A-Za-z][A-Za-z0-9-]*+\s*+)>\s*$)re");
	const auto lines = QStringView(text).split('\n');
	int state = 0;
	qsizetype start = -1;
	bool paragraph = false;
	const auto add = [&](qsizetype last)
	{
		QStringList body;
		for (auto k = start; k <= last; ++k)
			body.append(lines.at(k).toString());
		result.append({ int(start), int(last), body.join('\n') });
		result.last().html = true;
		start = -1;
	};
	for (auto i = frontMatter(text); i < lines.size() && result.size() < limit;
		 ++i)
	{
		const auto line = lines.at(i);
		const int next = nextState(state, line, fenceAt(line));
		const bool blank = line.trimmed().isEmpty();
		if (!state && start < 0)
		{
			if (next > htmlState || (!next && htmlBegins(line)))
			{
				start = i;
				if (!next)
					add(i);
			}
			else if (!next && !paragraph && single.matchView(line).hasMatch())
			{
				start = i;
				while (i + 1 < lines.size() && !lines.at(i + 1).trimmed().isEmpty())
					++i;
				add(i);
				continue;
			}
		}
		else if (start >= 0 && !next)
			add(blank ? i - 1 : i);
		paragraph = !state && !next && !blank && !htmlBegins(line) &&
					!header.matchView(line).hasMatch() &&
					!rule.matchView(line).hasMatch();
		state = next;
	}
	if (start >= 0 && result.size() < limit)
		add(lines.size() - 1);
	return result;
}

bool inQuote(const QTextBlock& block)
{
	return preferences().multilineQuotes &&
		   (quoted(block.userState()) || quoted(block.previous().userState()));
}
bool quoteFence(QStringView line)
{
	return line.startsWith(u">>>") && line.sliced(3).trimmed().isEmpty();
}
qsizetype quoteEnd(const QList<QStringView>& lines, qsizetype first)
{
	int state = 0;
	for (auto i = first + 1; i < lines.size(); ++i)
	{
		const auto line = lines.at(i);
		if (!state && quoteFence(line))
			return i;
		state = nextState(state, line, fenceAt(line));
	}
	return -1;
}
bool quoteCloses(const QTextBlock& opening)
{
	int state = 0;
	for (auto block = opening.next(); block.isValid(); block = block.next())
	{
		const auto line = block.text();
		if (!state && quoteFence(line))
			return true;
		state = nextState(state, line, fenceAt(line));
	}
	return false;
}
QList<int> quoteFences(const QString& text)
{
	QList<int> result;
	if (!preferences().multilineQuotes || !text.contains(">>>"))
		return result;
	const auto lines = QStringView(text).split('\n');
	int state = 0;
	for (auto i = frontMatter(text); i < lines.size(); ++i)
	{
		const auto line = lines.at(i);
		if (!state && quoteFence(line))
		{
			const auto end = quoteEnd(lines, i);
			if (end < 0)
				break;
			result.append({ int(i), int(end) });
			i = end;
			continue;
		}
		state = nextState(state, line, fenceAt(line));
	}
	return result;
}

int anchorPosition(const QString& source, const QString& name)
{
	const auto wanted = name.trimmed();
	if (wanted.isEmpty())
		return -1;
	Anchors anchors;
	int similar = -1;
	for (const auto& heading : outline(source))
	{
		const auto anchor = anchors.next(heading.text);
		if (anchor == wanted)
			return heading.position;
		if (similar < 0 && anchor == slug(wanted))
			similar = heading.position;
	}
	const QRegularExpression element(
	  R"re(<[A-Za-z][^<>]*?\s(?:id|name)\s*=\s*(?:"%1"|'%1'|%1(?=[\s/>])))re"_L1
		.arg(QRegularExpression::escape(wanted)));
	const auto lines = QStringView(source).split('\n');
	int position = 0, state = 0;
	for (const auto& line : lines)
	{
		const int start = std::exchange(position, position + int(line.size()) + 1);
		const int before = state;
		state = nextState(state, line, fenceAt(line));
		// Code only shows an element. Blocks of HTML have it.
		if ((before && before <= htmlState) || (state && state <= htmlState) ||
			!line.contains(wanted))
			continue;
		const auto match = element.matchView(line);
		if (!match.hasMatch())
			continue;
		const auto at = int(match.capturedStart());
		const auto tokens = inlineTokens(line.toString(), 0, {});
		if (std::none_of(tokens.cbegin(),
						 tokens.cend(),
						 [&](const InlineToken& token)
						 {
							 return token.kind == Inline::Code &&
									token.start < at &&
									at < token.start + token.length;
						 }))
			return start + at;
	}
	return similar;
}
} // namespace md
