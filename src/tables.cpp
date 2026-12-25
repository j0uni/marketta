#include "editor.h"
#include "preferences.h"
#include <QAbstractTextDocumentLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTextLayout>
#include <utility>

bool md::tableDivider(const QTextBlock& block)
{
	return block.isValid() && md::divider.match(block.text()).hasMatch() &&
		   md::tableLine(block.previous().text()) &&
		   !md::tableLine(block.previous().previous().text());
}

namespace
{
// Document offsets between the pipes, excluding the conventional padding.
// Keep an insertion point even in compact empty cells such as ||.
struct Cell
{
	int start;
	int end;
};

QList<Cell> rowCells(const QTextBlock& block)
{
	const auto text = block.text();
	QList<Cell> cells;
	const auto edges = md::cellDelimiters(text);
	for (qsizetype i = 1; i < edges.size(); ++i)
	{
		int start = int(edges.at(i - 1)) + 1;
		int end = int(edges.at(i));
		if (start < end && text.at(start) == ' ')
			++start;
		if (start < end && text.at(end - 1) == ' ')
			--end;
		cells.append({ block.position() + start, block.position() + end });
	}
	return cells;
}

int columnAt(const QList<Cell>& cells, int position)
{
	int column = 0;
	while (column + 1 < cells.size() && cells.at(column + 1).start <= position)
		++column;
	return column;
}

QTextBlock alignmentRow(const QTextBlock& block)
{
	if (md::tableDivider(block.next()))
		return block.next();
	auto previous = block.previous();
	for (int i = 0; i < Editor::maxTableRows && previous.isValid(); ++i)
	{
		if (!md::tableLine(previous.text()))
			break;
		if (md::tableDivider(previous))
			return previous;
		previous = previous.previous();
	}
	return {};
}

Qt::Alignment cellAlignment(const QString& marker)
{
	if (!marker.endsWith(':'))
		return Qt::AlignLeft;
	return marker.startsWith(':') ? Qt::AlignHCenter : Qt::AlignRight;
}

QRectF textBox(QRectF cell)
{
	const auto pad = qMin(13.0, cell.width() / 6);
	return cell.adjusted(pad, 0, -pad, 0);
}

// Use the same glyph positions for hit testing, selection and the caret.
struct CellText
{
	QTextLayout layout;
	QPointF origin;
	qreal height = 0;

	CellText(const QString& text,
			 const QFont& font,
			 QRectF box,
			 Qt::Alignment align)
	  : layout(text, font)
	{
		QTextOption option(align);
		if (preferences().rightToLeft)
			option.setTextDirection(Qt::RightToLeft);
		option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
		layout.setTextOption(option);
		layout.beginLayout();
		for (auto line = layout.createLine(); line.isValid();
			 line = layout.createLine())
		{
			line.setLineWidth(qMax(1.0, box.width()));
			line.setPosition({ 0, height });
			height += line.height();
		}
		layout.endLayout();
		origin = { box.left(),
				   box.top() + qMax(0.0, (box.height() - height) / 2) };
	}

	int position(QPointF point) const
	{
		point -= origin;
		int index = 0;
		while (index + 1 < layout.lineCount() &&
			   point.y() >= layout.lineAt(index + 1).y())
			++index;
		return linePosition(index, point.x());
	}

	int linePosition(int index, qreal x) const
	{
		const auto line = layout.lineAt(index);
		const int position = line.xToCursor(x);
		// The end of a wrapped line is also the start of the next one.
		const int end = line.textStart() + line.textLength();
		return index + 1 < layout.lineCount() && position >= end
				 ? qMax(line.textStart(), end - 1)
				 : position;
	}
};

// The place of a column from the left.
qsizetype place(qsizetype column, qsizetype columns)
{
	return preferences().rightToLeft ? columns - 1 - column : column;
}

QString rendered(const QString& source)
{
	return md::withEmoji(md::plain(source.trimmed().replace("\\|", "|")));
}

bool headerRow(const QTextBlock& block)
{
	return md::tableDivider(block.next());
}

QFont cellFont(const Editor& editor, const QTextBlock& block)
{
	auto font = editor.colors.font(15 * editor.zoom);
	font.setBold(headerRow(block));
	return font;
}
} // namespace

bool Editor::gridRow(const QTextBlock& block) const
{
	if (raw || !block.isValid() || block.previous().userState() > 0 ||
		block.length() > 16001 || !md::tableLine(block.text()))
		return false;
	// Keep a lone header editable while the user is still typing its pipes.
	return md::tableLine(block.previous().text()) ||
		   md::tableLine(block.next().text());
}

qreal Editor::rowHeight(const QTextBlock& block) const
{
	const auto cells = rowCells(block);
	if (cells.isEmpty())
		return 0;
	const auto cursor = textCursor();
	const int current = cursor.block() == block && !isReadOnly()
						  ? columnAt(cells, cursor.position())
						  : -1;
	const auto line = block.text();
	const auto font = cellFont(*this, block);
	const auto box =
	  textBox({ 0, 0, viewport()->width() / qreal(cells.size()), 0 });
	qreal height = 0;
	for (int i = 0; i < cells.size(); ++i)
	{
		const auto range = cells.at(i);
		const auto text =
		  line.mid(range.start - block.position(), range.end - range.start);
		const CellText content(
		  i == current ? text : rendered(text), font, box, Qt::AlignLeft);
		height = qMax(height, content.height);
	}
	return height + 14 * zoom;
}

QRectF Editor::rowRect(const QTextBlock& block) const
{
	const auto layout = document()->documentLayout();
	auto rect = layout->blockBoundingRect(block);
	auto next = block.next();
	if (md::tableDivider(next))
		next = next.next();
	if (next.isValid())
		rect.setBottom(
		  qMax(rect.bottom(), layout->blockBoundingRect(next).top()));
	rect.setLeft(0);
	rect.setWidth(viewport()->width());
	return rect.translated(0, -verticalScrollBar()->value());
}

std::optional<int> Editor::cellLineStep(int step) const
{
	const auto cursor = textCursor();
	const auto block = cursor.block();
	const auto cells = rowCells(block);
	if (cells.isEmpty())
		return std::nullopt;
	const auto range = cells.at(columnAt(cells, cursor.position()));
	const auto box =
	  textBox({ 0, 0, viewport()->width() / qreal(cells.size()), 0 });
	const CellText content(
	  block.text().mid(range.start - block.position(), range.end - range.start),
	  cellFont(*this, block),
	  box,
	  Qt::AlignLeft);
	const int offset =
	  qBound(range.start, cursor.position(), range.end) - range.start;
	const auto line = content.layout.lineForTextPosition(offset);
	const int target = line.isValid() ? line.lineNumber() + step : -1;
	if (target < 0 || target >= content.layout.lineCount())
		return std::nullopt;
	return range.start + content.linePosition(target, line.cursorToX(offset));
}

void Editor::paintTableRow(QPainter& painter, const QTextBlock& block) const
{
	if (md::tableDivider(block))
		return;
	const auto cells = rowCells(block);
	if (cells.isEmpty())
		return;
	const auto separator = alignmentRow(block);
	const auto aligns = md::cells(separator.text());
	const bool head = headerRow(block);
	const auto rect = rowRect(block);
	const auto font = cellFont(*this, block);
	const auto line = block.text();
	const auto cursor = textCursor();
	const int current = cursor.block() == block && !isReadOnly() && hasFocus()
						  ? columnAt(cells, cursor.position())
						  : -1;
	const auto width = rect.width() / qreal(cells.size());
	for (int i = 0; i < cells.size(); ++i)
	{
		const auto range = cells.at(i);
		const auto text =
		  line.mid(range.start - block.position(), range.end - range.start);
		const QRectF cell(rect.left() + qreal(place(i, cells.size())) * width,
						  rect.top(),
						  width,
						  rect.height());
		const auto box = textBox(cell);
		const auto side = cellAlignment(aligns.value(i));
		painter.fillRect(QRectF(cell.left(), cell.bottom() - 1, width, 1),
						 head ? colors.border : colors.rule);
		painter.setPen(colors.ink);
		const int first = qMax(range.start, cursor.selectionStart());
		const int lastSelected = qMin(range.end, cursor.selectionEnd());
		if (i != current && first >= lastSelected)
		{
			const CellText content(rendered(text), font, box, side);
			painter.save();
			painter.setClipRect(cell);
			content.layout.draw(&painter, content.origin);
			painter.restore();
			continue;
		}
		painter.save();
		painter.setClipRect(cell.adjusted(1, 1, -1, -1));
		const int caret =
		  qBound(range.start, cursor.position(), range.end) - range.start;
		const CellText content(text, font, box, side);
		QList<QTextLayout::FormatRange> marks;
		if (first < lastSelected)
		{
			QTextCharFormat format;
			format.setBackground(colors.selected);
			marks.append({ first - range.start, lastSelected - first, format });
		}
		content.layout.draw(&painter, content.origin, marks);
		if (i == current && !cursor.hasSelection())
			content.layout.drawCursor(&painter, content.origin, caret);
		painter.restore();
		if (i == current)
		{
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(colors.accent, 1.5));
			painter.drawRect(cell.adjusted(0.75, 0.75, -0.75, -0.75));
		}
	}
}

std::optional<int> Editor::tablePosition(QPoint point) const
{
	auto block = blockAt(point.y());
	if (!gridRow(block))
		return std::nullopt;
	if (md::tableDivider(block))
		block = block.previous();
	const auto cells = rowCells(block);
	if (cells.isEmpty())
		return std::nullopt;
	const auto rect = rowRect(block);
	const auto width = rect.width() / qreal(cells.size());
	if (width <= 0)
		return std::nullopt;
	const auto side = place(
	  qBound(0, int((point.x() - rect.left()) / width), int(cells.size() - 1)),
	  cells.size());
	const int col = int(side);
	const auto range = cells.at(col);
	const auto separator = alignmentRow(block);
	const auto box =
	  textBox({ rect.left() + qreal(place(col, cells.size())) * width,
				rect.top(),
				width,
				rect.height() });
	const auto text =
	  block.text().mid(range.start - block.position(), range.end - range.start);
	const CellText content(
	  text,
	  cellFont(*this, block),
	  box,
	  cellAlignment(md::cells(separator.text()).value(col)));
	return range.start + content.position(point);
}

void Editor::mouseMoveEvent(QMouseEvent* event)
{
	if (!event->buttons())
	{
		const auto block = blockAt(event->position().y());
		const int now =
		  !raw && md::headingDepth(block) ? block.blockNumber() : -1;
		if (std::exchange(hovered, now) != now)
			viewport()->update();
	}
	if (!selectingCell || !(event->buttons() & Qt::LeftButton))
	{
		auto move = snapped(*event);
		return QTextEdit::mouseMoveEvent(&move);
	}
	auto cursor = textCursor();
	const auto position = tablePosition(event->pos());
	cursor.setPosition(
	  position.value_or(
		cursorForPosition(snapped(event->position())).position()),
	  QTextCursor::KeepAnchor);
	setTextCursor(cursor);
}

void Editor::mouseReleaseEvent(QMouseEvent* event)
{
	selectingCell = false;
	QTextEdit::mouseReleaseEvent(event);
}

void Editor::mouseDoubleClickEvent(QMouseEvent* event)
{
	if (const auto position = tablePosition(event->pos());
		position && event->button() == Qt::LeftButton)
	{
		auto cursor = textCursor();
		cursor.setPosition(*position);
		const auto cells = rowCells(cursor.block());
		if (cells.isEmpty())
			return;
		const auto range = cells.at(columnAt(cells, *position));
		cursor.setPosition(range.start);
		cursor.setPosition(range.end, QTextCursor::KeepAnchor);
		setTextCursor(cursor);
		return;
	}
	auto click = snapped(*event);
	QTextEdit::mouseDoubleClickEvent(&click);
}

void Editor::placeCellCursor()
{
	auto cursor = textCursor();
	const auto block = cursor.block();
	if (cursor.hasSelection() || !gridRow(block))
		return;
	const int col = columnAt(rowCells(block), cursor.position());
	const auto cells =
	  rowCells(md::tableDivider(block) ? block.previous() : block);
	if (cells.isEmpty())
		return;
	const auto cell = cells.at(qMin(col, int(cells.size()) - 1));
	const int position = qBound(cell.start, cursor.position(), cell.end);
	if (position != cursor.position())
		jump(position);
}

bool Editor::tableKey(QKeyEvent* event)
{
	auto cursor = textCursor();
	if (!gridRow(cursor.block()))
		return false;
	if (md::tableDivider(cursor.block()) && !cursor.hasSelection())
	{
		placeCellCursor();
		cursor = textCursor();
	}
	const auto block = cursor.block();
	const auto cells = rowCells(block);
	if (cells.isEmpty())
		return false;
	const auto key = event->key();
	const auto mods = event->modifiers();
	const bool shift = mods.testFlag(Qt::ShiftModifier);
	const int col = columnAt(cells, cursor.position());
	const auto cell = cells.at(col);
	const bool tab = key == Qt::Key_Tab || key == Qt::Key_Backtab;
	const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
	const bool vertical = key == Qt::Key_Up || key == Qt::Key_Down;
	if ((tab || enter || vertical) &&
		(mods == Qt::NoModifier || mods == Qt::ShiftModifier))
	{
		const bool back = tab ? shift || key == Qt::Key_Backtab
							  : key == Qt::Key_Up || (enter && shift);
		const int step = back ? -1 : 1;
		if (vertical && !shift)
			if (const auto position = cellLineStep(step))
			{
				jump(*position);
				return true;
			}
		if (tab && col + step >= 0 && col + step < cells.size())
		{
			jump(cells.at(col + step).start);
			return true;
		}
		auto next = back ? block.previous() : block.next();
		if (md::tableDivider(next))
			next = back ? next.previous() : next.next();
		if (gridRow(next))
		{
			const auto adjacent = rowCells(next);
			const int target = tab ? (back ? int(adjacent.size()) - 1 : 0)
								   : qMin(col, int(adjacent.size()) - 1);
			if (!adjacent.isEmpty())
				jump(adjacent.at(target).start);
		}
		else if (tab && !back)
			editTable(TableOp::AddRow);
		else if (next.isValid())
			jump(next.position() + (back ? next.length() - 1 : 0));
		else if (enter && !back)
		{
			cursor.movePosition(QTextCursor::EndOfBlock);
			cursor.insertBlock();
			setTextCursor(cursor);
		}
		return true;
	}
	if (cursor.selectionStart() < cell.start ||
		cursor.selectionEnd() > cell.end)
	{
		if (cursor.hasSelection())
			return false;
		cursor.setPosition(qBound(cell.start, cursor.position(), cell.end));
		setTextCursor(cursor);
	}
	if (key == Qt::Key_Home || key == Qt::Key_End ||
		event->matches(QKeySequence::MoveToStartOfLine) ||
		event->matches(QKeySequence::MoveToEndOfLine))
	{
		const bool start = key == Qt::Key_Home ||
						   event->matches(QKeySequence::MoveToStartOfLine);
		cursor.setPosition(start ? cell.start : cell.end,
						   shift ? QTextCursor::KeepAnchor
								 : QTextCursor::MoveAnchor);
		setTextCursor(cursor);
		return true;
	}
	if (!cursor.hasSelection())
	{
		if (cursor.position() == cell.start &&
			(key == Qt::Key_Backspace || key == Qt::Key_Left))
			return true;
		if (cursor.position() == cell.end &&
			(key == Qt::Key_Delete || key == Qt::Key_Right))
			return true;
	}
	if (event->text() == "|")
	{
		insertPlainText("\\|");
		return true;
	}
	return false;
}

void Editor::insertTable(int rows, int cols)
{
	if (rows < 1 || rows > maxTableRows || cols < 1 ||
		cols > md::maxTableColumns || isReadOnly())
		return;
	QStringList names;
	for (int col = 1; col <= cols; ++col)
		names.append("Column " + QString::number(col));
	QString table = md::row(names) + "\n" + md::row(QStringList(cols, "---"));
	const auto blank = "\n" + md::row(QStringList(cols, QString{}));
	table += blank.repeated(rows);
	insertBlock(table + "\n");
}
void Editor::editTable(TableOp op)
{
	if (isReadOnly())
		return;
	auto c = textCursor();
	auto a = c.block(), b = a;
	if (!md::tableLine(a.text()))
		return;
	while (a.previous().isValid() && md::tableLine(a.previous().text()))
		a = a.previous();
	while (b.next().isValid() && md::tableLine(b.next().text()))
		b = b.next();
	// The header and alignment separator precede the body rows.
	const int bodyRows = b.blockNumber() - a.blockNumber() - 1;
	const bool addRow = op == TableOp::AddRow || op == TableOp::AddRowBefore;
	if (bodyRows > maxTableRows || (addRow && bodyRows == maxTableRows))
		return;
	QList<QStringList> grid;
	for (auto line = a; line.isValid(); line = line.next())
	{
		grid.append(md::cells(line.text()));
		if (line == b)
			break;
	}
	int row = c.blockNumber() - a.blockNumber();
	const int width = int(grid.first().size());
	if (width < 1 || width > md::maxTableColumns || grid.size() < 2 ||
		!md::divider.match(a.next().text()).hasMatch())
		return;
	for (const auto& r : grid)
		if (r.size() != width)
			return;
	const int col = columnAt(rowCells(c.block()), c.position());
	if (addRow)
	{
		row = qMax(2, row + int(op == TableOp::AddRow));
		grid.insert(row, QStringList(width, QString{}));
	}
	else if (op == TableOp::RemoveRow)
	{
		if (row < 2 || grid.size() <= 3)
			return;
		grid.removeAt(row);
		row = qMin(row, int(grid.size() - 1));
	}
	else if (op == TableOp::Up || op == TableOp::Down)
	{
		const int to = row + (op == TableOp::Up ? -1 : 1);
		if (row < 2 || to < 2 || to >= grid.size())
			return;
		grid.swapItemsAt(row, to);
		row = to;
	}
	else if (op == TableOp::Left || op == TableOp::Center ||
			 op == TableOp::Right)
	{
		grid[1][col] = op == TableOp::Left	  ? ":---"
					   : op == TableOp::Right ? "---:"
											  : ":---:";
	}
	else
	{
		const bool addColumn =
		  op == TableOp::AddColumn || op == TableOp::AddColumnBefore;
		const int step = op == TableOp::ShiftLeft ? -1 : 1;
		if ((addColumn && width == md::maxTableColumns) ||
			(op == TableOp::RemoveColumn && width == 1) ||
			(op == TableOp::ShiftLeft && col == 0) ||
			(op == TableOp::ShiftRight && col == width - 1))
			return;
		for (int i = 0; i < grid.size(); ++i)
		{
			if (addColumn)
				grid[i].insert(col + int(op == TableOp::AddColumn),
							   i == 1 ? "---" : "");
			else if (op == TableOp::RemoveColumn)
				grid[i].removeAt(col);
			else if (op == TableOp::ShiftLeft || op == TableOp::ShiftRight)
				grid[i].swapItemsAt(col, col + step);
		}
	}
	QStringList rebuilt;
	for (const auto& r : grid)
		rebuilt.append(md::row(r));
	const auto position = a.position();
	c.setPosition(position);
	c.setPosition(b.position() + b.length() - 1, QTextCursor::KeepAnchor);
	c.insertText(rebuilt.join('\n'));
	const auto first = document()->findBlock(position);
	const auto target =
	  document()->findBlockByNumber(first.blockNumber() + row);
	const auto cells = rowCells(target);
	if (!cells.isEmpty())
	{
		int column = addRow ? 0 : col;
		if (op == TableOp::AddColumn || op == TableOp::ShiftRight)
			++column;
		else if (op == TableOp::ShiftLeft)
			--column;
		jump(cells.at(qBound(0, column, int(cells.size()) - 1)).start);
	}
}
QRectF Editor::caretRect(int position) const
{
	const auto block = document()->findBlock(position);
	if (!gridRow(block))
	{
		QTextCursor cursor(document());
		cursor.setPosition(position);
		return cursorRect(cursor);
	}
	const auto line = md::tableDivider(block) ? block.previous() : block;
	const auto cells = rowCells(line);
	if (cells.isEmpty())
		return rowRect(block);
	const int column = columnAt(cells, position);
	const auto range = cells.at(column);
	const auto rect = rowRect(line);
	const auto width = rect.width() / qreal(cells.size());
	const CellText content(
	  line.text().mid(range.start - line.position(), range.end - range.start),
	  cellFont(*this, line),
	  textBox({ rect.left() + qreal(place(column, cells.size())) * width,
				rect.top(),
				width,
				rect.height() }),
	  cellAlignment(md::cells(alignmentRow(line).text()).value(column)));
	const int offset = qBound(range.start, position, range.end) - range.start;
	const auto part = content.layout.lineForTextPosition(offset);
	if (!part.isValid())
		return rect;
	return { content.origin +
			   QPointF(part.cursorToX(offset), part.y()),
			 QSizeF(1, part.height()) };
}
std::optional<Editor::TablePlace> Editor::tablePlace(QPoint point) const
{
	auto block = blockAt(point.y());
	if (!gridRow(block))
		return std::nullopt;
	if (md::tableDivider(block))
		block = block.previous();
	const auto separator = alignmentRow(block);
	const auto cells = rowCells(block);
	const auto rect = rowRect(block);
	if (!separator.isValid() || cells.isEmpty() || rect.width() <= 0 ||
		point.y() > rect.bottom())
		return std::nullopt;
	TablePlace found;
	found.first = separator.previous();
	found.row = block.blockNumber() - found.first.blockNumber();
	found.rows = found.row + 1;
	for (auto next = block.next(); md::tableLine(next.text());
		 next = next.next())
		++found.rows;
	found.columns = int(cells.size());
	const auto width = rect.width() / found.columns;
	const int slot =
	  qBound(0, int((point.x() - rect.left()) / width), found.columns - 1);
	found.column = int(place(slot, found.columns));
	found.cell = {
		rect.left() + slot * width, rect.top(), width, rect.height()
	};
	return found;
}
