// Commands for whole blocks, lists, headings, inline styles and pasted links.
#include "editing.h"
#include "picker.h"
#include "preferences.h"
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <algorithm>

using md::Unit;

#ifdef Q_OS_MACOS
bool showDefinition(QWidget& view,
					QPoint baseline,
					const QString& text,
					const QFont& font);
#endif

namespace
{
QMimeData* markdownData(const QString& text, const Theme& theme)
{
	auto mime = std::make_unique<QMimeData>();
	mime->setData("application/x-marketta-markdown", text.toUtf8());
	mime->setHtml(md::html(text, theme, false));
	mime->setText(text);
	return mime.release();
}
const QRegularExpression& spanTag()
{
	static const QRegularExpression tag(
	  R"re(<span\s+style\s*=\s*"([^"<>]*)"\s*>|</span\s*>)re",
	  QRegularExpression::CaseInsensitiveOption);
	return tag;
}
struct Cut
{
	int start, length;
};
bool styled(md::Inline kind)
{
	switch (kind)
	{
		case md::Inline::Link:
		case md::Inline::Strong:
		case md::Inline::Emphasis:
		case md::Inline::StrongEmphasis:
		case md::Inline::Underline:
		case md::Inline::Strike:
		case md::Inline::Mark:
		case md::Inline::Superscript:
		case md::Inline::Subscript:
		case md::Inline::Inserted:
		case md::Inline::Deleted:
		case md::Inline::Styled:
			return true;
		default:
			return false;
	}
}
// The markup to remove so that nothing between two places has a style.
QList<Cut> styleCuts(const QString& line,
					 int from,
					 int to,
					 const QHash<QString, QString>& references)
{
	QList<Cut> cuts;
	const auto touches = [&](int start, int end)
	{ return start < to && end > from; };
	QList<QRegularExpressionMatch> open;
	auto it = spanTag().globalMatch(line);
	while (it.hasNext())
	{
		const auto tag = it.next();
		if (!tag.captured().startsWith("</"))
			open.append(tag);
		else if (!open.isEmpty())
		{
			const auto start = open.takeLast();
			if (touches(int(start.capturedStart()), int(tag.capturedEnd())))
				cuts << Cut{ int(start.capturedStart()),
							 int(start.capturedLength()) }
					 << Cut{ int(tag.capturedStart()), int(tag.capturedLength()) };
		}
	}
	if (!cuts.isEmpty())
		return cuts;
	const auto tokens =
	  md::inlineTokens(line, md::inlineStart(line), references);
	// Styles come first. Markup inside code is not a style, so code loses its
	// marks last, when nothing looks at the line again.
	for (const bool code : { false, true })
	{
		for (const auto& token : tokens)
		{
			const bool wanted = code ? token.kind == md::Inline::Code ||
										 token.kind == md::Inline::Math
									 : styled(token.kind);
			if (!wanted || !token.left || line.at(token.start) == '!' ||
				!touches(token.start, token.start + token.length))
				continue;
			const int end = token.start + token.length;
			const bool nested =
			  std::any_of(cuts.cbegin(),
						  cuts.cend(),
						  [&](const Cut& cut)
						  { return cut.start < end && token.start < cut.start +
																	  cut.length; });
			// Overlapping marks wait for the next round.
			if (!nested)
				cuts << Cut{ token.start, token.left }
					 << Cut{ end - token.right, token.right };
		}
		if (!cuts.isEmpty())
			break;
	}
	return cuts;
}
} // namespace

md::Notation EditorTools::notation()
{
	const auto& wanted = preferences();
	return { QString("-*+").contains(wanted.bulletMarker) &&
				 wanted.bulletMarker.size() == 1
			   ? wanted.bulletMarker
			   : QStringLiteral("-"),
			 wanted.orderedDelimiter == ")" ? QStringLiteral(")")
											: QStringLiteral("."),
			 wanted.headingStyle == "setext",
			 wanted.looseLists };
}
void Editor::apply(const std::optional<md::Revision>& revision, bool joined)
{
	if (!revision || isReadOnly())
		return;
	// A fold belongs to a line of the document, not to the text that moves.
	if (folds)
		foldAll(false);
	replaceSource(revision->lines.join('\n'), joined);
	int position = 0;
	for (int i = 0; i < revision->line; ++i)
		position += int(revision->lines.at(i).size()) + 1;
	jump(position + qBound(0,
						   revision->column,
						   int(revision->lines.at(revision->line).size())));
	placeCellCursor();
}
void Editor::editBlock(BlockOp op)
{
	if (isReadOnly())
		return;
	const auto map = tools->blocks();
	const int at = textCursor().position();
	const int line = map.lineAt(at), column = at - map.position(line);
	const auto unit = map.at(line);
	std::optional<md::Revision> result;
	const auto beside = [&](bool after) -> Unit
	{
		const auto found = after ? map.next(unit) : map.previous(unit);
		if (found.kind != Unit::Item || map.list(unit).contains(found))
			return found;
		// Other blocks go past a whole list.
		const auto items = map.list(found);
		return after ? items.last() : items.first();
	};
	switch (op)
	{
		case BlockOp::Duplicate:
			result = map.duplicated(unit, EditorTools::notation());
			break;
		case BlockOp::SpaceBefore:
		case BlockOp::SpaceAfter:
			result = map.spaced(unit, op == BlockOp::SpaceAfter);
			break;
		case BlockOp::Remove:
			result = map.removed(unit);
			break;
		case BlockOp::Up:
		case BlockOp::Down:
		{
			const bool after = op == BlockOp::Down;
			if (const auto target = beside(after))
				result = map.moved(unit, target, after);
			break;
		}
	}
	if (result && op != BlockOp::SpaceBefore && op != BlockOp::SpaceAfter &&
		op != BlockOp::Remove)
	{
		result->line += line - unit.first;
		// A new number can be longer.
		result->column =
		  column + int(result->lines.at(result->line).size() -
					   map.lines().at(line).size());
	}
	apply(result);
}
void Editor::turnInto(md::Form form, int level)
{
	const auto map = tools->blocks();
	apply(map.turned(map.at(map.lineAt(textCursor().position())),
					 form,
					 level,
					 EditorTools::notation()));
}
void Editor::copyBlock(CopyKind kind)
{
	const auto map = tools->blocks();
	const auto unit = map.at(map.lineAt(textCursor().position()));
	const auto text = map.text(unit);
	if (text.trimmed().isEmpty())
		return;
	auto clipboard = QApplication::clipboard();
	if (kind == CopyKind::Rich)
		clipboard->setMimeData(markdownData(text, colors));
	else
		clipboard->setText(kind == CopyKind::Html ? md::html(text, colors, false)
												  : text);
}
void Editor::toggleLoose()
{
	const auto map = tools->blocks();
	const int at = textCursor().position();
	const int line = map.lineAt(at);
	const auto unit = map.at(line);
	auto result = map.loosened(unit);
	if (result && unit.kind == Unit::Item)
	{
		result->line += line - unit.first;
		result->column = at - map.position(line);
	}
	apply(result);
}
void Editor::makeHeading(int level)
{
	if (isReadOnly())
		return;
	const auto map = tools->blocks();
	const auto cursor = textCursor();
	const int first = map.lineAt(cursor.selectionStart());
	const auto unit = map.at(first);
	const auto style = EditorTools::notation();
	const bool one = map.lineAt(cursor.selectionEnd()) <= unit.last;
	const bool underline = style.underline && (level == 1 || level == 2);
	if (one && (unit.kind == Unit::Underlined ||
				(underline &&
				 (unit.kind == Unit::Heading ||
				  (unit.kind == Unit::Paragraph && unit.first == unit.last)))))
		apply(map.turned(unit,
						 level ? md::Form::Heading : md::Form::Paragraph,
						 level,
						 style));
	else
		prefix(level ? QString(level, '#') + " " : QString{});
}
void Editor::shiftHeading(int step)
{
	const auto map = tools->blocks();
	const auto unit = map.at(map.lineAt(textCursor().position()));
	const int now = md::headingDepth(document()->findBlock(
	  unit ? map.position(unit.first) : textCursor().position()));
	const int next = qBound(1, (now ? now : 7) - step, 7);
	makeHeading(next == 7 ? 0 : next);
}
void Editor::makeList(md::Form form)
{
	if (isReadOnly())
		return;
	const auto style = EditorTools::notation();
	const auto cursor = textCursor();
	const auto end = qMax(cursor.selectionStart(), cursor.selectionEnd() - 1);
	const bool many = document()->findBlock(cursor.selectionStart()) !=
					  document()->findBlock(end);
	prefix(form == md::Form::Numbers ? "1" + style.delimiter + " "
		   : form == md::Form::Tasks ? style.bullet + " [ ] "
									 : style.bullet + " ");
	if (!style.loose || !many)
		return;
	const auto map = tools->blocks();
	const auto unit = map.at(map.lineAt(textCursor().position()));
	const auto items = map.list(unit);
	if (items.size() > 1 && items.at(1).first == items.at(0).last + 1)
	{
		auto result = map.loosened(unit);
		if (result)
			result->column = int(result->lines.at(result->line).size());
		apply(result, true);
	}
}
void Editor::insertHtml()
{
	wrap("<div>\n", "\n</div>");
}
std::pair<QString, int> EditorTools::frontMatter()
{
	static const QHash<QString, std::pair<QString, int>> starters{
		{ "-", { "---\ntitle: \n---\n\n", 11 } },
		{ "+", { "+++\ntitle = \"\"\n+++\n\n", 13 } },
		{ ";", { ";;;\n\"title\": \"\"\n;;;\n\n", 14 } },
		{ "{", { "{\n  \"title\": \"\"\n}\n\n", 14 } }
	};
	return starters.value(preferences().frontMatterType, starters.value("-"));
}
void Editor::insertFrontMatter()
{
	if (frontLines || isReadOnly())
		return;
	const auto [text, position] = EditorTools::frontMatter();
	QTextCursor start(document());
	start.insertText(text);
	jump(position);
}
void Editor::trimCode()
{
	if (!preferences().trimCodeBlocks || isReadOnly())
		return;
	const auto map = tools->blocks();
	const int at = textCursor().position(), line = map.lineAt(at);
	auto result = map.trimmed(line);
	if (!result)
		return;
	result->column = at - map.position(line);
	apply(result);
}
QString Editor::itemBreak(const QTextBlock& block) const
{
	const auto item = md::list.match(block.text());
	const auto indent = item.capturedLength(1);
	constexpr int reach = 200;
	bool gap = false;
	// An empty line would end a quote around the item.
	if (item.captured(2) == ">" || item.capturedView(1).contains('>'))
		return "\n";
	auto up = block.previous();
	for (int i = 0; i < reach && up.isValid(); ++i, up = up.previous())
	{
		const auto line = up.text();
		if (line.trimmed().isEmpty())
		{
			gap = gap || up.next() == block;
			continue;
		}
		const auto other = md::list.match(line);
		if (other.hasMatch() && other.capturedLength(1) == indent &&
			other.captured(2).back() == item.captured(2).back())
			return gap ? "\n\n" : "\n";
		if (!line.front().isSpace())
			break;
	}
	return preferences().looseLists ? "\n\n" : "\n";
}
void Editor::toggleTask()
{
	if (isReadOnly())
		return;
	auto c = textCursor();
	const auto match = md::task.match(c.block().text());
	if (!match.hasMatch())
	{
		prefix(EditorTools::notation().bullet + " [ ] ");
		return;
	}
	const bool done = match.captured(2) == " ";
	const auto map = tools->blocks();
	const int line = map.lineAt(c.position());
	auto lines = map.lines();
	QList<int> changed;
	const auto isTask = [&](int row)
	{
		return md::task.match(lines.at(row)).hasMatch() &&
			   map.at(row).kind == Unit::Item;
	};
	const auto isDone = [&](int row)
	{ return md::task.match(lines.at(row)).captured(2) != " "; };
	const auto set = [&](int row, bool wanted)
	{
		if (isDone(row) == wanted)
			return;
		lines[row][md::task.match(lines.at(row)).capturedStart(2)] =
		  wanted ? 'x' : ' ';
		changed.append(row);
	};
	set(line, done);
	if (const auto unit = map.at(line);
		preferences().autoCheckTasks && unit.kind == Unit::Item)
	{
		for (int row = unit.first + 1; row <= unit.last; ++row)
			if (isTask(row))
				set(row, done);
		for (auto outer = map.parent(unit); outer; outer = map.parent(outer))
		{
			if (!isTask(outer.first))
				continue;
			bool all = true;
			for (int row = outer.first + 1; row <= outer.last && all; ++row)
				all = !isTask(row) || isDone(row);
			set(outer.first, all);
		}
	}
	c.beginEditBlock();
	for (const int row : std::as_const(changed))
	{
		const auto at = map.position(row) +
						int(md::task.match(lines.at(row)).capturedStart(2));
		c.setPosition(at);
		c.setPosition(at + 1, QTextCursor::KeepAnchor);
		c.insertText(isDone(row) ? "x" : " ");
	}
	c.endEditBlock();
}
void Editor::clearStyle()
{
	if (isReadOnly())
		return;
	auto cursor = textCursor();
	int a = cursor.selectionStart(), b = cursor.selectionEnd();
	const bool whole = a == b;
	cursor.beginEditBlock();
	const int first = document()->findBlock(a).blockNumber();
	for (int row = document()->findBlock(b).blockNumber(); row >= first; --row)
	{
		const auto block = document()->findBlockByNumber(row);
		if (block.userState() > 0 || block.previous().userState() > 0 ||
			block.length() > 16000)
			continue;
		auto line = block.text();
		const int start = block.position();
		int from = whole ? 0 : qMax(0, a - start);
		int to = whole ? int(line.size()) : qMin(int(line.size()), b - start);
		constexpr int rounds = 50;
		for (int i = 0; i < rounds; ++i)
		{
			auto cuts = styleCuts(line, from, to, references);
			if (cuts.isEmpty())
				break;
			const auto mark = line.at(cuts.first().start);
			const bool code = mark == '`' || mark == '$';
			std::sort(cuts.begin(),
					  cuts.end(),
					  [](const Cut& x, const Cut& y)
					  { return x.start > y.start; });
			for (const auto& cut : std::as_const(cuts))
			{
				line.remove(cut.start, cut.length);
				cursor.setPosition(start + cut.start);
				cursor.setPosition(start + cut.start + cut.length,
								   QTextCursor::KeepAnchor);
				cursor.removeSelectedText();
				const auto shift = [&](int& at)
				{
					if (at > cut.start)
						at = qMax(cut.start, at - cut.length);
				};
				shift(from);
				shift(to);
			}
			if (code)
				break;
		}
	}
	cursor.endEditBlock();
}
void Editor::setColor(const QString& property, const QString& value)
{
	auto cursor = textCursor();
	const int a = cursor.selectionStart(), b = cursor.selectionEnd();
	const auto block = document()->findBlock(a);
	if (isReadOnly() || a == b || document()->findBlock(b) != block)
		return;
	const auto line = block.text();
	int from = a - block.position(), to = b - block.position();
	QString style, inner = line.sliced(from, to - from);
	// Change a span that is right around the text, or selected with it.
	static const QRegularExpression selected(
	  R"re(^<span\s+style\s*=\s*"([^"<>]*)"\s*>(.*)</span\s*>$)re",
	  QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression before(
	  R"re(<span\s+style\s*=\s*"([^"<>]*)"\s*>$)re",
	  QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression after(
	  R"(^</span\s*>)", QRegularExpression::CaseInsensitiveOption);
	const auto left = before.match(line.first(from));
	const auto right = after.match(line.sliced(to));
	if (const auto span = selected.match(inner);
		span.hasMatch() && !span.captured(2).contains("</span"))
	{
		style = span.captured(1);
		inner = span.captured(2);
	}
	else if (left.hasMatch() && right.hasMatch())
	{
		style = left.captured(1);
		from = int(left.capturedStart());
		to += int(right.capturedLength());
	}
	QStringList rules;
	for (const auto& rule : style.split(';', Qt::SkipEmptyParts))
		if (rule.section(':', 0, 0).trimmed().compare(
			  property, Qt::CaseInsensitive) != 0)
			rules.append(rule.trimmed());
	if (!value.isEmpty())
		rules.append(property + ":" + value);
	const auto opening =
	  rules.isEmpty() ? QString{}
					  : "<span style=\"" + rules.join(';') + "\">";
	const auto text = opening + inner + (rules.isEmpty() ? "" : "</span>");
	const int start = block.position() + from;
	if (text == line.sliced(from, to - from))
		return;
	cursor.setPosition(start);
	cursor.setPosition(block.position() + to, QTextCursor::KeepAnchor);
	cursor.insertText(text);
	cursor.setPosition(start + int(opening.size()));
	cursor.setPosition(start + int(opening.size() + inner.size()),
					   QTextCursor::KeepAnchor);
	setTextCursor(cursor);
}
void Editor::insertLinkMarkup(bool image)
{
	if (isReadOnly())
		return;
	auto cursor = textCursor();
	const auto text = cursor.selectedText();
	cursor.insertText((image ? "![" : "[") + text + "]()");
	cursor.movePosition(QTextCursor::Left);
	setTextCursor(cursor);
}
bool Editor::linkSelection(const QMimeData& content)
{
	const auto cursor = textCursor();
	if (raw || !cursor.hasSelection() || content.hasImage() ||
		content.hasFormat("application/x-marketta-markdown") ||
		content.text().size() > 4096)
		return false;
	auto address = content.text().trimmed();
	static const QRegularExpression web(R"(^(?:https?://|mailto:)[^\s<>]+$)",
										QRegularExpression::CaseInsensitiveOption);
	auto label = cursor.selectedText();
	const auto block = document()->findBlock(cursor.selectionStart());
	if (!web.match(address).hasMatch() || label.trimmed().isEmpty() ||
		web.match(label.trimmed()).hasMatch() ||
		document()->findBlock(cursor.selectionEnd()) != block ||
		!pairable(block))
		return false;
	const auto line = block.text();
	const int from = cursor.selectionStart() - block.position();
	const int to = cursor.selectionEnd() - block.position();
	for (const auto& token : inlineTokens(block))
	{
		const int end = token.start + token.length;
		const bool whole = from <= token.start && to >= end;
		if (from < end && to > token.start &&
			(token.kind == md::Inline::Link ||
			 token.kind == md::Inline::Address ||
			 token.kind == md::Inline::Image ||
			 token.kind == md::Inline::Code || token.kind == md::Inline::Math) &&
			!(whole && (token.kind == md::Inline::Code ||
						token.kind == md::Inline::Math ||
						token.kind == md::Inline::Image)))
			return false;
	}
	if (gridRow(block))
	{
		if (md::cellDelimiters(line) !=
			md::cellDelimiters(
			  QString(line).replace(from, to - from, QString(to - from, 'x'))))
			return false;
		address.replace('|', "%7C");
	}
	if (label.count('[') != label.count(']'))
		label.replace('[', "\\[").replace(']', "\\]");
	insertPlainText("[" + label + "](" + md::linkTarget(address) + ")");
	return true;
}
QString md::linkTarget(const QString& address)
{
	int depth = 0;
	bool fits = true;
	for (const auto c : address)
	{
		depth += int(c == '(') - int(c == ')');
		fits = fits && depth >= 0 && depth <= 1 && !c.isSpace();
	}
	return fits && !depth ? address
						  : "<" + QString(address).replace(' ', "%20") + ">";
}
QMimeData* Editor::createMimeDataFromSelection() const
{
	// Cutting and dragging must carry the Markdown, not the formats on screen.
	const auto text =
	  textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n');
	if (!raw)
		return markdownData(text, colors);
	auto mime = new QMimeData;
	mime->setText(text);
	return mime;
}
void Editor::showEmojiPicker()
{
	if (isReadOnly())
		return;
	QList<Picker::Item> items;
	for (const auto& [name, symbol] : md::emojis())
		items.append({ symbol + "  " + name,
					   {},
					   [e = QPointer(this), code = ":" + name + ":"]
					   {
						   if (!e || e->isReadOnly())
							   return;
						   e->placeCellCursor();
						   e->insertPlainText(code);
						   e->setFocus();
					   } });
	(new Picker(window(), tr("Insert an emoji"), std::move(items)))->show();
}
bool Editor::lookUp()
{
#ifdef Q_OS_MACOS
	auto cursor = textCursor();
	if (!cursor.hasSelection())
		cursor.select(QTextCursor::WordUnderCursor);
	const auto text = cursor.selectedText().simplified();
	if (text.isEmpty())
		return false;
	const auto rect = caretRect(cursor.selectionStart());
	const auto font =
	  colors.font(md::textSize(document()->findBlock(cursor.selectionStart())) *
				  zoom);
	const QPointF baseline(rect.left(),
						   rect.top() + QFontMetricsF(font).ascent());
	return showDefinition(
	  *window(), viewport()->mapTo(window(), baseline.toPoint()), text, font);
#else
	return false;
#endif
}

namespace
{
struct Grid
{
	QTextBlock first;
	QStringList lines;
};
std::optional<Grid> gridAround(QTextBlock block)
{
	if (!md::tableLine(block.text()))
		return std::nullopt;
	while (block.previous().isValid() && md::tableLine(block.previous().text()))
		block = block.previous();
	Grid grid{ block, {} };
	for (; block.isValid() && md::tableLine(block.text()); block = block.next())
		grid.lines.append(block.text());
	if (grid.lines.size() < 2 ||
		!md::divider.match(grid.lines.at(1)).hasMatch())
		return std::nullopt;
	return grid;
}
void writeGrid(Editor& editor, const Grid& grid)
{
	QTextCursor change(editor.document());
	const int start = grid.first.position();
	const auto last = editor.document()->findBlockByNumber(
	  grid.first.blockNumber() + int(grid.lines.size()) - 1);
	change.setPosition(start);
	change.setPosition(last.position() + last.length() - 1,
					   QTextCursor::KeepAnchor);
	change.insertText(grid.lines.join('\n'));
}
int cellStart(const QString& line, int column)
{
	const auto edges = md::cellDelimiters(line);
	const auto at = edges.value(column) + 1;
	return int(at) + int(at < line.size() && line.at(at) == ' ');
}
} // namespace

void Editor::moveTableRow(int from, int to)
{
	auto grid = gridAround(textCursor().block());
	// The header and the line of dashes stay in place.
	if (!grid || isReadOnly() || from == to || from < 2 || to < 2 ||
		from >= grid->lines.size() || to >= grid->lines.size())
		return;
	const int start = grid->first.position();
	grid->lines.move(from, to);
	writeGrid(*this, *grid);
	int position = start;
	for (int i = 0; i < to; ++i)
		position += int(grid->lines.at(i).size()) + 1;
	jump(position + cellStart(grid->lines.at(to), 0));
}
void Editor::moveTableColumn(int from, int to)
{
	auto grid = gridAround(textCursor().block());
	if (!grid || isReadOnly() || from == to || from < 0 || to < 0)
		return;
	for (auto& line : grid->lines)
	{
		auto cells = md::cells(line);
		if (from >= cells.size() || to >= cells.size())
			return;
		cells.move(from, to);
		qsizetype indent = 0;
		while (line.at(indent).isSpace())
			++indent;
		line = line.first(indent) + md::row(cells);
	}
	const int start = grid->first.position();
	writeGrid(*this, *grid);
	jump(start + cellStart(grid->lines.first(), to));
}
