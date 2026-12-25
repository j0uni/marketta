#include "mediatools.h"
#include "art.h"
#include "chrome.h"
#include "diagramsource.h"
#include "editor.h"
#include "fileui.h"
#include "viewer.h"
#include <QAbstractTextDocumentLayout>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressDialog>
#include <QPushButton>
#include <QRubberBand>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QUrl>
#include <memory>
#include <utility>

namespace
{
using Op = MediaTools::Op;
struct Command
{
	Op op;
	Marked name, image, diagram;
};
constexpr Command commands[]{
	{ Op::View,
	  QT_TRANSLATE_NOOP3("", "View", "button at an image or diagram"),
	  { QT_TR_NOOP("View Image") },
	  { QT_TR_NOOP("View Diagram") } },
	{ Op::Edit,
	  QT_TRANSLATE_NOOP3("", "Edit", "button at an image or diagram"),
	  { QT_TR_NOOP("Edit Image") },
	  { QT_TR_NOOP("Edit Diagram") } },
	{ Op::Inline, { QT_TR_NOOP("No Alignment") }, {}, {} },
	{ Op::Left, { QT_TR_NOOP("Align Left") }, {}, {} },
	{ Op::Center, { QT_TR_NOOP("Align Center") }, {}, {} },
	{ Op::Right, { QT_TR_NOOP("Align Right") }, {}, {} },
	{ Op::Upload, { QT_TR_NOOP("Upload Image") }, {}, {} },
	{ Op::Remove,
	  QT_TRANSLATE_NOOP3("", "Remove", "button at an image or diagram"),
	  { QT_TR_NOOP("Remove Image") },
	  { QT_TR_NOOP("Remove Diagram") } }
};
QString alignment(Op op)
{
	return op == Op::Left	  ? QStringLiteral("left")
		   : op == Op::Center ? QStringLiteral("center")
		   : op == Op::Right  ? QStringLiteral("right")
							  : QString{};
}
QPixmap toolPicture(Op op, const QColor& color)
{
	QPixmap pixels(48, 48);
	pixels.fill(Qt::transparent);
	QPainter p(&pixels);
	p.setRenderHint(QPainter::Antialiasing);
	p.scale(2, 2);
	p.setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	const auto placed = [&](double x)
	{
		p.drawLine(4, 4, 20, 4);
		p.drawLine(4, 20, 20, 20);
		p.fillRect(QRectF(x, 8, 8, 8), color);
	};
	switch (op)
	{
		case Op::View:
			p.drawPolyline(QPolygonF{ { 14, 4 }, { 20, 4 }, { 20, 10 } });
			p.drawPolyline(QPolygonF{ { 10, 20 }, { 4, 20 }, { 4, 14 } });
			p.drawLine(QPointF(20, 4), QPointF(14, 10));
			p.drawLine(QPointF(4, 20), QPointF(10, 14));
			break;
		case Op::Edit:
			p.drawPolygon(QPolygonF{
			  { 4, 20 }, { 5, 15 }, { 16, 4 }, { 20, 8 }, { 9, 19 } });
			p.drawLine(QPointF(13, 7), QPointF(17, 11));
			break;
		case Op::Inline:
			p.drawRect(QRectF(4, 9, 6, 6));
			p.drawLine(4, 4, 20, 4);
			p.drawLine(14, 12, 20, 12);
			p.drawLine(4, 20, 20, 20);
			break;
		case Op::Left:
			placed(4);
			break;
		case Op::Center:
			placed(8);
			break;
		case Op::Right:
			placed(12);
			break;
		case Op::Upload:
			p.drawLine(12, 4, 12, 16);
			p.drawPolyline(QPolygonF{ { 7, 9 }, { 12, 4 }, { 17, 9 } });
			p.drawLine(5, 20, 19, 20);
			break;
		case Op::Remove:
			p.drawLine(4, 7, 20, 7);
			p.drawLine(9, 4, 15, 4);
			p.drawPolyline(
			  QPolygonF{ { 6, 7 }, { 7, 20 }, { 17, 20 }, { 18, 7 } });
			break;
	}
	p.end();
	pixels.setDevicePixelRatio(2);
	return pixels;
}
QIcon toolIcon(Op op, const Theme& theme)
{
	QIcon icon(toolPicture(op, theme.muted));
	icon.addPixmap(toolPicture(op, theme.ink), QIcon::Active);
	for (const auto mode : { QIcon::Normal, QIcon::Active })
		icon.addPixmap(toolPicture(op, theme.accent), mode, QIcon::On);
	return icon;
}
QString webAddress(const QString& address)
{
	return md::imageDestination(
	  QString::fromUtf8(QUrl(address).toEncoded(QUrl::FullyEncoded)));
}
} // namespace

ResizeHandle::ResizeHandle(QWidget* parent, bool atRight)
  : QWidget(parent)
  , right(atRight)
{
	setCursor(Qt::SizeHorCursor);
	setToolTip(tr("Drag to resize"));
	setAccessibleName(atRight ? tr("Resize from the right")
							  : tr("Resize from the left"));
	resize(14, 36);
	QWidget::hide();
}
void ResizeHandle::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	// Readable on light and dark pictures.
	painter.setPen(QPen(Qt::white, 1));
	painter.setBrush(color);
	painter.drawRoundedRect(QRectF(rect()).adjusted(4, 2, -4, -2), 3, 3);
}
void ResizeHandle::mousePressEvent(QMouseEvent* event)
{
	if (event->button() == Qt::LeftButton)
		start = event->globalPosition().toPoint().x();
	else if (start)
	{
		start.reset();
		emit canceled();
	}
}
void ResizeHandle::mouseMoveEvent(QMouseEvent* event)
{
	if (start)
		emit dragged(event->globalPosition().toPoint().x() - *start);
}
void ResizeHandle::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() != Qt::LeftButton || !start)
		return;
	const auto from = *std::exchange(start, std::nullopt);
	emit released(event->globalPosition().toPoint().x() - from);
}

MediaTools::MediaTools(Editor& editor)
  : QObject(&editor)
  , uploader(this)
  , e(editor)
{
	e.viewport()->installEventFilter(this);
	e.installEventFilter(this);
	leave.setSingleShot(true);
	leave.setInterval(300);
	connect(&leave, &QTimer::timeout, this, &MediaTools::hide);
	refresh.setSingleShot(true);
	refresh.setInterval(50);
	connect(&refresh,
			&QTimer::timeout,
			this,
			[this]
			{
				hide();
				e.syntax->rehighlight();
				e.viewport()->update();
			});
	connect(&RemoteImages::instance(),
			&RemoteImages::loaded,
			this,
			[this]
			{
				if (e.toPlainText().contains("http", Qt::CaseInsensitive))
					refresh.start();
			});
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			[this](const Preferences& before)
			{
				const auto& now = preferences();
				if (before.plantumlServer != now.plantumlServer)
				{
					e.plantuml.clear();
					e.scanDiagrams();
				}
				if (before.renderHtml != now.renderHtml)
					refresh.start();
			});
	connect(&e.plantuml,
			&Plantuml::updated,
			this,
			[this]
			{
				if (!e.scan.isActive())
					e.layoutDiagrams(true);
			});
	connect(
	  e.verticalScrollBar(), &QScrollBar::valueChanged, this, &MediaTools::hide);
	connect(e.document(),
			&QTextDocument::contentsChange,
			this,
			[this](int, int removed, int added)
			{
				if (removed || added)
					hide();
			});
	connect(&uploader,
			&Uploader::changed,
			this,
			[this](bool busy)
			{
				if (progress)
					progress->deleteLater();
				if (!busy)
					return;
				progress = new QProgressDialog(
				  tr("Uploading the picture…"), tr("Cancel"), 0, 0, e.window());
				progress->setAutoClose(false);
				progress->setAutoReset(false);
				progress->setMinimumDuration(500);
				connect(progress,
						&QProgressDialog::canceled,
						&uploader,
						&Uploader::cancel);
			});
}

void MediaTools::build()
{
	bar = new QWidget(e.viewport());
	bar->setObjectName("mediaTools");
	bar->setCursor(Qt::ArrowCursor);
	auto row = new QHBoxLayout(bar);
	row->setContentsMargins(4, 4, 4, 4);
	row->setSpacing(0);
	chrome::frame(*bar);
	for (const auto& [op, name, image, diagram] : commands)
	{
		if (op == Op::Upload)
			continue;
		auto button = new QToolButton(bar);
		button->setToolTip(Label(name).shown);
		button->setAccessibleName(Label(name).shown);
		button->setFocusPolicy(Qt::NoFocus);
		button->setAutoRaise(true);
		button->setIconSize({ 18, 18 });
		button->setCheckable(!alignment(op).isEmpty());
		connect(button,
				&QToolButton::clicked,
				this,
				[this, op]
				{
					if (const auto target = shown)
						run(op, *target);
				});
		row->addWidget(button);
		buttons.insert(op, button);
	}
	left = new ResizeHandle(e.viewport(), false);
	right = new ResizeHandle(e.viewport(), true);
	band = new QRubberBand(QRubberBand::Rectangle, e.viewport());
	band->setAttribute(Qt::WA_TransparentForMouseEvents);
	for (const auto& handle : { left, right })
	{
		connect(handle.data(),
				&ResizeHandle::dragged,
				this,
				[this](int distance)
				{
					if (!shown)
						return;
					const auto width =
					  distance ? draggedWidth(distance) : qRound(shown->box.width());
					auto box = shown->box;
					const auto height = box.height() * width / box.width();
					box = { box.left(), box.top(), qreal(width), height };
					const auto found = e.image(shown->block.text());
					if (found && found->align == "right")
						box.moveRight(shown->box.right());
					else if (!found || found->align != "left")
						box.moveLeft(shown->box.center().x() - width / 2.0);
					band->setGeometry(box.toRect());
					band->show();
					bar->hide();
				});
		connect(
		  handle.data(), &ResizeHandle::canceled, this, &MediaTools::hide);
		connect(handle.data(),
				&ResizeHandle::released,
				this,
				[this](int distance)
				{
					const auto target = shown;
					const int width = target ? draggedWidth(distance) : 0;
					hide();
					if (!target || !distance || e.isReadOnly())
						return;
					const auto line = target->block.text();
					if (const auto found = e.image(line))
						setLine(target->block,
								md::resized(line, *found, qRound(width / e.zoom)));
				});
	}
}
int MediaTools::draggedWidth(int distance) const
{
	const auto found = e.image(shown->block.text());
	if (!found)
		return qRound(shown->box.width());
	// A picture in the middle grows on both sides.
	const int change = found->align == "left"	 ? distance
					   : found->align == "right" ? -distance
					   : sender() == left		 ? -2 * distance
												 : 2 * distance;
	constexpr int smallest = 20;
	return qBound(smallest,
				  qRound(shown->box.width()) + change,
				  qMax(smallest, e.viewport()->width()));
}
std::optional<MediaTools::Target> MediaTools::at(QPointF point) const
{
	if (e.raw || !e.viewport()->rect().contains(point.toPoint()))
		return std::nullopt;
	const auto block = e.blockAt(point.y());
	auto rect = e.document()
				  ->documentLayout()
				  ->blockBoundingRect(block)
				  .translated(0, -e.verticalScrollBar()->value());
	rect.setLeft(0);
	rect.setWidth(e.viewport()->width());
	// Qt leaves the space of the line height out.
	auto following = block.next();
	while (following.isValid() && !following.isVisible())
		following = following.next();
	if (following.isValid())
		rect.setBottom(qMax(rect.bottom(),
							e.document()
								->documentLayout()
								->blockBoundingRect(following)
								.top() -
							  e.verticalScrollBar()->value()));
	if (!rect.contains(point))
		return std::nullopt;
	if (const auto anchor = e.diagramAnchors.constFind(block.blockNumber());
		anchor != e.diagramAnchors.cend())
	{
		const auto& chart = e.diagrams.at(anchor.value());
		const auto picture =
		  chart.math || chart.html ? nullptr : e.drawing(chart.source);
		if (!picture || picture->image.isNull())
			return std::nullopt;
		return Target{ e.document()->findBlockByNumber(chart.first),
					   anchor.value(),
					   rect };
	}
	if (e.active(block) || block.previous().userState() > 0 ||
		block.userState() > 0)
		return std::nullopt;
	const auto line = block.text();
	const auto found = e.image(line);
	if (!found)
		return std::nullopt;
	const auto box =
	  e.pictureBox(line, e.picture(found->address)).translated(0, rect.top());
	constexpr int near = 8;
	if (!box.adjusted(-near, 0, near, 0).contains(point))
		return std::nullopt;
	return Target{ block, -1, box };
}
std::optional<MediaTools::Target> MediaTools::atCursor() const
{
	const auto block = e.textCursor().block();
	const int line = block.blockNumber();
	for (int i = 0; i < e.diagrams.size(); ++i)
	{
		const auto& chart = e.diagrams.at(i);
		if (!chart.math && !chart.html && line >= chart.first &&
			line <= chart.last)
			return Target{ e.document()->findBlockByNumber(chart.first), i, {} };
	}
	if (block.previous().userState() > 0 || block.userState() > 0 ||
		!e.image(block.text()))
		return std::nullopt;
	return Target{ block, -1, {} };
}
void MediaTools::show(const Target& target)
{
	if (!bar)
		build();
	const bool chart = target.diagram >= 0;
	const bool locked = e.isReadOnly();
	const auto found =
	  chart ? std::nullopt : e.image(target.block.text());
	for (const auto& [op, name, image, diagram] : commands)
	{
		const auto button = buttons.value(op);
		if (!button)
			continue;
		button->setIcon(toolIcon(op, e.colors));
		const bool aligning = op == Op::Inline || !alignment(op).isEmpty();
		button->setVisible(op == Op::View || (!locked && !(chart && aligning)));
		if (button->isCheckable())
			button->setChecked(found && found->align == alignment(op));
	}
	bar->adjustSize();
	const auto page = QRectF(e.viewport()->rect());
	const auto seen = target.box.intersected(page);
	// The frame has a shadow around it, which may leave the page.
	const QSizeF size =
	  bar->size() - 2 * QSize(chrome::shadow, chrome::shadow);
	auto x = seen.right() - size.width() - 8;
	auto y = seen.top() + 8;
	// Above a small picture the toolbar would leave nothing to click.
	constexpr int small = 90;
	if (target.box.height() < small || target.box.width() < size.width() + 24)
	{
		x = target.box.center().x() - size.width() / 2;
		y = target.box.bottom();
		if (y + size.height() > page.bottom())
			y = target.box.top() - size.height();
	}
	x = qBound(0.0, x, qMax(0.0, page.right() - size.width()));
	y = qBound(0.0, y, qMax(0.0, page.bottom() - size.height()));
	bar->move(qRound(x) - chrome::shadow, qRound(y) - chrome::shadow);
	bar->show();
	bar->raise();
	const auto align = found ? found->align : QString{};
	for (const auto& handle : { left, right })
	{
		handle->color = e.colors.accent;
		const auto side = handle->right ? target.box.right() : target.box.left();
		handle->move(qRound(qBound(0.0,
								   side - handle->width() / 2.0,
								   page.right() - handle->width())),
					 qRound(seen.center().y() - handle->height() / 2.0));
		handle->setVisible(found && !locked &&
						   align != (handle->right ? "right" : "left"));
		handle->raise();
	}
	shown = target;
}
void MediaTools::hide()
{
	leave.stop();
	shown.reset();
	if (!bar)
		return;
	bar->hide();
	left->hide();
	right->hide();
	band->hide();
}
void MediaTools::hover(QPointF point)
{
	const auto target = at(point);
	if (!target)
	{
		if (shown && !leave.isActive())
			leave.start();
		return;
	}
	leave.stop();
	if (!shown || shown->block != target->block || shown->box != target->box)
		show(*target);
}
bool MediaTools::eventFilter(QObject* object, QEvent* event)
{
	const auto type = event->type();
	if (object == e.viewport())
	{
		if (type == QEvent::MouseMove)
		{
			const auto move = static_cast<QMouseEvent*>(event);
			if (!move->buttons())
				hover(move->position());
		}
		else if (type == QEvent::MouseButtonPress)
		{
			const auto press = static_cast<QMouseEvent*>(event);
			if (press->button() == Qt::LeftButton &&
				press->modifiers() == Qt::ControlModifier)
				if (const auto target = at(press->position()))
				{
					view(*target);
					return true;
				}
			hide();
		}
		else if (type == QEvent::Leave)
			leave.start();
		else if (type == QEvent::Resize)
			hide();
	}
	else if (type == QEvent::KeyPress && shown)
		hide();
	return QObject::eventFilter(object, event);
}

void MediaTools::run(Op op)
{
	if (const auto target = atCursor())
		run(op, *target);
	else
		emit e.problem(tr(
		  "Put the cursor on a line that holds only an image, or in a diagram."));
}
void MediaTools::run(Op op, const Target& target)
{
	const auto chosen = target;
	hide();
	if (!chosen.block.isValid())
		return;
	if (op == Op::View)
	{
		view(chosen);
		return;
	}
	if (e.isReadOnly())
		return;
	const bool chart = chosen.diagram >= 0;
	switch (op)
	{
		case Op::Edit:
			edit(chosen);
			break;
		case Op::Remove:
			remove(chosen);
			break;
		case Op::Upload:
			if (!chart)
				upload(chosen);
			break;
		default:
		{
			const auto line = chosen.block.text();
			if (const auto found = e.image(line); found && !chart)
				setLine(chosen.block, md::aligned(line, *found, alignment(op)));
		}
	}
}
void MediaTools::addActions(QMenu& menu, const Target& target)
{
	const bool chart = target.diagram >= 0;
	menu.addSeparator();
	for (const auto& [op, name, image, diagram] : commands)
	{
		const bool aligning = op == Op::Inline || !alignment(op).isEmpty();
		if (chart && (aligning || op == Op::Upload))
			continue;
		const auto& own = chart ? diagram : image;
		auto action = menu.addAction(Label(own.text ? own : name).shown);
		action->setEnabled(op == Op::View || !e.isReadOnly());
		connect(action,
				&QAction::triggered,
				this,
				[this, op, chosen = target] { run(op, chosen); });
	}
}
void MediaTools::setLine(QTextBlock block, const QString& text)
{
	const auto old = block.text();
	if (old == text)
		return;
	const auto shorter = qMin(old.size(), text.size());
	qsizetype head = 0, tail = 0;
	while (head < shorter && old.at(head) == text.at(head))
		++head;
	while (tail < shorter - head &&
		   old.at(old.size() - 1 - tail) == text.at(text.size() - 1 - tail))
		++tail;
	if (head > 0 && old.at(head - 1).isHighSurrogate())
		--head;
	if (tail > 0 && old.at(old.size() - tail).isLowSurrogate())
		--tail;
	QTextCursor change(block);
	change.setPosition(block.position() + int(head));
	change.setPosition(block.position() + int(old.size() - tail),
					   QTextCursor::KeepAnchor);
	change.insertText(text.sliced(head, text.size() - head - tail));
}
void MediaTools::view(const Target& target)
{
	hide();
	MediaViewer::Content content;
	const auto place =
	  e.path.isEmpty() ? QDir::home() : QFileInfo(e.path).absoluteDir();
	if (target.diagram >= 0)
	{
		if (target.diagram >= e.diagrams.size())
			return;
		const auto& chart = e.diagrams.at(target.diagram);
		const auto picture = e.drawing(chart.source);
		if (!picture || picture->image.isNull())
		{
			emit e.problem(tr("This diagram has no picture yet."));
			return;
		}
		content.title = md::diagramName(chart.kind);
		content.image = picture->image;
		content.density = picture->density;
		content.svg = picture->svg;
		content.diagram = true;
		const auto card = e.diagramCard(*picture);
		content.card = card.isValid() ? card : e.colors.paper;
		content.file = place.filePath(
		  QFileInfo(e.name()).completeBaseName() + "-diagram-" +
		  QString::number(target.diagram + 1));
	}
	else
	{
		const auto found = e.image(target.block.text());
		if (!found)
			return;
		content.image = e.picture(found->address);
		if (content.image.isNull())
		{
			emit e.problem(tr("This image is not available."));
			return;
		}
		// The editor keeps a smaller copy of a large picture.
		if (const auto file = fileOf(found->address);
			!file.isEmpty() && content.image.width() >= 2400)
		{
			QImageReader reader(file);
			reader.setAutoTransform(true);
			const auto size = reader.size();
			if (qint64(size.width()) * size.height() <= 48000000)
				if (const auto full = reader.read(); !full.isNull())
					content.image = full;
		}
		content.title = found->alt.isEmpty() ? tr("Image") : found->alt;
	}
	auto viewer = new MediaViewer(e.window(), std::move(content));
	viewer->open();
}
QString MediaTools::fileOf(const QString& address) const
{
	const QUrl url(address);
	if ((!url.scheme().isEmpty() && !url.isLocalFile()) || !url.host().isEmpty())
		return {};
	const auto name = url.isLocalFile()
						? url.toLocalFile()
						: QUrl::fromPercentEncoding(address.toUtf8());
	const auto base =
	  e.path.isEmpty() ? QDir::current() : QFileInfo(e.path).absoluteDir();
	const auto file = base.absoluteFilePath(name);
	// The editor refuses some places. Only what it shows is opened here.
	return !e.pending.contains(name) && QFileInfo(file).isFile() &&
			   !e.picture(address).isNull()
			 ? file
			 : QString{};
}
QString MediaTools::addressOf(const QString& file) const
{
	const auto base = QFileInfo(e.path).absoluteDir();
	auto near = e.path.isEmpty() ? file : base.relativeFilePath(file);
	// The same folder can have two names, such as /tmp and /private/tmp.
	if (near.startsWith("../"))
		near = QDir(base.canonicalPath())
				 .relativeFilePath(QFileInfo(file).canonicalFilePath());
	return QString::fromLatin1(
	  QUrl::toPercentEncoding(near.startsWith("../") ? file : near, "/:"));
}
void MediaTools::remove(const Target& target)
{
	auto end = target.block;
	if (target.diagram >= 0)
	{
		if (target.diagram >= e.diagrams.size())
			return;
		end = e.document()->findBlockByNumber(e.diagrams.at(target.diagram).last);
	}
	QTextCursor cursor(target.block);
	cursor.beginEditBlock();
	if (end.next().isValid())
		cursor.setPosition(end.next().position(), QTextCursor::KeepAnchor);
	else
	{
		// The last line goes together with the break before it.
		if (target.block.previous().isValid())
			cursor.setPosition(target.block.position() - 1);
		cursor.setPosition(end.position() + end.length() - 1,
						   QTextCursor::KeepAnchor);
	}
	cursor.removeSelectedText();
	cursor.endEditBlock();
}
void MediaTools::edit(const Target& target)
{
	if (target.diagram >= 0)
	{
		if (target.diagram < e.diagrams.size())
			e.jump(e.document()
					 ->findBlockByNumber(e.diagrams.at(target.diagram).first + 1)
					 .position());
		e.setFocus();
		return;
	}
	const auto line = target.block.text();
	const auto found = e.image(line);
	if (!found)
		return;
	auto dialog = new QDialog(e.window());
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setObjectName("imageDialog");
	dialog->setWindowTitle(tr("Edit Image"));
	auto form = new QFormLayout(dialog);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	const auto field = [&](const char* name, const QString& text)
	{
		auto entry = new QLineEdit(dialog);
		entry->setObjectName(name);
		entry->setMaxLength(2 * 1024 * 1024);
		entry->setText(text);
		entry->setCursorPosition(0);
		return entry;
	};
	auto address = field("address", found->address);
	auto choose = new QPushButton(tr("Choose…"), dialog);
	auto row = new QHBoxLayout;
	row->addWidget(address, 1);
	row->addWidget(choose);
	form->addRow(tr("Address"), row);
	auto alt = field("alt", found->alt);
	alt->setToolTip(tr("Read aloud, and shown when the image is missing"));
	form->addRow(tr("Alternative text"), alt);
	auto title = field("title", found->title);
	form->addRow(tr("Title"), title);
	auto accept = new QDialogButtonBox(
	  QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
	form->addRow(accept);
	chrome::fitTexts(*dialog, 0);
	dialog->resize(qMax(520, dialog->minimumWidth()),
				   dialog->sizeHint().height());
	connect(address,
			&QLineEdit::textChanged,
			accept,
			[accept](const QString& text)
			{
				accept->button(QDialogButtonBox::Ok)
				  ->setEnabled(!text.trimmed().isEmpty());
			});
	connect(accept, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
	connect(accept, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
	connect(
	  choose,
	  &QPushButton::clicked,
	  dialog,
	  [this, dialog, address]
	  {
		  const auto current = fileOf(address->text());
		  auto picker = new QFileDialog(
			dialog,
			tr("Choose Image"),
			current.isEmpty() ? QFileInfo(e.path).absolutePath()
							  : QFileInfo(current).absolutePath(),
			fileFilter(tr("Images"), "*.jpg *.jpeg *.png *.gif *.webp *.bmp"));
		  picker->setAttribute(Qt::WA_DeleteOnClose);
		  picker->setFileMode(QFileDialog::ExistingFile);
		  connect(picker,
				  &QFileDialog::fileSelected,
				  dialog,
				  [this, address](const QString& file)
				  { address->setText(addressOf(file)); });
		  picker->open();
	  });
	QTextCursor place(target.block);
	connect(dialog,
			&QDialog::accepted,
			this,
			[this, place, line, old = *found, address, alt, title]
			{
				if (e.isReadOnly() || place.block().text() != line)
				{
					emit e.problem(tr("The line of this image has changed."));
					return;
				}
				auto next = old;
				next.address = address->text().trimmed();
				next.alt = alt->text();
				next.title = title->text();
				setLine(place.block(), md::described(line, old, next));
			});
	dialog->open();
}

void MediaTools::insertAt(QTextCursor place, const QString& link)
{
	if (e.isReadOnly())
	{
		emit e.problem(
		  tr("The note is read-only now. The image is at\n%1").arg(link));
		return;
	}
	// A line of its own would end the table.
	if (e.gridRow(place.block()))
		place.insertText(link);
	else
		place.insertText((place.atBlockStart() ? QString{} : "\n") + link + "\n" +
						 (place.atBlockEnd() ? QString{} : "\n"));
}
bool MediaTools::uploadDropped(const QString& file)
{
	if (preferences().imageAction != "upload" ||
		preferences().uploader.trimmed().isEmpty() || e.isReadOnly())
		return false;
	const auto label = QFileInfo(file).completeBaseName();
	uploader.upload(
	  file,
	  [this, file, label, place = e.textCursor()](const Uploader::Result& result)
	  {
		  if (result.canceled)
			  return;
		  if (!result.error.isEmpty())
			  emit e.problem(result.error + "\n" +
							 tr("The note links the local file."));
		  insertAt(place,
				   "![" + label + "](" +
					 (result.error.isEmpty() ? webAddress(result.address)
											 : addressOf(file)) +
					 ")");
	  });
	return true;
}
bool MediaTools::uploadPasted(const QByteArray& bytes, const QString& name)
{
	if (preferences().imageAction != "upload" ||
		preferences().uploader.trimmed().isEmpty() || e.isReadOnly())
		return false;
	const auto folder = std::make_shared<QTemporaryDir>();
	const auto file = folder->filePath(name);
	if (!folder->isValid() || writeBytes(file, bytes))
		return false;
	uploader.upload(
	  file,
	  [this, folder, bytes, name, place = e.textCursor()](
		const Uploader::Result& result)
	  {
		  if (result.canceled)
			  return;
		  if (result.error.isEmpty())
		  {
			  insertAt(place, "![Image](" + webAddress(result.address) + ")");
			  return;
		  }
		  // Nothing else holds the pasted picture.
		  const auto stored = e.storeImage(bytes, name);
		  emit e.problem(result.error +
						 (stored
							? "\n" + tr("The image is stored beside the note.")
							: QString{}));
		  if (stored)
			  insertAt(place,
					   "![Image](" +
						 QString::fromLatin1(
						   QUrl::toPercentEncoding(*stored, "/:")) +
						 ")");
	  });
	return true;
}
void MediaTools::upload(const Target& target)
{
	const auto line = target.block.text();
	const auto found = e.image(line);
	if (!found)
		return;
	auto folder = std::shared_ptr<QTemporaryDir>{};
	auto file = fileOf(found->address);
	const auto name = QUrl::fromPercentEncoding(found->address.toUtf8());
	if (file.isEmpty() && e.pending.contains(name))
	{
		// The first save has not written this image yet.
		folder = std::make_shared<QTemporaryDir>();
		file = folder->filePath(QFileInfo(name).fileName());
		if (!folder->isValid() || writeBytes(file, e.pending.value(name)))
			file.clear();
	}
	if (file.isEmpty())
	{
		emit e.problem(tr("Only an image from this computer can be uploaded."));
		return;
	}
	uploader.upload(
	  file,
	  [this, folder, line, old = *found, place = QTextCursor(target.block)](
		const Uploader::Result& result)
	  {
		  if (result.canceled)
			  return;
		  if (!result.error.isEmpty())
			  emit e.problem(result.error);
		  else if (e.isReadOnly() || place.block().text() != line)
			  emit e.problem(
				tr("The line of this image has changed. Its address is\n%1")
				  .arg(result.address));
		  else
		  {
			  auto next = old;
			  next.address = webAddress(result.address);
			  setLine(place.block(), md::described(line, old, next));
		  }
	  });
}
void MediaTools::reload()
{
	e.pictures.clear();
	e.cacheSize = 0;
	e.plantuml.clear();
	if (preferences().remoteImages)
		RemoteImages::instance().reload();
	e.requestDiagrams();
	refresh.start();
}
