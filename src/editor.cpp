#include "editor.h"
#include "art.h"
#include "chrome.h"
#include "editing.h"
#include "imageline.h"
#include "mediatools.h"
#include "network.h"
#include "preferences.h"
#include "structure.h"
#include "themes.h"
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDir>
#include <QImageReader>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextFrame>
#include <QTimer>
#include <QUrl>
#include <memory>
#include <tuple>
#include <utility>

md::Marker md::listMarker(const QTextBlock& block)
{
	const auto line = block.text();
	const int quote = inQuote(block) ? 19 : 0;
	if (line.size() > 16000 || block.previous().userState() > 0 ||
		block.userState() > 0 || md::rule.match(line).hasMatch())
		return { quote, 0 };
	const auto item = listItem(block);
	if (!item.hasMatch() || (quote && quoteFence(line)))
		return { quote, 0 };
	qreal lead = 0;
	(void)outerMarks(item, &lead);
	lead += quote;
	const auto type = item.capturedView(2);
	const auto deeper = qBound(qsizetype(0), item.capturedLength(3) - 1, 24);
	const int width = type == u">"		 ? 19 + qRound(4.5 * double(deeper))
					  : type.size() == 1 ? 30
										 : 10 * int(type.size()) + 4;
	// Keep deeply indented text readable in a narrow window.
	return { qMin(160, qRound(lead)), width };
}

md::Space Editor::lineSpace(const QTextBlock& block) const
{
	const int before = block.previous().userState();
	if (md::fenceState(before) || md::fenceState(block.userState()) ||
		block.blockNumber() < frontLines)
		return { 0, 14 };
	if (const int depth = md::headingDepth(block))
	{
		static constexpr int above[]{ 0, 18, 16, 12, 8, 6, 6 };
		return { above[depth], 0 };
	}
	const auto item = md::listMarker(block);
	const bool quote = block.text().trimmed().startsWith('>');
	return { item.width && !quote ? 4 : 0, 0 };
}

const md::Alert* md::quoteAlert(const QTextBlock& block, bool* title)
{
	static const QRegularExpression kind(R"(^\s*>\s*\[!([A-Za-z]+)\]\s*$)");
	constexpr int maxLines = 200;
	if (!preferences().alerts)
		return nullptr;
	auto line = block;
	for (int i = 0; i < maxLines && line.isValid() && line.length() < 16000 &&
					line.text().trimmed().startsWith('>');
		 ++i, line = line.previous())
	{
		const auto match = kind.match(line.text());
		if (!match.hasMatch() ||
			line.previous().text().trimmed().startsWith('>'))
			continue;
		if (title)
			*title = line == block;
		return alert(match.capturedView(1));
	}
	return nullptr;
}

Editor::Editor(QWidget* parent)
  : QTextEdit(parent)
{
	setAcceptRichText(false);
	setFrameShape(QFrame::NoFrame);
	setAccessibleName(tr("Markdown editor"));
	setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setVerticalScrollBar(new chrome::ScrollBar(Qt::Vertical, this));
	setAttribute(Qt::WA_MacShowFocusRect, false);
	viewport()->setMouseTracking(true);
	syntax = new Syntax(this);
	scan.setSingleShot(true);
	renderDelay.setSingleShot(true);
	connect(document(),
			&QTextDocument::contentsChange,
			this,
			[this](int, int removed, int added)
			{
				if (removed || added)
					scan.start(diagrams.isEmpty() ? 100 : 0);
			});
	connect(
	  document(), &QTextDocument::contentsChanged, this, &Editor::syncIndents);
	connect(document(),
			&QTextDocument::modificationChanged,
			this,
			[this](bool modified)
			{
				if (!modified)
					cleanSteps = document()->availableUndoSteps();
			});
	connect(document(),
			&QTextDocument::contentsChanged,
			this,
			[this]
			{
				if (folds)
					layoutFolds();
			});
	connect(&scan, &QTimer::timeout, this, &Editor::scanDiagrams);
	connect(
	  &renderDelay, &QTimer::timeout, this, [this] { requestDiagrams(); });
	connect(&mermaid,
			&Mermaid::updated,
			this,
			[this]
			{
				if (!scan.isActive())
					layoutDiagrams(true);
			});
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			&Editor::syncDiagramTheme);
	connect(this, &QTextEdit::cursorPositionChanged, this, &Editor::moved);
	media = new MediaTools(*this);
	followPreferences();
	tools = new EditorTools(this);
	followMarkdown();
	load({}, {});
}
Editor::~Editor()
{
	// They watch events, and must not see those of an editor half gone.
	delete media;
	delete tools;
}
void Editor::load(TextFile content, QString filename, bool sample)
{
	path = std::move(filename);
	draftName = sample ? QStringLiteral("The Coastal Trail.md") : QString{};
	saved = std::move(content);
	example = sample;
	pictures.clear();
	cacheSize = 0;
	contents = md::outline(saved.text).mid(0, 20);
	frontLines = int(md::frontMatter(saved.text));
	references = md::references(saved.text);
	folds = 0;
	setUndoRedoEnabled(false);
	syntax->pause(true);
	setPlainText(saved.text);
	QTextCursor all(document());
	all.select(QTextCursor::Document);
	QTextBlockFormat format;
	format.setLineHeight(100 * preferences().lineHeight,
						 QTextBlockFormat::ProportionalHeight);
	all.mergeBlockFormat(format);
	auto root = document()->rootFrame();
	auto margins = root->frameFormat();
	margins.setMargin(0);
	margins.setTopMargin(32);
	margins.setBottomMargin(100);
	root->setFrameFormat(margins);
	setEndings(saved.endings);
	setUndoRedoEnabled(true);
	document()->setModified(false);
	cleanSteps = 0;
	const auto initial = md::header.match(document()->firstBlock().text());
	jump(initial.hasMatch() ? int(initial.capturedStart(2)) : 0);
	syntax->pause(false);
	look = {};
	apply(colors, pageZoom);
	syncIndents();
	scanDiagrams();
	verticalScrollBar()->setValue(0);
}
QString Editor::name() const
{
	if (!path.isEmpty())
		return QFileInfo(path).fileName();
	return draftName.isEmpty() ? QStringLiteral("Untitled") : draftName;
}
QString Editor::title() const
{
	return path.isEmpty() && draftName.isEmpty() ? tr("Untitled") : name();
}
QString Editor::source() const
{
	return document()
	  ->toRawText()
	  .replace(QChar::ParagraphSeparator, '\n')
	  .replace(QChar::LineSeparator, '\n');
}
TextFile Editor::file() const
{
	auto result = saved;
	result.text = source();
	result.endings.clear();
	if (saved.endings.isEmpty())
		return result;
	int line = 0;
	for (auto block = document()->begin(); block.isValid();
		 block = block.next(), ++line)
	{
		line += int(block.text().count(QChar::LineSeparator));
		const auto facts = static_cast<LineData*>(block.userData());
		if (facts && facts->ending)
			result.endings.insert(line, *facts->ending);
	}
	return result;
}
void Editor::setEndings(const QHash<int, LineEnding>& endings)
{
	for (auto block = document()->begin();
		 block.isValid() && !saved.endings.isEmpty();
		 block = block.next())
		if (const auto facts = static_cast<LineData*>(block.userData()))
			facts->ending.reset();
	for (auto it = endings.cbegin(); it != endings.cend(); ++it)
	{
		auto block = document()->findBlockByNumber(it.key());
		if (!block.isValid())
			continue;
		if (!block.userData())
			block.setUserData(new LineData);
		static_cast<LineData*>(block.userData())->ending = it.value();
	}
	saved.endings = endings;
}
void Editor::replaceSource(const QString& text, bool joined)
{
	const auto old = source();
	if (old == text)
		return;
	const auto shorter = qMin(old.size(), text.size());
	qsizetype head = 0, tail = 0;
	while (head < shorter && old.at(head) == text.at(head))
		++head;
	while (tail < shorter - head &&
		   old.at(old.size() - 1 - tail) == text.at(text.size() - 1 - tail))
		++tail;
	// Do not cut a character outside the basic plane in half.
	if (head > 0 && old.at(head - 1).isHighSurrogate())
		--head;
	if (tail > 0 && old.at(old.size() - tail).isLowSurrogate())
		--tail;
	QTextCursor change(document());
	if (joined)
		change.joinPreviousEditBlock();
	else
		change.beginEditBlock();
	change.setPosition(int(head));
	change.setPosition(int(old.size() - tail), QTextCursor::KeepAnchor);
	change.insertText(text.sliced(head, text.size() - head - tail));
	change.endEditBlock();
}
void Editor::apply(Theme theme, double scale)
{
	colors = std::move(theme);
	pageZoom = scale;
	zoom = scale * preferences().fontSize / 16;
	auto pal = palette();
	pal.setColor(QPalette::Base, colors.paper);
	pal.setColor(QPalette::Text, colors.ink);
	pal.setColor(QPalette::Highlight, colors.selected);
	pal.setColor(QPalette::HighlightedText, colors.ink);
	setPalette(pal);
	document()->setDefaultFont(colors.font(raw ? codeSize() : 10 * zoom, raw));
	setTabStopDistance(
	  preferences().tabWidth *
	  QFontMetricsF(colors.font(codeSize(), true)).horizontalAdvance(' '));
	// Block indents are stored in unzoomed pixels. Source mode shows none.
	document()->setIndentWidth(raw ? 0 : zoom);
	updatePage();
	syncDiagramTheme();
	layoutDiagrams();
	refreshFormats();
}
void Editor::refreshFormats()
{
	// Formats depend on these and on the text. A full pass is slow in a large
	// note, and windows often apply the same settings again.
	const Look now{ colors.name, zoom, raw, viewport()->width(), height() };
	if (std::exchange(look, now) == now)
		syntax->rehighlightBlock(textCursor().block());
	else
		syntax->rehighlight();
	syncIndents();
}
void Editor::view(bool source, bool focus, bool centered)
{
	raw = source;
	focusLine = focus;
	typewriter = centered;
	apply(colors, pageZoom);
	layoutFolds();
	placeCellCursor();
	revealCursor();
	viewport()->update();
}
bool Editor::alertTitled(const QTextBlock& block) const
{
	bool heads = false;
	return !raw && !active(block) && md::quoteAlert(block, &heads) && heads;
}
bool Editor::active(const QTextBlock& block) const
{
	return block == textCursor().block() && !textCursor().hasSelection() &&
		   !isReadOnly();
}
int Editor::paperWidth() const
{
	const int margins = 2 * qRound(40 * pageZoom);
	if (const auto chosen = Preferences::width(preferences().lineWidth))
	{
		const double unit =
		  chosen->unit == "ch"
			? QFontMetricsF(colors.font(16 * zoom)).horizontalAdvance('0')
		  : chosen->unit == "px" ? pageZoom
								 : width() / 100.0;
		return qMax(100, qMin(width() - margins, qCeil(chosen->value * unit)));
	}
	const auto limit = width() >= 1400 ? 900 : 840;
	return qMax(100, qMin(width(), qRound(limit * pageZoom)) - margins);
}
void Editor::updatePage()
{
	if (adjusting)
		return;
	adjusting = true;
	const auto space = raw ? 24 : qMax(0, (width() - paperWidth()) / 2);
	QMargins wanted(space, 0, space, 0);
	if (preferences().rightToLeft)
		wanted.setRight(space + numberSpace());
	else
		wanted.setLeft(space + numberSpace());
	if (wanted != padding)
	{
		padding = wanted;
		setViewportMargins(wanted);
	}
	fitPage();
	if (numbers)
	{
		const auto page = viewport()->geometry();
		const bool right = raw && preferences().rightToLeft;
		numbers->setGeometry(right ? page.right() + 1 : 0,
							 page.top(),
							 right ? padding.right() : page.left(),
							 page.height());
	}
	adjusting = false;
}
void Editor::fitPage()
{
	// Changing the margins inside a resize, or while hidden, can leave the text
	// laid out for the previous width. A second pass covers a scroll bar that
	// appears because of the new layout.
	for (int pass = 0; pass < 2; ++pass)
	{
		const auto width = viewport()->width();
		if (width <= 0 || qRound(document()->textWidth()) == width)
			return;
		document()->setTextWidth(width);
	}
}
namespace
{
// Indent, line height, spaces and direction of a line. They live in the block format,
// which is part of the undo history, so they change only when they must.
using Shape = std::tuple<int, double, double, double, Qt::LayoutDirection>;
Shape shape(const QTextBlock& block, const md::Space& space, double zoom)
{
	const auto marker = md::listMarker(block);
	const bool code = md::fenceState(block.userState()) ||
					  md::fenceState(block.previous().userState());
	return { marker.lead + marker.width + space.side,
			 100 * preferences().lineHeight,
			 space.above * zoom,
			 space.side * zoom,
			 code && preferences().rightToLeft ? Qt::LeftToRight
											   : Qt::LayoutDirectionAuto };
}
Shape shape(const QTextBlockFormat& format)
{
	return { format.indent(),
			 format.lineHeight(),
			 format.topMargin(),
			 format.rightMargin(),
			 format.layoutDirection() };
}
} // namespace
void Editor::queueIndent(const QTextBlock& block)
{
	if (shape(block, lineSpace(block), zoom) != shape(block.blockFormat()))
		unaligned.append(block);
}
void Editor::syncIndents()
{
	// A new command would discard the redo history.
	if (aligning || travelling || unaligned.isEmpty() ||
		document()->isRedoAvailable())
		return;
	auto blocks = std::exchange(unaligned, {});
	// Lines can be gone by now, or have their formats back after a redo.
	// Joining a step without any change would break the undo history.
	blocks.removeIf(
	  [this](const QTextBlock& block)
	  {
		  if (document()->findBlock(block.position()) != block)
			  return true;
		  return shape(block, lineSpace(block), zoom) ==
				 shape(block.blockFormat());
	  });
	if (blocks.isEmpty())
		return;
	aligning = true;
	syntax->pause(true);
	const bool undoable = document()->isUndoAvailable();
	// In the middle of an edit, the document does not know yet that it is
	// modified. The number of steps tells.
	const bool modified =
	  document()->isModified() ||
	  (undoable && document()->availableUndoSteps() != cleanSteps);
	const bool history = document()->isUndoRedoEnabled();
	if (!undoable && history)
		document()->setUndoRedoEnabled(false);
	QTextCursor cursor(document());
	// Undo must revert the edit and its indentation in one step.
	if (undoable)
		cursor.joinPreviousEditBlock();
	else
		cursor.beginEditBlock();
	for (const auto& block : blocks)
	{
		if (!block.isValid())
			continue;
		const auto [indent, height, above, side, direction] =
		  shape(block, lineSpace(block), zoom);
		QTextBlockFormat format;
		format.setIndent(indent);
		format.setLineHeight(height, QTextBlockFormat::ProportionalHeight);
		format.setTopMargin(above);
		format.setRightMargin(side);
		if (direction != block.blockFormat().layoutDirection())
			format.setLayoutDirection(direction);
		cursor.setPosition(block.position());
		cursor.mergeBlockFormat(format);
	}
	cursor.endEditBlock();
	if (!undoable && history)
		document()->setUndoRedoEnabled(true);
	if (document()->isModified() && !modified)
		document()->setModified(false);
	syntax->pause(false);
	aligning = false;
}
void Editor::travel(bool back)
{
	const auto possible = [this](bool earlier)
	{
		return !isReadOnly() && (earlier ? document()->isUndoAvailable()
										 : document()->isRedoAvailable());
	};
	const auto step = [this](bool earlier)
	{
		if (earlier)
			QTextEdit::undo();
		else
			QTextEdit::redo();
	};
	travelling = true;
	const auto before = source();
	while (possible(back) && source() == before)
		step(back);
	// Take the formats that belong to this edit too. Only trying shows whether
	// the next step has any text in it.
	const auto after = source();
	const auto cursor = textCursor();
	const int anchor = cursor.anchor(), position = cursor.position();
	bool tried = false;
	while (after != before && possible(back))
	{
		tried = true;
		step(back);
		if (source() != after)
		{
			step(!back);
			break;
		}
	}
	if (tried)
	{
		auto place = textCursor();
		place.setPosition(anchor);
		place.setPosition(position, QTextCursor::KeepAnchor);
		setTextCursor(place);
	}
	travelling = false;
	syncIndents();
}
QTextBlock Editor::blockAt(qreal y) const
{
	// Qt's hit test can return a block far below a folded diagram when the
	// point falls between two lines. Use it only as an upper bound that is laid
	// out.
	const auto layout = document()->documentLayout();
	const auto top = [&](const QTextBlock& block)
	{ return layout->blockBoundingRect(block).top(); };
	const auto shown = [](QTextBlock block)
	{
		while (!block.isVisible() && block.previous().isValid())
			block = block.previous();
		return block;
	};
	y += verticalScrollBar()->value();
	auto block =
	  shown(cursorForPosition({ 0, qRound(y - verticalScrollBar()->value()) })
			  .block());
	if (top(block) > y)
	{
		int begin = 0, end = block.blockNumber();
		while (end - begin > 1)
		{
			const int middle = (begin + end) / 2;
			if (top(shown(document()->findBlockByNumber(middle))) > y)
				end = middle;
			else
				begin = middle;
		}
		return shown(document()->findBlockByNumber(begin));
	}
	for (auto next = block.next(); next.isValid(); next = next.next())
	{
		if (!next.isVisible())
			continue;
		if (top(next) > y)
			break;
		block = next;
	}
	return block;
}
QPoint Editor::snapped(QPointF point) const
{
	const auto rect = document()
						->documentLayout()
						->blockBoundingRect(blockAt(point.y()))
						.translated(0, -verticalScrollBar()->value());
	const auto bottom = qMax(rect.top(), rect.bottom() - 1);
	// Points above the first block and below the last one keep their meaning.
	if (point.y() > bottom && blockAt(point.y()).next().isValid())
		point.setY(bottom);
	return point.toPoint();
}
QMouseEvent Editor::snapped(const QMouseEvent& event) const
{
	return { event.type(),			 snapped(event.position()),
			 event.globalPosition(), event.button(),
			 event.buttons(),		 event.modifiers(),
			 event.pointingDevice() };
}
qreal Editor::markerLeft(const QTextBlock& block) const
{
	return block.blockFormat().indent() * document()->indentWidth() -
		   md::listMarker(block).width * zoom;
}
void Editor::resizeEvent(QResizeEvent* event)
{
	QTextEdit::resizeEvent(event);
	updatePage();
	if (syntax)
		refreshFormats();
}
void Editor::moved()
{
	if (!syntax || adjusting)
		return;
	revealFolded();
	auto now = textCursor().block();
	const auto left = last.isNull() ? now : last.block();
	if (!scan.isActive() && (last.isNull() || left != now) &&
		!diagrams.isEmpty())
		layoutDiagrams();
	if (left.isValid() && left != now)
		syntax->rehighlightBlock(left);
	if (now.isValid())
		syntax->rehighlightBlock(now);
	last = QTextCursor(now);
	last.setKeepPositionOnInsert(true);
	if (typewriter)
		revealCursor();
	viewport()->update();
}
void Editor::revealCursor()
{
	if (adjusting)
		return;
	adjusting = true;
	auto bar = verticalScrollBar();
	int extra = typewriter ? viewport()->height() / 2 : 0;
	const int height = qCeil(document()->size().height());
	bar->setRange(-extra, qMax(0, height - viewport()->height()) + extra);
	if (typewriter)
	{
		const auto cursor = cursorRect();
		bar->setValue(bar->value() + cursor.y() -
					  (viewport()->height() - cursor.height()) / 2);
	}
	else
		ensureCursorVisible();
	adjusting = false;
}
void Editor::jump(int position)
{
	QTextCursor c(document());
	c.setPosition(qBound(0, position, document()->characterCount() - 1));
	setTextCursor(c);
	ensureCursorVisible();
}
void Editor::updateContents(const QList<Heading>& items)
{
	auto entries = items.mid(0, 20);
	const bool changed = contents.size() != entries.size();
	contents = std::move(entries);
	if (changed)
	{
		for (auto block = document()->begin(); block.isValid();
			 block = block.next())
			if (md::isContents(block.text()))
				syntax->rehighlightBlock(block);
	}
	viewport()->update();
}
QImage Editor::picture(const QString& token) const
{
	if (token.size() > 4096 && !(token.startsWith("data:image/png;base64,") &&
								 token.size() < 1024 * 1024))
		return {};
	if (const auto cached = pictures.constFind(token);
		cached != pictures.cend())
		return cached.value();
	QImage bitmap;
	if (example && token == "coastal-trail.png")
		bitmap = coastline();
	else if (token.startsWith("data:image/png;base64,"))
	{
		auto bytes = QByteArray::fromBase64(
		  token.mid(22).toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
		QBuffer source(&bytes);
		if (!source.open(QIODevice::ReadOnly))
			return {};
		QImageReader reader(&source, "PNG");
		const auto size = reader.size();
		if (!size.isValid() || qint64(size.width()) * size.height() > 12000000)
			return {};
		bitmap = reader.read();
	}
	else
	{
		const auto url = QUrl(token);
		if (!url.scheme().isEmpty() && !url.isLocalFile())
			return RemoteImages::instance().picture(token);
		if (!url.host().isEmpty() || token.startsWith("//"))
			return {};
		const auto file = url.isLocalFile()
							? url.toLocalFile()
							: QUrl::fromPercentEncoding(token.toUtf8());
		const auto base =
		  path.isEmpty() ? QDir::current() : QFileInfo(path).absoluteDir();
		const auto absolute = base.absoluteFilePath(file);
		const auto stored = pending.constFind(file);
		if (stored != pending.cend())
			bitmap = QImage::fromData(*stored);
		else if (!path.isEmpty() && !QFileInfo(file).isAbsolute())
		{
			const auto real = QFileInfo(absolute).canonicalFilePath();
			if (real.isEmpty() || !real.startsWith(base.canonicalPath() + "/"))
				return {};
		}
		if (stored == pending.cend())
			bitmap = localPicture(absolute);
	}
	constexpr qsizetype maxCacheBytes = 64 * 1024 * 1024;
	const auto bytes =
	  bitmap.sizeInBytes() + token.size() * qsizetype(sizeof(QChar));
	if (bytes > maxCacheBytes)
		return bitmap;
	if (cacheSize > maxCacheBytes - bytes || pictures.size() >= 256)
	{
		pictures.clear();
		cacheSize = 0;
	}
	pictures.insert(token, bitmap);
	cacheSize += bytes;
	return bitmap;
}
int Editor::pictureHeight(const QImage& image) const
{
	if (image.isNull())
		return 0;
	const auto size = image.size().scaled(qMax(1, viewport()->width()),
										  qMax(160, height() * 3 / 4),
										  Qt::KeepAspectRatio);
	return qMin(image.height(), size.height());
}
void Editor::paintPanels(QPainter& painter) const
{
	const auto layout = document()->documentLayout();
	const auto top = verticalScrollBar()->value();
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(colors.stripe);
	const auto panel = [this](const QTextBlock& block)
	{
		return block.isValid() && block.isVisible() &&
			   (md::fenceState(block.previous().userState()) ||
				md::fenceState(block.userState()) ||
				block.blockNumber() < frontLines || indentedCode(block)) &&
			   !diagramAnchors.contains(block.blockNumber());
	};
	auto block = blockAt(0);
	// Start at the first line of the panel, so that its corners stay in place.
	for (int i = 0; i < 400 && panel(block) && panel(block.previous()); ++i)
		block = block.previous();
	QRectF open;
	for (; block.isValid(); block = block.next())
	{
		if (!block.isVisible())
			continue;
		const auto box = layout->blockBoundingRect(block).translated(0, -top);
		if (box.top() > viewport()->height() && open.isNull())
			break;
		if (panel(block))
		{
			// The line of a quote around it stays free.
			const auto left = md::inQuote(block) ? 14 * zoom : 0;
			// Fences have lines of their own that leave room.
			const auto room = indentedCode(block) ? 5 * zoom : 0;
			const QRectF part(mirrored(block) ? 0 : left,
							  box.top() - room,
							  viewport()->width() - left,
							  box.height() + 2 * room);
			open = open.isNull() ? part : open.united(part);
			const bool closes =
			  md::fenceState(block.previous().userState()) &&
			  block.userState() <= 0;
			if (!closes && panel(block.next()) &&
				open.bottom() < viewport()->height() + 100)
				continue;
		}
		if (!open.isNull())
			painter.drawRoundedRect(open, 6 * zoom, 6 * zoom);
		open = {};
		// Inline code gets round ends behind its own background.
		for (const auto& range : block.layout()->formats())
		{
			if (range.format.background().style() == Qt::NoBrush ||
				range.format.background().color() != colors.stripe ||
				panel(block))
				continue;
			for (int i = 0; i < block.layout()->lineCount(); ++i)
			{
				const auto line = block.layout()->lineAt(i);
				const int from = qMax(range.start, line.textStart());
				const int to = qMin(range.start + range.length,
									line.textStart() + line.textLength());
				if (from >= to)
					continue;
				const auto left = line.cursorToX(from);
				painter.drawRoundedRect(QRectF(left - 3 * zoom,
											   box.top() + line.y(),
											   line.cursorToX(to) - left +
												 6 * zoom,
											   line.height()),
										4 * zoom,
										4 * zoom);
			}
		}
	}
}
void Editor::paintEvent(QPaintEvent* event)
{
	if (!raw)
	{
		QPainter below(viewport());
		paintPanels(below);
	}
	QTextEdit::paintEvent(event);
	QPainter painter(viewport());
	painter.setRenderHint(QPainter::Antialiasing);
	const auto top = verticalScrollBar()->value();
	auto block = blockAt(0);
	if (block.previous().isValid())
		block = block.previous();
	for (; block.isValid(); block = block.next())
	{
		if (!block.isVisible())
			continue;
		auto box =
		  document()->documentLayout()->blockBoundingRect(block).translated(
			0, -top);
		if (box.top() > viewport()->height())
			break;
		box.setLeft(0);
		box.setWidth(viewport()->width());
		auto following = block.next();
		while (following.isValid() && !following.isVisible())
			following = following.next();
		if (following.isValid())
		{
			const auto nextY =
			  document()->documentLayout()->blockBoundingRect(following).top() -
			  top;
			if (nextY > box.top())
				box.setBottom(nextY);
		}
		if (box.bottom() < 0)
			continue;
		if (!raw)
		{
			painter.save();
			paintBlock(painter, block, box);
			painter.restore();
			if (speller)
				paintMistakes(painter, block, box);
		}
		if (focusLine && block != textCursor().block())
		{
			auto veil = colors.paper;
			veil.setAlpha(155);
			painter.fillRect(box, veil);
		}
	}
}
void Editor::paintBlock(QPainter& painter, const QTextBlock& block, QRectF rect)
{
	const auto line = block.text();
	const auto z = zoom;
	if (md::inQuote(block))
		painter.fillRect(QRectF(mirrored(block) ? rect.width() - 3 * z : 0,
								rect.top(),
								3 * z,
								rect.height()),
						 colors.border);
	if ((line.size() > 16000 && !line.startsWith("![")) || line.isEmpty())
		return;
	const bool editing = active(block);
	const auto prev = block.previous().userState();
	if (paintDiagram(painter, block, rect))
		return;
	if (!editing && md::isContents(line) && !contents.isEmpty() && prev <= 0)
	{
		painter.setFont(colors.font(15 * z));
		painter.setPen(colors.link);
		int index = 0;
		for (const auto& heading : contents)
		{
			const auto x = (heading.depth - 1) * 16 * z;
			const bool right = preferences().rightToLeft;
			QRectF entry(right ? 0 : x,
						 rect.top() + index * 25 * z,
						 rect.width() - x,
						 25 * z);
			painter.drawText(
			  entry,
			  Qt::AlignVCenter | (right ? Qt::AlignRight : Qt::AlignLeft),
			  painter.fontMetrics().elidedText(md::withEmoji(heading.text),
											   Qt::ElideRight,
											   qMax(0, int(entry.width()))));
			++index;
		}
		return;
	}
	if (md::mathState(prev) || md::mathState(block.userState()))
	{
		if (!editing && !md::mathMark(line) && !editedFormula(block))
		{
			auto font = colors.font(21 * z);
			font.setFamily("Georgia");
			font.setItalic(true);
			painter.setFont(font);
			painter.setPen(colors.ink);
			painter.drawText(
			  rect,
			  Qt::AlignCenter,
			  painter.fontMetrics().elidedText(
				md::mathText(line), Qt::ElideRight, int(rect.width())));
		}
		return;
	}
	if (prev > 0 || block.userState() > 0)
		return;
	const auto address = imageAddress(line);
	if (!address.isEmpty() && !editing)
	{
		const auto bitmap = picture(address);
		if (!bitmap.isNull())
		{
			const auto dest =
			  pictureBox(line, bitmap).translated(0, rect.top());
			painter.setRenderHint(QPainter::SmoothPixmapTransform);
			painter.drawImage(dest, bitmap);
		}
		return;
	}
	if (gridRow(block))
	{
		paintTableRow(painter, block);
		return;
	}
	if (md::headingDepth(block.previous()) &&
		md::underlined(block.previous().text(), line) &&
		!md::header.match(block.previous().text()).hasMatch())
		return;
	if (!editing && md::rule.match(line).hasMatch())
	{
		painter.fillRect(QRectF(0, qRound(rect.center().y()), rect.width(), 1),
						 colors.border);
		return;
	}
	paintHeading(painter, block, rect);
	for (const auto& token : pictograms(block))
	{
		const auto part = block.layout()->lineForTextPosition(token.start);
		if (!part.isValid())
			continue;
		const QPointF origin(part.cursorToX(token.start),
							 rect.top() + part.y() + part.ascent());
		if (token.kind == md::Inline::Image)
		{
			const auto size = imageSize(token);
			painter.setRenderHint(QPainter::SmoothPixmapTransform);
			painter.drawImage(
			  QRectF(origin - QPointF(0, size.height()), size),
			  picture(token.target));
			continue;
		}
		if (token.kind == md::Inline::Math)
		{
			const auto drawn = math::typeset(token.target, token.display);
			const auto unit = md::textSize(block) * z / math::em;
			math::draw(painter, *drawn, origin, unit, colors.ink);
			continue;
		}
		painter.setFont(colors.font(md::textSize(block) * z));
		painter.setPen(colors.ink);
		painter.drawText(origin, token.target);
	}
	const auto item = md::listItem(block);
	if (item.hasMatch() && block.layout()->lineCount() > 0 &&
		(!editing || textCursor().positionInBlock() >= item.capturedEnd()) &&
		!(md::inQuote(block) && md::quoteFence(line)))
	{
		paintOuterMarks(painter, block, item, rect);
		const bool right = mirrored(block);
		// The left edge of a mark that begins this far from the first edge.
		const auto across = [&, start = markerLeft(block)](qreal in, qreal wide)
		{ return right ? rect.width() - start - in - wide : start + in; };
		const auto first = block.layout()->lineAt(0);
		const auto baseline = rect.top() + first.y() + first.ascent();
		const auto y = baseline - 5.5 * z;
		if (item.captured(2) == ">")
		{
			bool heads = false;
			const auto alert = md::quoteAlert(block, &heads);
			// A quote inside the alert is not a part of its frame.
			const bool frame = alert && md::outerMarks(item).isEmpty();
			painter.fillRect(
			  QRectF(across(0, 3 * z), rect.top(), 3 * z, rect.height()),
			  frame ? alert->color : colors.border);
			if (heads && alert && !editing)
			{
				auto face = colors.font(16 * z);
				face.setBold(true);
				painter.setFont(face);
				painter.setPen(legible(alert->color, { colors.paper }, 4.5));
				const auto edge = first.cursorToX(int(item.capturedEnd()));
				const auto wide =
				  right
					? QFontMetricsF(face).horizontalAdvance(alert->title.text)
					: 0;
				painter.drawText(QPointF(edge - wide, baseline),
								 alert->title.text);
			}
		}
		else if (item.capturedLength(2) > 1)
		{
			const auto face = colors.font(16 * z);
			auto number = item.captured(2);
			if (number.contains('#'))
				if (const auto mark = md::listMark(block))
					number.replace('#', QString::number(mark->value));
			if (right)
				number = number.right(1) + number.chopped(1);
			painter.setFont(face);
			painter.setPen(colors.ink);
			painter.drawText(
			  QPointF(across(0, QFontMetricsF(face).horizontalAdvance(number)),
					  baseline),
			  number);
		}
		else if (item.capturedLength(4))
		{
			const auto x = across(0, 18 * z);
			const bool checked =
			  item.captured(4).contains('x', Qt::CaseInsensitive);
			painter.setPen(QPen(checked ? colors.accent : colors.muted, 1.15));
			painter.setBrush(checked ? colors.accent : colors.paper);
			painter.drawRoundedRect(
			  QRectF(x + 2 * z, y - 7 * z, 14 * z, 14 * z), 3 * z, 3 * z);
			if (checked)
			{
				painter.setPen(QPen(isDark(colors) ? colors.paper : Qt::white,
									1.7 * z,
									Qt::SolidLine,
									Qt::RoundCap,
									Qt::RoundJoin));
				painter.drawPolyline(QPolygonF{ { x + 5 * z, y },
												{ x + 8 * z, y + 3 * z },
												{ x + 13 * z, y - 3 * z } });
			}
		}
		else
		{
			painter.setPen(Qt::NoPen);
			painter.setBrush(colors.ink);
			painter.drawEllipse(
			  QPointF(across(13 * z, 0), y), 2.4 * z, 2.4 * z);
		}
	}
}
void Editor::mousePressEvent(QMouseEvent* event)
{
	selectingCell = false;
	auto cursor = cursorForPosition(snapped(event->position()));
	const auto line = cursor.block().text();
	if (event->button() == Qt::LeftButton && foldAt(event->position()))
		return;
	if (event->modifiers() & Qt::ControlModifier &&
		followHtmlLink(event->position()))
		return;
	const auto anchor = diagramAnchors.constFind(cursor.blockNumber());
	if (!raw && event->button() == Qt::LeftButton && !isReadOnly() &&
		anchor != diagramAnchors.cend())
	{
		const auto& chart = diagrams.at(anchor.value());
		const int first = chart.first + int(!chart.html);
		jump(document()->findBlockByNumber(first).position());
		return;
	}
	if (event->button() == Qt::LeftButton && !raw && md::isContents(line) &&
		!active(cursor.block()) && cursor.block().previous().userState() <= 0)
	{
		const auto top = document()
						   ->documentLayout()
						   ->blockBoundingRect(cursor.block())
						   .top() -
						 verticalScrollBar()->value();
		const int row = qFloor((event->position().y() - top) / (25 * zoom));
		if (row >= 0 && row < contents.size())
		{
			jump(contents.at(row).position);
			return;
		}
	}
	if (event->button() == Qt::LeftButton && !raw && !isReadOnly() &&
		cursor.block().previous().userState() <= 0)
	{
		const auto task = md::task.match(line);
		const auto left = task.hasMatch() ? markerLeft(cursor.block()) : 0.0;
		const auto x = mirrored(cursor.block())
						 ? viewport()->width() - event->position().x()
						 : event->position().x();
		if (task.hasMatch() && x >= left && x < left + 25 * zoom)
		{
			cursor.movePosition(QTextCursor::EndOfBlock);
			setTextCursor(cursor);
			toggleTask();
			return;
		}
		if (const auto position = tablePosition(event->pos()))
		{
			cursor = textCursor();
			cursor.setPosition(*position,
							   event->modifiers().testFlag(Qt::ShiftModifier)
								 ? QTextCursor::KeepAnchor
								 : QTextCursor::MoveAnchor);
			setTextCursor(cursor);
			selectingCell = true;
			event->accept();
			return;
		}
	}
	if (event->modifiers() & Qt::ControlModifier && followLink(cursor))
		return;
	auto press = snapped(*event);
	QTextEdit::mousePressEvent(&press);
}
bool Editor::followLink(const QTextCursor& cursor)
{
	const auto line = cursor.block().text();
	if (line.size() > 16000)
		return false;
	const int at = cursor.positionInBlock();
	static const QRegularExpression definition(R"(^ {0,3}\[\^([^\]\s]+)\]:)");
	for (const auto& token :
		 inlineTokens(cursor.block()))
	{
		if (at < token.start || at > token.start + token.length)
			continue;
		if (token.kind == md::Inline::Link ||
			token.kind == md::Inline::Address || token.kind == md::Inline::Image)
		{
			emit linkRequested(QUrl(token.target));
			return true;
		}
		if (token.kind != md::Inline::Footnote)
			continue;
		for (auto block = document()->begin(); block.isValid();
			 block = block.next())
			if (const auto note = definition.match(block.text());
				note.captured(1) == token.target)
			{
				jump(block.position() + int(note.capturedEnd()));
				return true;
			}
	}
	return false;
}
QList<md::InlineToken> Editor::pictograms(const QTextBlock& block) const
{
	const auto line = block.text();
	if (raw || line.size() > 16000 ||
		(line.count(':') < 2 && line.count('$') < 2 && !line.contains('!') &&
		 !line.contains('<') && !line.contains('\\')))
		return {};
	const int caret = active(block) ? textCursor().positionInBlock() : -1;
	if (gridRow(block) || indentedCode(block) || !imageAddress(line).isEmpty())
		return {};
	auto tokens = inlineTokens(block);
	tokens.removeIf(
	  [&](const md::InlineToken& token)
	  {
		  return !drawn(token) ||
				 (caret > token.start && caret < token.start + token.length);
	  });
	return tokens;
}
bool Editor::drawn(const md::InlineToken& token) const
{
	switch (token.kind)
	{
		case md::Inline::Emoji:
			return true;
		case md::Inline::Math:
			return math::typeset(token.target, token.display)->error.isEmpty();
		case md::Inline::Image:
			return !picture(token.target).isNull();
		default:
			return false;
	}
}
QSizeF Editor::imageSize(const md::InlineToken& token) const
{
	const auto image = picture(token.target);
	if (image.isNull())
		return {};
	QSizeF size = image.size();
	if (token.width > 0)
		size *= double(token.width) / image.width();
	const QSizeF room(qMax(1, viewport()->width() - 8),
					  qMax(1, pictureHeight(image)));
	if (size.width() > room.width() ||
		(token.width <= 0 && size.height() > room.height()))
		size.scale(token.width > 0 ? QSizeF(room.width(), size.height()) : room,
				   Qt::KeepAspectRatio);
	return size;
}
qreal Editor::pictogramWidth(const md::InlineToken& token, double size) const
{
	if (token.kind == md::Inline::Image)
		return imageSize(token).width();
	if (token.kind == md::Inline::Math)
		return math::typeset(token.target, token.display)->width * size *
			   zoom / math::em;
	return QFontMetricsF(colors.font(size * zoom))
	  .horizontalAdvance(token.target);
}
void Editor::contextMenuEvent(QContextMenuEvent* event)
{
	auto c = cursorForPosition(snapped(event->pos()));
	if (const auto pos = tablePosition(event->pos()); pos && !isReadOnly())
	{
		c.setPosition(*pos);
		setTextCursor(c);
		emit tableMenu(event->globalPos());
		return;
	}
	const std::unique_ptr<QMenu> menu(createStandardContextMenu(event->pos()));
	if (!menu)
		return;
	// With the cursor on its line, an image is no longer drawn.
	const auto picture = media->at(event->pos());
	if (!isReadOnly() && !(textCursor().selectionStart() <= c.position() &&
						   c.position() <= textCursor().selectionEnd()))
		setTextCursor(c);
	emit contextMenu(menu.get());
	if (speller)
		addCorrections(*menu, c);
	if (picture)
		media->addActions(*menu, *picture);
	menu->exec(event->globalPos());
}
void Editor::wrap(const QString& before, const QString& after)
{
	if (isReadOnly())
		return;
	auto c = textCursor();
	int a = c.selectionStart(), b = c.selectionEnd();
	const auto selected = c.selectedText();
	int span = int(selected.size());
	const auto full = toPlainText();
	// Two stars around the text are strong, not emphasis.
	int stars = 0;
	while (stars < a && full.at(a - stars - 1) == '*')
		++stars;
	if (a >= before.size() && !(before == "*" && stars == 2) &&
		full.mid(a - before.size(), before.size()) == before &&
		full.mid(b, after.size()) == after)
	{
		a -= int(before.size());
		c.setPosition(a);
		c.setPosition(b + int(after.size()), QTextCursor::KeepAnchor);
		c.insertText(selected);
	}
	else if (selected.size() >= before.size() + after.size() &&
			 selected.startsWith(before) && selected.endsWith(after))
	{
		c.insertText(selected.mid(
		  before.size(), selected.size() - before.size() - after.size()));
		span -= int(before.size() + after.size());
	}
	else
	{
		c.insertText(before + selected + after);
		a += int(before.size());
	}
	const int end = span + a;
	const auto limit = document()->characterCount() - 1;
	c.setPosition(qBound(0, a, limit));
	c.setPosition(qBound(0, end, limit), QTextCursor::KeepAnchor);
	setTextCursor(c);
}
void Editor::prefix(const QString& marker)
{
	if (isReadOnly())
		return;
	auto c = textCursor();
	int first = document()->findBlock(c.selectionStart()).position();
	int lastPos = document()
					->findBlock(qMax(c.selectionStart(), c.selectionEnd() - 1))
					.position();
	c.beginEditBlock();
	int n = 1;
	const int total = document()->findBlock(lastPos).blockNumber() -
					  document()->findBlock(first).blockNumber() + 1;
	for (int k = total; k >= 1; --k)
	{
		c.setPosition(lastPos);
		auto block = c.block();
		lastPos = block.previous().position();
		auto text = block.text();
		auto head = md::header.match(text);
		auto item = md::list.match(text);
		const int skip = head.hasMatch()   ? int(head.capturedStart(2))
						 : item.hasMatch() ? int(item.capturedEnd())
										   : 0;
		QString insert = marker;
		if (marker == "1. " || marker == "1) ")
			insert = QString::number(k) + marker.sliced(1);
		if (text.left(skip) == marker && !marker.startsWith('#'))
			insert.clear();
		if (skip)
			c.setPosition(block.position() + skip, QTextCursor::KeepAnchor);
		c.insertText(insert);
		n = int(insert.size());
	}
	c.endEditBlock();
	jump(first + n);
}
void Editor::indent(bool out)
{
	if (isReadOnly() || shiftListItem(out))
		return;
	auto c = textCursor();
	auto b = document()->findBlock(c.selectionStart());
	const auto end =
	  document()
		->findBlock(qMax(c.selectionStart(), c.selectionEnd() - 1))
		.blockNumber();
	// List items keep the step that Markdown needs to nest them.
	int spaces = preferences().tabWidth;
	for (auto line = b; line.isValid() && line.blockNumber() <= end;
		 line = line.next())
		if (md::list.match(line.text()).hasMatch())
			spaces = 2;
	c.beginEditBlock();
	while (b.isValid() && b.blockNumber() <= end)
	{
		c.setPosition(b.position());
		if (out)
		{
			const auto indent =
			  QRegularExpression("^[ \\t]{1," + QString::number(spaces) + "}")
				.match(b.text());
			if (indent.hasMatch())
			{
				c.setPosition(b.position() + int(indent.capturedLength()),
							  QTextCursor::KeepAnchor);
				c.removeSelectedText();
			}
		}
		else
			c.insertText(QString(spaces, ' '));
		b = b.next();
	}
	c.endEditBlock();
}
void Editor::insertBlock(const QString& text)
{
	if (isReadOnly())
		return;
	auto c = textCursor();
	c.insertText((c.atBlockStart() ? QString{} : "\n") + text +
				 (c.atBlockEnd() ? QString{} : "\n"));
	setTextCursor(c);
}
void Editor::insertFootnote()
{
	const auto text = source();
	int number = 1;
	while (text.contains("[^" + QString::number(number) + "]"))
		++number;
	const auto label = "[^" + QString::number(number) + "]";
	auto c = textCursor();
	c.beginEditBlock();
	c.setPosition(c.selectionEnd());
	c.insertText(label);
	c.movePosition(QTextCursor::End);
	const auto line = c.block().text();
	const auto gap = line.isEmpty()			  ? QString{}
					 : line.startsWith(u"[^") ? QStringLiteral("\n")
											  : QStringLiteral("\n\n");
	c.insertText(gap + label + ": ");
	c.endEditBlock();
	setTextCursor(c);
}
void Editor::insertImage(const QString& filename)
{
	if (isReadOnly())
		return;
	const auto token =
	  path.isEmpty() ? filename
					 : QFileInfo(path).absoluteDir().relativeFilePath(filename);
	const auto reference = token.startsWith("../") ? filename : token;
	insertBlock("![" + QFileInfo(filename).completeBaseName() + "](" +
				QString::fromLatin1(QUrl::toPercentEncoding(reference, "/:")) +
				")\n");
}
void Editor::newline()
{
	auto c = textCursor();
	const auto line = c.block().text();
	const auto prefixMatch = md::listItem(c.block());
	const auto fence = md::marker.match(line);
	if (c.atBlockEnd() && !c.hasSelection() &&
		c.block().previous().userState() <= 0)
	{
		if (closeBlock(c))
			return;
		if (prefixMatch.hasMatch())
		{
			if (prefixMatch.capturedEnd() == line.size())
			{
				// Marks around this one stay.
				const auto outer = prefixMatch.capturedView(1).trimmed();
				c.setPosition(c.block().position() +
								int(outer.isEmpty()
									  ? 0
									  : prefixMatch.capturedStart(2)),
							  QTextCursor::KeepAnchor);
				c.removeSelectedText();
				return;
			}
			auto type = prefixMatch.captured(2);
			if (const auto mark = md::readListMark(type); mark && !mark->plain())
			{
				auto next = md::listMark(c.block()).value_or(*mark);
				++next.value;
				type = next.spaced().chopped(1);
			}
			else if (type.size() > 1)
				type =
				  QString::number(type.chopped(1).toInt() + 1) + type.right(1);
			// The next line stays in the quote, not in a new item around it.
			static const QRegularExpression marks(R"([^>\s])");
			c.insertText(itemBreak(c.block()) +
						 prefixMatch.captured(1).replace(marks, " ") +
						 type + " " +
						 (prefixMatch.capturedLength(4) ? "[ ] " : ""));
			setTextCursor(c);
			return;
		}
		if (line.trimmed() == "$$" && c.block().next().text().trimmed() != "$$")
		{
			c.insertText("\n\n$$");
			c.movePosition(QTextCursor::PreviousBlock);
			setTextCursor(c);
			return;
		}
		if (fence.hasMatch() &&
			!md::marker.match(c.block().next().text()).hasMatch())
		{
			c.insertText("\n\n" + fence.captured(1));
			c.movePosition(QTextCursor::PreviousBlock);
			setTextCursor(c);
			return;
		}
		if (md::tableLine(line) &&
			!md::tableLine(c.block().previous().text()) &&
			!md::tableLine(c.block().next().text()))
		{
			const auto n = md::cells(line).size();
			c.insertText("\n" + md::row(QStringList(n, "---")) + "\n" +
						 md::row(QStringList(n, QString{})));
			setTextCursor(c);
			jump(c.block().position() + 2);
			return;
		}
	}
	c.insertBlock();
	setTextCursor(c);
}
void Editor::keyPressEvent(QKeyEvent* event)
{
	if (event->matches(QKeySequence::Undo) || event->matches(QKeySequence::Redo))
	{
		travel(event->matches(QKeySequence::Undo));
		return;
	}
	if (event->matches(QKeySequence::Copy))
	{
		copyRich();
		return;
	}
	if (!isReadOnly())
	{
		if (!raw && tableKey(event))
			return;
		const auto key = event->key();
		if (!raw && (key == Qt::Key_Return || key == Qt::Key_Enter) &&
			!event->modifiers())
		{
			newline();
			return;
		}
		if (key == Qt::Key_Tab && !event->modifiers())
		{
			auto c = textCursor();
			if (c.hasSelection() || md::list.match(c.block().text()).hasMatch())
				indent(false);
			else
				insertPlainText(QString(preferences().tabWidth, ' '));
			return;
		}
		if (key == Qt::Key_Backtab)
		{
			indent(true);
			return;
		}
	}
	QTextEdit::keyPressEvent(event);
}
bool Editor::canInsertFromMimeData(const QMimeData* content) const
{
	return content && (content->hasUrls() || content->hasText() ||
					   content->hasHtml() || content->hasImage());
}
// Programs that copy an image often add its address or an <img> tag. Office
// programs add a picture of copied text, which stays text.
static bool imageOnly(const QMimeData& content)
{
	if (!content.hasImage())
		return false;
	const auto urls = content.urls();
	for (const auto& url : urls)
		if (url.isLocalFile())
			return false;
	const auto text = content.text().trimmed();
	return text.isEmpty() ||
		   (urls.size() == 1 && text == urls.first().toString());
}
void Editor::insertFromMimeData(const QMimeData* content)
{
	if (!content || isReadOnly() || linkSelection(*content))
		return;
	if (content->hasFormat("application/x-marketta-markdown"))
	{
		pasteText(QString::fromUtf8(
		  content->data("application/x-marketta-markdown")));
	}
	else if (imageOnly(*content) && pasteImage(*content))
		return;
	else if (content->hasUrls())
	{
		for (const auto& url : content->urls())
		{
			if (!url.isLocalFile())
			{
				pasteText(url.toString());
				continue;
			}
			if (!localPicture(url.toLocalFile()).isNull())
				dropImage(url.toLocalFile());
			else
				emit fileDropped(url.toLocalFile());
		}
	}
	else if (!raw && content->hasHtml() &&
			 !content->hasFormat("application/x-qt-richtext"))
	{
		PrintDocument doc(this);
		doc.setHtml(content->html());
		pasteText(doc.toMarkdown().trimmed());
	}
	else
		pasteText(content->text());
}
void Editor::pasteText(QString text)
{
	if (isReadOnly())
		return;
	placeCellCursor();
	const auto cursor = textCursor();
	if (gridRow(cursor.block()) &&
		cursor.block() == document()->findBlock(cursor.anchor()))
	{
		// Pasting into one cell must not add rows or columns.
		static const QRegularExpression breaks(
		  R"(\r\n|[\r\n\x{2028}\x{2029}])");
		static const QRegularExpression pipe(R"((?<!\\)\|)");
		text.replace(breaks, " ").replace(pipe, "\\|");
	}
	insertPlainText(text);
}
void Editor::copyRich()
{
	if (raw)
	{
		copyStyled(false);
		return;
	}
	const auto text =
	  textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n');
	if (text.isEmpty())
		return;
	auto mime = std::make_unique<QMimeData>();
	mime->setData("application/x-marketta-markdown", text.toUtf8());
	mime->setHtml(md::html(text, colors, false));
	mime->setText(text);
	QApplication::clipboard()->setMimeData(mime.release());
}
void Editor::copyPlain()
{
	const auto text =
	  textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n');
	if (text.isEmpty())
		return;
	PrintDocument plain(nullptr);
	plain.setHtml(md::html(text, colors, false));
	QApplication::clipboard()->setText(plain.toPlainText());
}
void Editor::copyStyled(bool asCode)
{
	const auto text =
	  textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n');
	if (text.isEmpty())
		return;
	if (asCode)
		QApplication::clipboard()->setText(md::html(text, colors, false));
	else
		QApplication::clipboard()->setText(text);
}
void Editor::pasteRich()
{
	if (!isReadOnly())
		insertFromMimeData(QApplication::clipboard()->mimeData());
}
QString Editor::html(bool styled, const ExportJob& job) const
{
	auto options = job.markup(exportStyle);
	options.image = [this](const QString& source)
	{
		if (!example || source != "coastal-trail.png")
			return embedded(source);
		QByteArray bytes;
		QBuffer buffer(&bytes);
		if (!buffer.open(QIODevice::WriteOnly) ||
			!picture(source).save(&buffer, "PNG"))
			return source;
		return "data:image/png;base64," + QString::fromLatin1(bytes.toBase64());
	};
	options.math = [](const QString& tex, bool display) -> QString
	{
		const auto drawn = math::typeset(tex, display);
		if (!drawn->error.isEmpty())
			return {};
		const auto markup = math::svg(*drawn, tex);
		return display ? "<div align=\"center\">" + markup + "</div>\n"
					   : markup;
	};
	return md::html(
	  source(),
	  job.options.theme.isEmpty() ? colors : themes().first(),
	  styled,
	  [this](const QString& text) { return diagramHtml(text); },
	  md::Layout::Web,
	  options);
}
void Editor::preparePrint(PrintDocument& doc,
						  bool includeCharts,
						  const ExportJob& job) const
{
	auto options = job.markup(exportStyle);
	int remaining = 32;
	options.image = [&](const QString& source)
	{
		auto bitmap = remaining > 0 ? picture(source) : QImage{};
		if (bitmap.isNull())
			return source;
		--remaining;
		const auto bounds = doc.imageBounds();
		if (bitmap.width() > bounds.width() ||
			bitmap.height() > bounds.height())
			bitmap = bitmap.scaled(
			  bounds, Qt::KeepAspectRatio, Qt::SmoothTransformation);
		// Another address tells the export that the picture is here.
		const auto address = md::imageKind(source) == md::ImageKind::Remote
							   ? "remote:" + QString::number(bitmap.cacheKey())
							   : source;
		doc.addResource(QTextDocument::ImageResource, QUrl(address), bitmap);
		return address;
	};
	options.imageBox =
	  [&](const QString& source, const QString& width, const QString& height)
	{
		md::ImageLine tag;
		tag.width = width;
		tag.height = height;
		const auto bounds = QSizeF(doc.imageBounds());
		const auto size =
		  md::askedSize(tag, picture(source).size(), bounds.width());
		if (!size)
			return QSize{};
		return (size->height() > bounds.height()
				  ? *size * (bounds.height() / size->height())
				  : *size)
		  .toSize()
		  .expandedTo(QSize(1, 1));
	};
	if (includeCharts)
		options.math = [&](const QString& tex, bool display)
		{ return formulaImage(tex, display, doc); };
	doc.setHtml(md::html(
	  source(),
	  themes().first(),
	  true,
	  [&](const QString& text)
	  { return includeCharts ? diagramHtml(text, &doc) : QString{}; },
	  md::Layout::Print,
	  options));
	if (includeCharts)
		finishPrint(doc);
}
