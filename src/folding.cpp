// Headings in the editor: their level, and hiding the text below them. A fold
// belongs to the view and never touches the text.
#include "editor.h"
#include "preferences.h"
#include <QPainter>
#include <QScrollBar>
#include <QSet>

int md::headingDepth(const QTextBlock& block)
{
	if (!block.isValid() || block.userState() > 0 ||
		block.previous().userState() > 0 || block.length() > 16001)
		return 0;
	const auto line = block.text();
	if (const auto title = header.match(line); title.hasMatch())
		return int(title.capturedLength(1));
	const auto before = block.previous();
	if (before.isValid() && !before.text().trimmed().isEmpty() &&
		before.userState() <= 0 && !header.match(before.text()).hasMatch() &&
		!before.text().startsWith(u"---"))
		return 0;
	return underlined(line, block.next().text());
}
double md::textSize(const QTextBlock& block)
{
	static const QList<double> ratios{ 1, 1.875, 1.5, 1.25, 1.125, 1, 1 };
	return 16 * ratios.value(headingDepth(block), 1);
}

void Editor::toggleFold()
{
	if (raw)
		return;
	auto block = textCursor().block();
	while (block.isValid() && !md::headingDepth(block))
		block = block.previous();
	if (!block.isValid())
		return;
	if (!block.userData())
		block.setUserData(new LineData);
	auto& facts = *static_cast<LineData*>(block.userData());
	facts.folded = !facts.folded;
	folds += facts.folded ? 1 : -1;
	if (facts.folded && textCursor().block() != block)
		jump(block.position() + block.length() - 1);
	layoutFolds();
}
void Editor::foldAll(bool fold)
{
	if (raw)
		return;
	folds = 0;
	for (auto block = document()->begin(); block.isValid();
		 block = block.next())
	{
		if (!md::headingDepth(block))
			continue;
		if (!block.userData())
			block.setUserData(new LineData);
		static_cast<LineData*>(block.userData())->folded = fold;
		folds += int(fold);
	}
	if (fold)
	{
		auto block = textCursor().block();
		while (block.previous().isValid() && !md::headingDepth(block))
			block = block.previous();
		for (auto up = block.previous(); up.isValid(); up = up.previous())
			if (const int depth = md::headingDepth(up);
				depth && depth < md::headingDepth(block))
				block = up;
		if (block != textCursor().block())
			jump(block.position() + block.length() - 1);
	}
	layoutFolds();
}
QList<int> Editor::foldedLines() const
{
	QList<int> lines;
	for (auto block = document()->begin(); folds && block.isValid();
		 block = block.next())
		if (const auto facts = static_cast<LineData*>(block.userData());
			facts && facts->folded)
			lines.append(block.blockNumber());
	return lines;
}
void Editor::setFoldedLines(const QList<int>& lines)
{
	for (const int line : lines)
	{
		auto block = document()->findBlockByNumber(line);
		// The file may have changed since.
		if (!md::headingDepth(block))
			continue;
		if (!block.userData())
			block.setUserData(new LineData);
		static_cast<LineData*>(block.userData())->folded = true;
	}
	layoutFolds();
}
void Editor::layoutFolds()
{
	QSet<int> drawn;
	for (const auto& block : std::as_const(folded))
		if (block.isValid())
			drawn.insert(block.blockNumber());
	int hidden = 0, first = -1, count = 0;
	for (auto block = document()->begin(); block.isValid();
		 block = block.next())
	{
		const auto facts = static_cast<LineData*>(block.userData());
		const bool wanted = !raw && facts && facts->folded;
		if (hidden || wanted)
		{
			const int depth = md::headingDepth(block);
			if (depth && depth <= hidden)
				hidden = 0;
			if (facts && facts->folded && !depth)
				facts->folded = false;
			count += int(facts && facts->folded);
			const bool visible =
			  !hidden && !drawn.contains(block.blockNumber());
			if (block.isVisible() != visible)
			{
				block.setVisible(visible);
				if (first < 0)
					first = block.position();
			}
			if (!hidden && wanted && depth)
				hidden = depth;
			continue;
		}
		count += int(facts && facts->folded);
		if (!block.isVisible() && !drawn.contains(block.blockNumber()))
		{
			block.setVisible(true);
			if (first < 0)
				first = block.position();
		}
	}
	folds = count;
	if (first >= 0)
	{
		document()->markContentsDirty(first,
									  document()->characterCount() - first);
		viewport()->update();
	}
}
void Editor::revealFolded()
{
	const auto target = textCursor().block();
	if (!folds || raw || target.isVisible())
		return;
	int limit = 7;
	bool changed = false;
	// Open every heading above this line that contains it.
	for (auto block = target; block.isValid() && limit > 1;
		 block = block.previous())
	{
		const int depth = md::headingDepth(block);
		if (!depth || depth >= limit)
			continue;
		if (block != target)
			if (const auto facts = static_cast<LineData*>(block.userData());
				facts && facts->folded)
			{
				facts->folded = false;
				changed = true;
			}
		limit = depth;
	}
	if (changed)
		layoutFolds();
}
bool Editor::foldAt(QPointF point)
{
	const auto block = blockAt(point.y());
	const auto x =
	  mirrored(block) ? viewport()->width() - point.x() : point.x();
	if (raw || !md::headingDepth(block) || x < viewport()->width() - 30 * zoom)
		return false;
	auto cursor = textCursor();
	cursor.setPosition(block.position() + block.length() - 1);
	setTextCursor(cursor);
	toggleFold();
	return true;
}
void Editor::paintHeading(QPainter& painter,
						  const QTextBlock& block,
						  QRectF rect)
{
	const int depth = md::headingDepth(block);
	if (!depth)
		return;
	if (const auto line =
		  block.layout()->lineAt(qMax(0, block.layout()->lineCount() - 1));
		depth == 1 && line.isValid())
		painter.fillRect(
		  QRectF(0,
				 qRound(rect.top() + line.y() + line.height() + 3 * zoom),
				 rect.width(),
				 1),
		  colors.rule);
	const auto facts = static_cast<LineData*>(block.userData());
	const bool closed = facts && facts->folded;
	if (!closed && hovered != block.blockNumber())
		return;
	const auto line = block.layout()->lineAt(0);
	const auto z = zoom;
	const bool left = mirrored(block);
	const QPointF center(left ? 14 * z : rect.width() - 14 * z,
						 rect.top() + line.y() + line.ascent() - 5 * z);
	painter.setPen(QPen(closed ? colors.accent : colors.muted,
						1.6 * z,
						Qt::SolidLine,
						Qt::RoundCap,
						Qt::RoundJoin));
	if (closed)
	{
		const auto tip = (left ? -2.5 : 2.5) * z;
		painter.drawPolyline(QPolygonF{ center + QPointF(-tip, -5 * z),
										center + QPointF(tip, 0),
										center + QPointF(-tip, 5 * z) });
	}
	else
		painter.drawPolyline(QPolygonF{ center + QPointF(-5 * z, -2.5 * z),
										center + QPointF(0, 2.5 * z),
										center + QPointF(5 * z, -2.5 * z) });
}
