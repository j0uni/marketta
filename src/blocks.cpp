// Finds the blocks of a note, and edits them as whole lines. Everything here
// works on text, so an edit is a comparison of two versions of the source.
#include "blocks.h"
#include <algorithm>

namespace
{
constexpr int longLine = 16000;

int column(QStringView line)
{
	int result = 0;
	for (const auto c : line)
	{
		if (c == '\t')
			result += 4 - result % 4;
		else if (c == ' ')
			++result;
		else
			break;
	}
	return result;
}
// Removes white space up to a column.
QString unindented(const QString& line, int width)
{
	int at = 0, seen = 0;
	while (at < line.size() && seen < width &&
		   (line.at(at) == ' ' || line.at(at) == '\t'))
		seen += line.at(at++) == '\t' ? 4 - seen % 4 : 1;
	return QString(qMax(0, seen - width), ' ') + line.sliced(at);
}
QString indented(const QString& line, int width)
{
	return line.trimmed().isEmpty() ? line : QString(width, ' ') + line;
}
bool htmlStart(const QString& line)
{
	static const QRegularExpression tag(
	  R"(^ {0,3}<(?:!--|/?(?:address|article|aside|blockquote|body|center|details|dialog|div|dl|dt|dd|fieldset|figcaption|figure|footer|form|h[1-6]|head|header|hr|html|iframe|li|link|main|menu|nav|ol|p|pre|script|section|style|summary|table|tbody|td|tfoot|th|thead|title|tr|ul|video)(?=[\s/>]|$)))",
	  QRegularExpression::CaseInsensitiveOption);
	return QStringView(line).trimmed().startsWith('<') &&
		   tag.match(line).hasMatch();
}
QString fenceFor(const QStringList& body)
{
	int longest = 2;
	for (const auto& line : body)
	{
		int run = 0;
		for (const auto c : line)
			longest = qMax(longest, run = c == '`' ? run + 1 : 0);
	}
	return QString(longest + 1, '`');
}
// The outermost mark of a line and its check box. A block moves with all that
// is in it, so marks further in are text here.
const QRegularExpression firstMark(
  R"(^(\s*)([-+*]|\d{1,8}[.)]|>)([ \t]+)(\[[ xX]\][ \t]+)?)");
} // namespace

namespace md
{
BlockMap::BlockMap(const QString& source)
  : rows(source.split('\n'))
  , front(int(frontMatter(source)))
{
	starts.reserve(rows.size());
	states.reserve(rows.size());
	int position = 0, state = 0;
	for (int i = 0; i < rows.size(); ++i)
	{
		const auto& line = rows.at(i);
		starts.append(position);
		position += int(line.size()) + 1;
		if (i >= front)
		{
			const auto content = QStringView(line).trimmed();
			const bool fence =
			  content.startsWith(u"```") || content.startsWith(u"~~~");
			state = nextState(state,
							  line,
							  fence ? md::marker.match(line)
									: QRegularExpressionMatch{});
			// HTML has its own list below.
			if (state > htmlState)
				state = 0;
		}
		states.append(state);
	}
	// HTML goes on until a blank line, whatever it contains.
	html.fill(-1, rows.size());
	for (int i = front; i < rows.size(); ++i)
	{
		if (blank(i) || inside(i))
			continue;
		if (i > front && html.at(i - 1) >= 0)
			html[i] = html.at(i - 1);
		else if (htmlStart(rows.at(i)) &&
				 !(i > front && (plain(i - 1) || item(i - 1))))
			html[i] = i;
	}
}
int BlockMap::lineAt(int position) const
{
	const auto after = std::upper_bound(starts.cbegin(), starts.cend(), position);
	return qMax(0, int(after - starts.cbegin()) - 1);
}
bool BlockMap::blank(int line) const
{
	return QStringView(rows.at(line)).trimmed().isEmpty();
}
bool BlockMap::inside(int line) const
{
	return line < front || states.at(line) > 0 ||
		   (line > 0 && states.at(line - 1) > 0);
}
bool BlockMap::item(int line) const
{
	const auto& text = rows.at(line);
	const auto content = QStringView(text).trimmed();
	if (inside(line) || content.isEmpty() || text.size() > longLine ||
		!(content.front().isDigit() || QStringView(u"-+*").contains(content.front())) ||
		rule.match(text).hasMatch())
		return false;
	return firstMark.match(text).hasMatch();
}
bool BlockMap::quote(int line) const
{
	return !inside(line) && QStringView(rows.at(line)).trimmed().startsWith('>');
}
bool BlockMap::underlinedAt(int line) const
{
	if (line < front || line + 1 >= rows.size() || inside(line) ||
		inside(line + 1) || !underlined(rows.at(line), rows.at(line + 1)))
		return false;
	return line == front || blank(line - 1) || inside(line - 1) ||
		   header.match(rows.at(line - 1)).hasMatch() ||
		   rows.at(line - 1).startsWith(u"---");
}
bool BlockMap::plain(int line) const
{
	return line >= front && line < rows.size() && !inside(line) &&
		   !blank(line) && !item(line) && !quote(line) &&
		   !tableLine(rows.at(line)) && !header.match(rows.at(line)).hasMatch() &&
		   !rule.match(rows.at(line)).hasMatch() &&
		   !isContents(rows.at(line)) && !underlinedAt(line) &&
		   !(line > front && underlinedAt(line - 1));
}
int BlockMap::childColumn(int line) const
{
	const auto match = firstMark.match(rows.at(line));
	const int base = column(rows.at(line));
	// Numbers need three spaces by the book, but Indent adds two.
	return base + qMin(2, int(match.capturedLength(2)) + 1);
}
Unit BlockMap::itemAt(int line) const
{
	Unit result{ Unit::Item, line, line, column(rows.at(line)) };
	const int child = childColumn(line);
	for (int k = line + 1; k < rows.size(); ++k)
	{
		if (blank(k) && !inside(k))
			continue;
		if (column(rows.at(k)) < child &&
			!(!blank(k - 1) && !inside(k - 1) && plain(k) &&
			  (plain(k - 1) || item(k - 1))))
			break;
		while (states.at(k) > 0 && k + 1 < rows.size())
			++k;
		result.last = k;
	}
	return result;
}
Unit BlockMap::at(int line) const
{
	if (line < 0 || line >= rows.size())
		return {};
	if (line < front)
		return { Unit::Front, 0, front - 1, 0 };
	if (inside(line))
	{
		int first = line, last = line;
		while (first > front && states.at(first - 1) > 0)
			--first;
		while (last + 1 < rows.size() && states.at(last) > 0)
			++last;
		return { mathState(states.at(first)) ? Unit::Math : Unit::Fence,
				 first,
				 last,
				 column(rows.at(first)) };
	}
	if (blank(line))
		return { Unit::Blank, line, line, 0 };
	const int indent = column(rows.at(line));
	if (const int top = html.at(line); top >= 0)
	{
		int last = line;
		while (last + 1 < rows.size() && html.at(last + 1) == top)
			++last;
		return { Unit::Html, top, last, column(rows.at(top)) };
	}
	if (tableLine(rows.at(line)))
	{
		int first = line, last = line;
		while (first > front && !inside(first - 1) &&
			   tableLine(rows.at(first - 1)))
			--first;
		while (last + 1 < rows.size() && !inside(last + 1) &&
			   tableLine(rows.at(last + 1)))
			++last;
		return { Unit::Table, first, last, indent };
	}
	if (underlinedAt(line))
		return { Unit::Underlined, line, line + 1, indent };
	if (line > front && underlinedAt(line - 1))
		return { Unit::Underlined, line - 1, line, column(rows.at(line - 1)) };
	if (header.match(rows.at(line)).hasMatch())
		return { Unit::Heading, line, line, indent };
	if (rule.match(rows.at(line)).hasMatch() || isContents(rows.at(line)))
		return { Unit::Rule, line, line, indent };
	if (item(line))
		return itemAt(line);
	int first = line, last = line;
	if (!quote(line))
	{
		while (plain(first - 1))
			--first;
		if (first > front && item(first - 1))
			return itemAt(first - 1);
	}
	const bool quoted =
	  quote(line) || (first > front && quote(first - 1));
	if (quoted)
	{
		while (first > front && (quote(first - 1) || plain(first - 1)))
			--first;
		// Text above the quote is a paragraph of its own.
		while (!quote(first))
			++first;
	}
	while (plain(last + 1) || (quoted && last + 1 < rows.size() &&
							   quote(last + 1)))
		++last;
	return { quoted ? Unit::Quote : Unit::Paragraph,
			 first,
			 last,
			 column(rows.at(first)) };
}
Unit BlockMap::parent(const Unit& unit) const
{
	if (!unit.indent)
		return {};
	for (int k = unit.first - 1; k >= front; --k)
	{
		if (blank(k) || inside(k))
			continue;
		if (item(k) && childColumn(k) <= unit.indent)
			if (const auto found = itemAt(k); found.last >= unit.first)
				return found;
		if (!column(rows.at(k)) && !plain(k))
			break;
	}
	return {};
}
Unit BlockMap::beside(Unit unit, const Unit& other) const
{
	const int wanted = parent(other).first;
	while (unit)
	{
		const auto outer = parent(unit);
		if (outer.first == wanted)
			return unit;
		unit = outer;
	}
	return {};
}
Unit BlockMap::next(const Unit& unit) const
{
	int k = unit.last + 1;
	while (k < rows.size() && blank(k))
		++k;
	const auto found = k < rows.size() ? beside(at(k), unit) : Unit{};
	return found.first > unit.last ? found : Unit{};
}
Unit BlockMap::previous(const Unit& unit) const
{
	int k = unit.first - 1;
	while (k >= front && blank(k))
		--k;
	const auto found = k >= front ? beside(at(k), unit) : Unit{};
	return found.last < unit.first ? found : Unit{};
}
QString BlockMap::marker(int line) const
{
	return firstMark.match(rows.at(line)).captured(2);
}
QList<Unit> BlockMap::list(const Unit& unit) const
{
	QList<Unit> result{ unit };
	if (unit.kind != Unit::Item)
		return result;
	const auto type = marker(unit.first).back();
	const auto same = [&](const Unit& found)
	{ return found.kind == Unit::Item && marker(found.first).back() == type; };
	for (auto up = previous(unit); same(up); up = previous(up))
		result.prepend(up);
	for (auto down = next(unit); same(down); down = next(down))
		result.append(down);
	return result;
}
QString BlockMap::text(const Unit& unit) const
{
	QStringList result;
	for (int k = unit.first; k >= 0 && k <= unit.last; ++k)
		result.append(unindented(rows.at(k), unit.indent));
	return result.join('\n');
}
bool BlockMap::convertible(const Unit& unit)
{
	return unit && unit.kind != Unit::Front && unit.kind != Unit::Table &&
		   unit.kind != Unit::Rule;
}
int BlockMap::gapBefore(int line) const
{
	int count = 0;
	while (line - count - 1 >= front && blank(line - count - 1))
		++count;
	return count;
}
int BlockMap::gapAfter(int line) const
{
	int count = 0;
	while (line + count + 1 < rows.size() && blank(line + count + 1))
		++count;
	return count;
}
int BlockMap::listGap(const Unit& unit) const
{
	const auto items = list(unit);
	const auto index = items.indexOf(unit);
	if (index + 1 < items.size())
		return gapAfter(unit.last);
	return index > 0 ? gapBefore(unit.first) : -1;
}
bool BlockMap::needsGap(const Unit& above, const Unit& below)
{
	if (!above || !below || above.kind == Unit::Blank ||
		below.kind == Unit::Blank ||
		(above.kind == Unit::Item && below.kind == Unit::Item))
		return false;
	switch (above.kind)
	{
		case Unit::Front:
		case Unit::Fence:
		case Unit::Math:
		case Unit::Heading:
		case Unit::Underlined:
		case Unit::Rule:
			// An underlined heading counts only below a blank line.
			return below.kind == Unit::Underlined;
		default:
			break;
	}
	return above.kind == Unit::Html ||
		   (below.kind != Unit::Heading && below.kind != Unit::Fence);
}
BlockMap::Numbering BlockMap::numbering(const Unit& unit, int except) const
{
	Numbering result;
	if (unit.kind != Unit::Item || !marker(unit.first).front().isDigit())
		return result;
	const auto items = list(unit);
	const auto number = [&](const Unit& entry)
	{ return marker(entry.first).chopped(1).toInt(); };
	result.start = number(items.first());
	result.step =
	  int(items.size() < 2 || number(items.at(1)) != result.start);
	for (const auto& entry : items)
		if (entry.first != except)
			result.line = entry.first;
	return result;
}
QList<BlockMap::Row> BlockMap::all() const
{
	QList<Row> result;
	result.reserve(rows.size());
	for (int i = 0; i < rows.size(); ++i)
		result.append({ rows.at(i), i });
	return result;
}
void BlockMap::remark(QStringList& lines, const Unit& unit, const QString& mark)
{
	auto& line = lines[unit.first];
	const auto match = firstMark.match(line);
	const auto grown = int(mark.size() - match.capturedLength(2));
	line.replace(match.capturedStart(2), match.capturedLength(2), mark);
	// Children must stay below the text of a wider number.
	for (int k = unit.first + 1; grown > 0 && k <= unit.last; ++k)
		if (column(lines.at(k)) > unit.indent)
			lines[k] = indented(lines.at(k), grown);
}
void BlockMap::renumber(QStringList& lines, int line, const Numbering& how)
{
	const BlockMap map(lines.join('\n'));
	const auto unit = map.at(line);
	if (unit.kind != Unit::Item || !map.marker(line).front().isDigit())
		return;
	int number = how.start;
	for (const auto& entry : map.list(unit))
	{
		const auto old = map.marker(entry.first);
		remark(lines, entry, QString::number(number) + old.back());
		number += how.step;
	}
}
QStringList BlockMap::joined(const QList<Row>& rows,
							 const QList<Numbering>& numbered)
{
	QStringList result;
	result.reserve(rows.size());
	for (const auto& row : rows)
		result.append(row.text);
	for (const auto& how : numbered)
		for (int i = 0; how.line >= 0 && i < rows.size(); ++i)
			if (rows.at(i).from == how.line)
			{
				renumber(result, i, how);
				break;
			}
	return result;
}
BlockMap::Result BlockMap::duplicated(const Unit& unit,
									  const Notation& style) const
{
	if (!unit || unit.kind == Unit::Front || unit.kind == Unit::Blank)
		return std::nullopt;
	auto result = all();
	int gap = 1;
	if (unit.kind == Unit::Item && (gap = listGap(unit)) < 0)
		gap = int(style.loose);
	int at = unit.last + 1;
	for (int i = 0; i < gap; ++i)
		result.insert(at++, Row{});
	for (int k = unit.first; k <= unit.last; ++k)
		result.insert(at + k - unit.first, Row{ rows.at(k) });
	auto how = numbering(unit);
	how.line = how.line < 0 ? -1 : unit.first;
	return Revision{ joined(result, { how }), at, 0 };
}
BlockMap::Result BlockMap::removed(const Unit& unit) const
{
	if (!unit)
		return std::nullopt;
	auto result = all();
	const int before = gapBefore(unit.first), after = gapAfter(unit.last);
	const bool above = unit.first - before > 0;
	const bool below = unit.last + after + 1 < rows.size();
	int first = unit.first, last = unit.last;
	if (unit.kind == Unit::Blank)
		;
	else if (!above || (below && after <= before))
		last += after;
	else
		first -= before;
	const bool seam = above && below && !before && !after &&
					  needsGap(previous(unit), next(unit));
	result.remove(first, last - first + 1);
	if (seam || result.isEmpty())
		result.insert(first, Row{});
	const auto how = numbering(unit, unit.first);
	auto lines = joined(result, { how });
	// Stay where the block was, or go to the end of the text above it.
	int line = qMin(first, int(lines.size()) - 1);
	while (line + 1 < lines.size() && lines.at(line).trimmed().isEmpty() &&
		   below)
		++line;
	const int end = below ? 0 : int(lines.at(line).size());
	return Revision{ std::move(lines), line, end };
}
BlockMap::Result BlockMap::spaced(const Unit& unit, bool after) const
{
	if (!unit || (unit.kind == Unit::Front && !after))
		return std::nullopt;
	// A paragraph between two items would split their list.
	const auto items = list(unit);
	auto result = all();
	const Row fresh{ QString(unit.indent, ' ') };
	if (after)
	{
		const int at = items.last().last + 1;
		result.insert(at, Row{});
		result.insert(at + 1, fresh);
		if (at < rows.size() && !blank(at))
			result.insert(at + 2, Row{});
		return Revision{ joined(result, {}), at + 1, unit.indent };
	}
	int at = items.first().first;
	result.insert(at, Row{});
	result.insert(at, fresh);
	if (at > front && !blank(at - 1))
		result.insert(at++, Row{});
	return Revision{ joined(result, {}), at, unit.indent };
}
BlockMap::Result BlockMap::moved(const Unit& unit,
								 const Unit& target,
								 bool after) const
{
	if (!unit || !target || unit == target || unit.kind == Unit::Front ||
		unit.kind == Unit::Blank || target.kind == Unit::Blank ||
		(target.kind == Unit::Front && !after) || !beside(target, unit) ||
		beside(target, unit) != target)
		return std::nullopt;
	const bool down = target.first > unit.first;
	if (after ? previous(unit) == target : next(unit) == target)
		return std::nullopt;
	const bool items =
	  unit.kind == Unit::Item && target.kind == Unit::Item;
	// The blank lines on the way to the new place travel along.
	const int taken = down ? gapAfter(unit.last) : gapBefore(unit.first);
	int gap = taken;
	if (items && listGap(target) >= 0)
		gap = listGap(target);
	if (!gap && (after ? needsGap(target, unit) : needsGap(unit, target)))
		gap = 1;
	const auto far = after ? next(target) : previous(target);
	const int space = after ? gapAfter(target.last) : gapBefore(target.first);
	const bool apart = !space && far && far != unit &&
					   (after ? needsGap(unit, far) : needsGap(far, unit));
	const auto spread = down ? gapBefore(unit.first) : gapAfter(unit.last);
	const bool seam = !spread && needsGap(previous(unit), next(unit));

	QList<Row> moving;
	for (int k = unit.first; k <= unit.last; ++k)
		moving.append({ rows.at(k), k });
	auto from = numbering(unit, unit.first);
	auto into = numbering(target);
	const auto own = marker(unit.first), other = marker(target.first);
	if (items && own.back() != other.back())
	{
		QStringList text;
		for (const auto& row : moving)
			text.append(row.text);
		remark(text, { Unit::Item, 0, int(text.size()) - 1, unit.indent }, other);
		for (int i = 0; i < text.size(); ++i)
			moving[i].text = text.at(i);
	}
	else if (items && from.line >= 0 && list(unit).contains(target))
		into = from;
	if (after)
	{
		for (int i = 0; i < gap; ++i)
			moving.prepend(Row{});
		if (apart)
			moving.append(Row{});
	}
	else
	{
		for (int i = 0; i < gap; ++i)
			moving.append(Row{});
		if (apart)
			moving.prepend(Row{});
	}
	auto result = all();
	const int cut = down ? unit.first : unit.first - taken;
	const int count = unit.last - unit.first + 1 + taken;
	const int place = after ? target.last + 1 : target.first;
	const auto insert = [&](int at)
	{
		for (int i = 0; i < moving.size(); ++i)
			result.insert(at + i, moving.at(i));
	};
	const auto remove = [&]
	{
		result.remove(cut, count);
		if (seam)
			result.insert(cut, Row{});
	};
	if (down)
	{
		insert(place);
		remove();
	}
	else
	{
		remove();
		insert(place);
	}
	int line = 0;
	for (int i = 0; i < result.size(); ++i)
		if (result.at(i).from == unit.first)
			line = i;
	return Revision{ joined(result, { from, into }), line, 0 };
}
BlockMap::Result BlockMap::turned(const Unit& unit,
								  Form form,
								  int level,
								  const Notation& style) const
{
	if (!convertible(unit))
		return std::nullopt;
	const bool listed =
	  form == Form::Bullets || form == Form::Numbers || form == Form::Tasks;
	static const QRegularExpression box(R"(^\[[ xX]\][ \t]+)");
	if (unit.kind == Unit::Item && listed)
	{
		auto lines = rows;
		int number = 0;
		for (const auto& entry : list(unit))
		{
			auto& line = lines[entry.first];
			const auto match = firstMark.match(line);
			const auto text = line.sliced(match.capturedEnd(3));
			const bool boxed = box.match(text).hasMatch();
			if (form == Form::Tasks && !boxed)
				line.insert(match.capturedEnd(3), "[ ] ");
			else if (form != Form::Tasks && boxed)
				line.remove(match.capturedEnd(3), match.capturedLength(4));
			remark(lines,
				   entry,
				   form == Form::Numbers
					 ? QString::number(++number) + style.delimiter
					 : style.bullet);
		}
		const int end = int(lines.at(unit.first).size());
		return Revision{ std::move(lines), unit.first, end };
	}
	auto body = text(unit).split('\n');
	static const QRegularExpression closing(R"((?:^|[ \t]+)#+[ \t]*$)");
	static const QRegularExpression quoting(R"(^\s*>[ \t]?)");
	switch (unit.kind)
	{
		case Unit::Blank:
			body = { QString{} };
			break;
		case Unit::Heading:
			body = { header.match(body.first()).captured(2).remove(closing) };
			break;
		case Unit::Underlined:
			body = { body.first().trimmed() };
			break;
		case Unit::Fence:
		case Unit::Math:
			body.removeFirst();
			if (states.at(unit.last) <= 0 && !body.isEmpty())
				body.removeLast();
			break;
		case Unit::Html:
			if (body.size() > 2 && body.first() == "<div>" &&
				body.last() == "</div>")
				body = body.sliced(1, body.size() - 2);
			break;
		case Unit::Quote:
			for (auto& line : body)
				line.remove(quoting);
			if (static const QRegularExpression kind(R"(^\[!\w+\]\s*$)");
				body.size() > 1 && kind.match(body.first()).hasMatch())
				body.removeFirst();
			break;
		case Unit::Item:
		{
			const auto match = firstMark.match(body.first());
			body.first().remove(0, match.capturedEnd());
			const int width = int(match.capturedEnd(3));
			for (int i = 1; i < body.size(); ++i)
				body[i] = unindented(body.at(i), width);
			break;
		}
		default:
			break;
	}
	if (body.isEmpty())
		body.append(QString{});
	// The first paragraph takes the new form. Anything below follows it.
	QStringList own, rest;
	const BlockMap parts(body.join('\n'));
	int split = 0;
	while (split < body.size() && (split == 0 || parts.plain(split)))
		own.append(body.at(split++));
	while (split < body.size() && body.at(split).trimmed().isEmpty())
		++split;
	rest = body.sliced(split);
	QStringList result;
	int line = 0;
	const auto follow = [&](int width)
	{
		if (rest.isEmpty())
			return;
		if (!width || !parts.item(split))
			result.append(QString{});
		for (const auto& text : std::as_const(rest))
			result.append(indented(text, width));
	};
	switch (form)
	{
		case Form::Paragraph:
			result = body;
			if (split == own.size() && !rest.isEmpty())
				result.insert(split, QString{});
			break;
		case Form::Heading:
		{
			for (auto& text : own)
				text = text.trimmed();
			const auto title = own.join(' ').trimmed();
			if (style.underline && level <= 2 && !title.isEmpty() &&
				underlined(title, level == 1 ? u"===" : u"---"))
				result = { title,
						   QString(qMax(3, int(title.size())),
								   level == 1 ? '=' : '-') };
			else
				result = { QString(level, '#') + " " + title };
			follow(0);
			break;
		}
		case Form::Quote:
			for (const auto& text : std::as_const(body))
				result.append(text.isEmpty() && body.size() > 1 ? ">"
																: "> " + text);
			break;
		case Form::Code:
		{
			const auto ticks = fenceFor(body);
			result = QStringList{ ticks } + body + QStringList{ ticks };
			line = 1;
			break;
		}
		case Form::Math:
			result = QStringList{ "$$" } + body + QStringList{ "$$" };
			line = 1;
			break;
		case Form::Html:
			result = QStringList{ "<div>" } + body + QStringList{ "</div>" };
			line = 1;
			break;
		case Form::Bullets:
		case Form::Numbers:
		case Form::Tasks:
		{
			const auto mark =
			  (form == Form::Numbers ? "1" + style.delimiter : style.bullet) + " ";
			const int width = int(mark.size());
			result = { mark + (form == Form::Tasks ? "[ ] " : "") + own.first() };
			for (int i = 1; i < own.size(); ++i)
				result.append(indented(own.at(i), width));
			follow(width);
			break;
		}
	}
	const int end = int(result.at(line).size());
	return replaced(unit, result, line, end);
}
BlockMap::Result BlockMap::replaced(const Unit& unit,
									const QStringList& content,
									int line,
									int column) const
{
	if (!unit || content.isEmpty())
		return std::nullopt;
	int first = unit.first;
	auto lines = rows.first(first);
	for (int i = 0; i < content.size(); ++i)
		lines.append(i == line ? QString(unit.indent, ' ') + content.at(i)
							   : indented(content.at(i), unit.indent));
	const auto tail = lines.size();
	lines += rows.sliced(unit.last + 1);
	// Look at the new block alone. Beside its neighbors it could already have
	// become a part of one.
	const BlockMap alone(content.join('\n'));
	if (unit.last + 1 < rows.size() && !blank(unit.last + 1) &&
		needsGap(alone.at(int(content.size()) - 1), at(unit.last + 1)))
		lines.insert(tail, QString{});
	if (first > front && !blank(first - 1) &&
		needsGap(at(first - 1), alone.at(0)))
		lines.insert(first++, QString{});
	return Revision{ std::move(lines), first + line, column + unit.indent };
}
BlockMap::Result BlockMap::loosened(const Unit& unit) const
{
	auto inner = unit;
	while (inner && inner.kind != Unit::Item)
		inner = parent(inner);
	const auto items = list(inner);
	if (!inner || items.size() < 2)
		return std::nullopt;
	bool loose = false;
	for (int i = 1; i < items.size(); ++i)
		loose = loose || gapBefore(items.at(i).first);
	auto lines = rows;
	int line = inner.first;
	for (auto i = items.size() - 1; i > 0; --i)
	{
		const int first = items.at(i).first, gap = gapBefore(first);
		if (loose)
			lines.remove(first - gap, gap);
		else
			lines.insert(first, QString{});
		if (first <= inner.first)
			line += loose ? -gap : 1;
	}
	return Revision{ std::move(lines), line, 0 };
}
BlockMap::Result BlockMap::trimmed(int keep) const
{
	QStringList result;
	bool changed = false;
	int line = keep;
	for (int i = 0; i < rows.size(); ++i)
	{
		const auto unit =
		  i >= front && fenceState(states.at(i)) ? at(i) : Unit{ Unit::Blank, i, i };
		int first = i + 1, last = unit.last - 1;
		const bool closed = unit.last > i && states.at(unit.last) <= 0;
		if (closed && (keep < i || keep > unit.last))
		{
			while (first <= last && blank(first))
				++first;
			while (last > first && blank(last))
				--last;
			// Keep a line to write on in a fence without code.
			if (first > last)
				first = last = unit.last - 1;
			const int gone = unit.last - i - 1 - (last - first + 1);
			if (gone > 0 && last > i)
			{
				changed = true;
				if (keep > i)
					line -= gone;
				result.append(rows.at(i));
				result += rows.sliced(first, last - first + 1);
				result.append(rows.at(unit.last));
				i = unit.last;
				continue;
			}
		}
		for (int k = i; k <= unit.last; ++k)
			result.append(rows.at(k));
		i = unit.last;
	}
	if (!changed)
		return std::nullopt;
	return Revision{ std::move(result), line, 0 };
}
} // namespace md
