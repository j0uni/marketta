// HTML blocks shown as they look, and other editing of Markdown blocks. An HTML
// block goes through the export, which removes everything unsafe, and
// QTextDocument draws the result. The text of the note never changes.
#include "editor.h"
#include "preferences.h"
#include "structure.h"
#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QScrollBar>
#include <QUrl>
#include <utility>

namespace
{
constexpr int maxHtmlLength = 100000;
constexpr double htmlPadding = 6;

// Elements that QTextDocument does not know.
QString readable(QString page)
{
	static const QRegularExpression summary(R"(<summary[^>]*>)");
	static const QRegularExpression details(R"(<(/?)details[^>]*>)");
	page.replace(summary, QStringLiteral("<p><b>▾ "));
	page.replace("</summary>", "</b></p>");
	page.replace(details, "<\\1div>");
	return page;
}
} // namespace

bool Editor::htmlAnchor(const QTextBlock& block) const
{
	const auto entry = diagramAnchors.constFind(block.blockNumber());
	return entry != diagramAnchors.cend() && diagrams.at(entry.value()).html &&
		   block.text().trimmed().startsWith('<');
}
const QTextDocument* Editor::htmlView(const md::Diagram& block) const
{
	if (block.source.size() > maxHtmlLength)
		return nullptr;
	const auto now = QStringLiteral("%1 %2 %3 %4")
						.arg(colors.name)
						.arg(zoom)
						.arg(viewport()->width())
						.arg(height());
	if (std::exchange(htmlLook, now) != now || htmlViews.size() > 1000)
		htmlViews.clear();
	if (const auto known = htmlViews.constFind(block.source);
		known != htmlViews.cend())
		return known->get();
	auto& view = htmlViews[block.source];
	if (!md::showsHtml(block.source))
		return nullptr;
	const auto page = std::make_shared<PrintDocument>(nullptr);
	page->setUndoRedoEnabled(false);
	const double width = qMax(50.0, viewport()->width() / zoom);
	bool complete = true;
	md::HtmlOptions options;
	options.css = "p,table,ul,ol{margin:6px 0}kbd{background:" +
				  colors.stripe.name() +
				  "}ins{text-decoration:underline}"
				  "del,s,strike{text-decoration:line-through}"
				  // Lines between rows only, as in Markdown tables.
				  "th,td{border:none;border-bottom:1px solid " +
				  colors.rule.name() +
				  "}th{background:none;border-bottom-color:" +
				  colors.border.name() + '}';
	// An alignment in the source must win.
	if (!block.source.contains("align", Qt::CaseInsensitive))
		options.css += "th{text-align:left}";
	options.image = [&](const QString& source)
	{
		auto image = picture(source);
		if (image.isNull())
			complete = false;
		else
		{
			const QSizeF room(width - 8, qMax(160, height() * 3 / 4));
			if (image.width() > room.width() || image.height() > room.height())
				image = image.scaled(room.toSize(),
									 Qt::KeepAspectRatio,
									 Qt::SmoothTransformation);
			page->addResource(
			  QTextDocument::ImageResource, QUrl(source), image);
		}
		return source;
	};
	page->setHtml(readable(md::html(
	  block.source, colors, true, {}, md::Layout::Print, options)));
	page->setTextWidth(width);
	// The source is better than half a table or a missing picture.
	if (!complete || page->size().width() > width + 1 ||
		page->size().height() > 8000)
		return nullptr;
	view = page;
	return view.get();
}
int Editor::htmlHeight(const md::Diagram& block) const
{
	const auto view = htmlView(block);
	return view ? qCeil((view->size().height() + 2 * htmlPadding) * zoom) : 0;
}
void Editor::paintHtml(QPainter& painter,
					   const md::Diagram& block,
					   QRectF rect) const
{
	const auto view = htmlView(block);
	if (!view)
		return;
	painter.translate(rect.left(), rect.top() + htmlPadding * zoom);
	painter.scale(zoom, zoom);
	QAbstractTextDocumentLayout::PaintContext context;
	context.palette.setColor(QPalette::Text, colors.ink);
	context.clip = QRectF(QPointF{}, view->size());
	view->documentLayout()->draw(&painter, context);
}
bool Editor::followHtmlLink(QPointF point)
{
	const auto block = blockAt(point.y());
	if (raw || !htmlAnchor(block))
		return false;
	const auto view =
	  htmlView(diagrams.at(diagramAnchors.value(block.blockNumber())));
	if (!view)
		return false;
	const auto top =
	  document()->documentLayout()->blockBoundingRect(block).top() -
	  verticalScrollBar()->value() + htmlPadding * zoom;
	const auto address = view->documentLayout()->anchorAt(
	  QPointF(point.x(), point.y() - top) / zoom);
	if (address.isEmpty())
		return false;
	emit linkRequested(QUrl(address));
	return true;
}

void Editor::followMarkdown()
{
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			[this](const Preferences& before)
			{
				const auto& now = preferences();
				const auto switches = [](const Preferences& p)
				{
					return QList<bool>{
						p.superSubScript,	   p.footnotes,
						p.highlight,		   p.alerts,
						p.mathDollars,		   p.mathGfm,
						p.mathSingleBackslash, p.mathDoubleBackslash,
						p.fancyLists,		   p.inlineDiff,
						p.multilineQuotes,	   p.cjkEmphasis,
						p.renderHtml,		   p.remoteImages
					};
				};
				if (switches(before) == switches(now))
					return;
				htmlViews.clear();
				look = {};
				refreshFormats();
				syncIndents();
				scanDiagrams();
			});
}

void Editor::paintOuterMarks(QPainter& painter,
							 const QTextBlock& block,
							 const QRegularExpressionMatch& item,
							 QRectF rect) const
{
	const auto z = zoom;
	const auto line = block.layout()->lineAt(0);
	const auto baseline = rect.top() + line.y() + line.ascent();
	const int quote = md::inQuote(block) ? 19 : 0;
	const bool right = mirrored(block);
	// The left edge of something this wide after x.
	const auto across = [&](qreal x, qreal wide)
	{ return right ? rect.width() - x - wide : x; };
	auto alert = md::quoteAlert(block);
	for (const auto& mark : md::outerMarks(item))
	{
		const auto x = qMin(160.0, mark.x + quote) * z;
		if (mark.text == ">")
			painter.fillRect(
			  QRectF(across(x, 3 * z), rect.top(), 3 * z, rect.height()),
			  // The first mark is the frame of an alert.
			  alert ? std::exchange(alert, nullptr)->color : colors.border);
		else if (mark.text.size() == 1)
		{
			painter.setPen(Qt::NoPen);
			painter.setBrush(colors.ink);
			painter.drawEllipse(
			  QPointF(across(x + 13 * z, 0), baseline - 5.5 * z), 2.6 * z, 2.6 * z);
		}
		else
		{
			const auto face = colors.font(16 * z);
			painter.setFont(face);
			painter.setPen(colors.ink);
			painter.drawText(
			  QPointF(
				across(x, QFontMetricsF(face).horizontalAdvance(mark.text)),
				baseline),
			  mark.text);
		}
	}
}

bool Editor::shiftListItem(bool out)
{
	auto cursor = textCursor();
	const auto block = cursor.block();
	if (raw || !preferences().fancyLists ||
		block != document()->findBlock(cursor.anchor()) ||
		!md::listItem(block).hasMatch())
		return false;
	const auto belongs = [](const QTextBlock& line)
	{
		const auto text = line.text();
		return text.trimmed().isEmpty() || text.startsWith(' ') ||
			   text.startsWith('\t') || md::list.match(text).hasMatch();
	};
	auto first = block, bottom = block;
	while (first.previous().isValid() && belongs(first.previous()))
		first = first.previous();
	while (bottom.next().isValid() && belongs(bottom.next()))
		bottom = bottom.next();
	while (first != block && !md::list.match(first.text()).hasMatch())
		first = first.next();
	QStringList lines;
	for (auto line = first;; line = line.next())
	{
		lines.append(line.text());
		if (line == bottom)
			break;
	}
	const int row = block.blockNumber() - first.blockNumber();
	const auto moved = md::shiftItem(lines, row, out);
	if (!moved)
		return false;
	const int start = first.blockNumber();
	const auto fromEnd = block.length() - 1 - cursor.positionInBlock();
	cursor.beginEditBlock();
	for (int i = 0; i < lines.size(); ++i)
	{
		const auto &before = lines.at(i), &after = moved->at(i);
		if (before == after)
			continue;
		// Only the mark and the space around it differ.
		qsizetype same = 0;
		const auto shorter = qMin(before.size(), after.size());
		while (same < shorter && before.at(before.size() - 1 - same) ==
								   after.at(after.size() - 1 - same))
			++same;
		const auto place = document()->findBlockByNumber(start + i).position();
		cursor.setPosition(place);
		cursor.setPosition(place + int(before.size() - same),
						   QTextCursor::KeepAnchor);
		cursor.insertText(after.first(after.size() - same));
	}
	cursor.endEditBlock();
	const auto line = document()->findBlockByNumber(start + row);
	cursor.setPosition(line.position() +
					   qMax(0, line.length() - 1 - int(fromEnd)));
	setTextCursor(cursor);
	return true;
}
// Adds the end of a quote or formula after the line that begins it.
bool Editor::closeBlock(QTextCursor& cursor)
{
	const auto block = cursor.block();
	const auto line = block.text();
	QString end;
	if (preferences().multilineQuotes && md::quoteFence(line) &&
		block.userState() <= 0)
	{
		if (md::inQuote(block))
		{
			// The quote has both lines, so this begins a normal one.
			if (block.previous().userState() != md::quotedProse)
				return false;
			cursor.insertText("\n");
			setTextCursor(cursor);
			return true;
		}
		end = line.trimmed();
	}
	else if (const int state = block.userState();
			 md::lineState(state) == 2 || md::lineState(state) == 3)
	{
		if (!md::mathMark(line))
			return false;
		end = QString(line.trimmed()).replace('[', ']');
		for (auto next = block.next();
			 next.isValid() && !next.text().trimmed().isEmpty();
			 next = next.next())
			if (next.text().trimmed().endsWith(end))
				return false;
	}
	if (end.isEmpty())
		return false;
	cursor.insertText("\n\n" + end);
	cursor.movePosition(QTextCursor::PreviousBlock);
	setTextCursor(cursor);
	return true;
}
