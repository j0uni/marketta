#include "popups.h"
#include "chrome.h"
#include "editor.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

namespace
{
constexpr int gap = 4;

enum class Glyph
{
	Strong,
	Emphasis,
	Underline,
	Strike,
	Highlight,
	Code,
	Math,
	Link,
	Image,
	Text,
	Background,
	Clear,
	Swatch,
	None
};
class FormatButton final : public QToolButton
{
  public:
	FormatButton(QWidget* parent,
				 Editor& owner,
				 Glyph glyph,
				 const QString& name,
				 QColor paint = {})
	  : QToolButton(parent)
	  , editor(&owner)
	  , kind(glyph)
	  , color(paint)
	{
		setFocusPolicy(Qt::NoFocus);
		setToolTip(name);
		setAccessibleName(name);
		setFixedSize(28, 28);
	}

  protected:
	void paintEvent(QPaintEvent*) override
	{
		if (!editor)
			return;
		const auto& theme = editor->colors;
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (underMouse() || isDown() || isChecked())
		{
			painter.setPen(Qt::NoPen);
			painter.setBrush(theme.active);
			painter.drawRoundedRect(rect(), chrome::corner, chrome::corner);
		}
		const auto ink = theme.ink;
		painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.setBrush(Qt::NoBrush);
		const auto letter = [&](const QString& text, auto&& change)
		{
			auto font = theme.font(15);
			change(font);
			painter.setFont(font);
			painter.drawText(rect(), Qt::AlignCenter, text);
		};
		const auto keep = [](QFont&) {};
		switch (kind)
		{
			case Glyph::Strong:
				letter("B", [](QFont& f) { f.setBold(true); });
				break;
			case Glyph::Emphasis:
				letter("I",
					   [](QFont& f)
					   {
						   f.setFamily("Georgia");
						   f.setItalic(true);
					   });
				break;
			case Glyph::Underline:
				letter("U", [](QFont& f) { f.setUnderline(true); });
				break;
			case Glyph::Strike:
				letter("S", [](QFont& f) { f.setStrikeOut(true); });
				break;
			case Glyph::Highlight:
				painter.fillRect(QRectF(6, 7, 16, 15), QColor(246, 203, 79, 150));
				letter("H", keep);
				break;
			case Glyph::Code:
				painter.drawPolyline(
				  QPolygonF{ { 10, 9.5 }, { 5.5, 14 }, { 10, 18.5 } });
				painter.drawPolyline(
				  QPolygonF{ { 18, 9.5 }, { 22.5, 14 }, { 18, 18.5 } });
				painter.drawLine(QPointF(15.5, 8), QPointF(12.5, 20));
				break;
			case Glyph::Math:
				painter.drawPolyline(QPolygonF{
				  { 5, 15 }, { 7.5, 14 }, { 10, 20 }, { 13, 8 }, { 23, 8 } });
				painter.drawLine(QPointF(15, 12.5), QPointF(20.5, 19));
				painter.drawLine(QPointF(20.5, 12.5), QPointF(15, 19));
				break;
			case Glyph::Link:
				painter.translate(14, 14);
				painter.rotate(-45);
				painter.drawRoundedRect(QRectF(-9.5, -3, 10.5, 6), 3, 3);
				painter.drawRoundedRect(QRectF(-1, -3, 10.5, 6), 3, 3);
				break;
			case Glyph::Image:
				painter.drawRoundedRect(QRectF(5.5, 7.5, 17, 13), 2, 2);
				painter.drawPolyline(QPolygonF{
				  { 6, 18 }, { 11, 13 }, { 14.5, 16.5 }, { 17, 14 }, { 22, 18.5 } });
				painter.drawEllipse(QPointF(17.5, 11), 1.1, 1.1);
				break;
			case Glyph::Text:
				letter("A", keep);
				painter.fillRect(QRectF(7.5, 22, 13, 2.5), QColor(0xd14343));
				break;
			case Glyph::Background:
				painter.setPen(Qt::NoPen);
				painter.setBrush(QColor(0xa9d4f5));
				painter.drawRoundedRect(QRectF(5, 5, 18, 18), 3, 3);
				painter.setPen(QColor(0x1f2a33));
				letter("A", keep);
				break;
			case Glyph::Clear:
				letter("T", keep);
				painter.drawLine(QPointF(7, 21), QPointF(21, 7));
				break;
			case Glyph::Swatch:
				painter.setPen(QPen(theme.border, 1));
				painter.setBrush(color);
				painter.drawEllipse(QPointF(14, 14), 8, 8);
				break;
			case Glyph::None:
				painter.setPen(QPen(theme.muted, 1.4));
				painter.drawEllipse(QPointF(14, 14), 8, 8);
				painter.drawLine(QPointF(8.5, 19.5), QPointF(19.5, 8.5));
				break;
		}
	}

  private:
	QPointer<Editor> editor;
	Glyph kind;
	QColor color;
};
} // namespace

Popup::Popup(Editor& owner)
  : QWidget(&owner)
  , page(&owner)
{
	setFocusPolicy(Qt::NoFocus);
	setCursor(Qt::ArrowCursor);
	chrome::frame(*this);
	hide();
}
QRect Popup::body() const
{
	constexpr int s = chrome::shadow;
	return geometry().adjusted(s, s, -s, -s);
}
bool Popup::showBeside(QRect place, bool preferAbove, bool centered)
{
	if (!page)
		return false;
	if (layout())
		layout()->activate();
	// The shadow may reach over the text and the edges. The panel may not.
	constexpr int s = chrome::shadow;
	const QSize margin(2 * s, 2 * s);
	const auto size = (sizeHint() - margin)
						.boundedTo(page->size() - QSize(2 * gap, 2 * gap));
	resize(size + margin);
	const int above = place.top() - size.height() - gap;
	const int below = place.bottom() + 1 + gap;
	const bool roomAbove = above >= 0;
	const bool roomBelow = below + size.height() <= page->height();
	if (!roomAbove && !roomBelow)
	{
		hide();
		return false;
	}
	const int y = roomAbove && (preferAbove || !roomBelow) ? above : below;
	const int x =
	  centered ? place.center().x() - size.width() / 2 : place.left();
	move(qBound(gap, x, qMax(gap, page->width() - size.width() - gap)) - s,
		 y - s);
	show();
	raise();
	return true;
}
void Popup::mousePressEvent(QMouseEvent* event)
{
	// The editor must not take a click on the panel for one on the text. One
	// on the shadow is meant for the text.
	event->accept();
	const auto at = mapToParent(event->position().toPoint());
	if (!page || body().contains(at))
		return;
	hide();
	const auto view = page->viewport();
	const auto global = event->globalPosition();
	for (const auto type :
		 { QEvent::MouseButtonPress, QEvent::MouseButtonRelease })
	{
		QMouseEvent click(type,
						  view->mapFromGlobal(global),
						  global,
						  event->button(),
						  type == QEvent::MouseButtonPress ? event->buttons()
														   : Qt::NoButton,
						  event->modifiers());
		QCoreApplication::sendEvent(view, &click);
	}
}
void Popup::mouseReleaseEvent(QMouseEvent* event)
{
	event->accept();
}
void Popup::mouseMoveEvent(QMouseEvent* event)
{
	event->accept();
}

Suggestions::Suggestions(Editor& owner)
  : Popup(owner)
{
	setObjectName("suggestions");
	auto box = new QVBoxLayout(this);
	box->setContentsMargins(8, 8, 8, 8);
	list = new QListWidget(this);
	list->setFocusPolicy(Qt::NoFocus);
	list->setFrameShape(QFrame::NoFrame);
	list->setAccessibleName(tr("Suggestions"));
	list->setUniformItemSizes(true);
	chrome::quiet(*list);
	box->addWidget(list);
	connect(list, &QListWidget::itemClicked, this, &Suggestions::choose);
}
void Suggestions::setChoices(QList<Choice> entries)
{
	constexpr int shown = 8;
	items = std::move(entries);
	list->clear();
	for (const auto& entry : std::as_const(items))
	{
		auto row = new QListWidgetItem(entry.label, list);
		row->setData(chrome::detailRole, entry.detail);
	}
	list->setCurrentRow(0);
	list->setFixedSize(300, chrome::rowHeight * int(qMin(items.size(), qsizetype(shown))));
}
void Suggestions::step(int rows)
{
	const int count = list->count();
	const int next = list->currentRow() + rows;
	// Single steps go around, pages stop at the ends.
	list->setCurrentRow(qAbs(rows) == 1 ? (next + count) % count
										: qBound(0, next, count - 1));
}
void Suggestions::choose()
{
	const int row = list->currentRow();
	if (row < 0 || row >= items.size())
		return;
	const auto run = items.at(row).run;
	hide();
	run();
}

FormatBar::FormatBar(Editor& owner)
  : Popup(owner)
{
	setObjectName("formatBar");
	auto box = new QVBoxLayout(this);
	box->setContentsMargins(8, 8, 8, 8);
	box->setSpacing(2);
	auto buttons = new QHBoxLayout;
	buttons->setSpacing(1);
	box->addLayout(buttons);
	const auto add =
	  [&](Glyph glyph, const QString& name, std::function<void(Editor&)> run)
	{
		auto button = new FormatButton(this, owner, glyph, name);
		buttons->addWidget(button);
		connect(button,
				&QToolButton::clicked,
				this,
				[this, run]
				{
					run(editor());
					emit applied();
				});
	};
	const auto mark = [](const QString& before, const QString& after)
	{ return [=](Editor& e) { e.wrap(before, after); }; };
	add(Glyph::Strong, tr("Strong"), mark("**", "**"));
	add(Glyph::Emphasis, tr("Emphasis"), mark("*", "*"));
	add(Glyph::Underline, tr("Underline"), mark("<u>", "</u>"));
	add(Glyph::Strike, tr("Strike"), mark("~~", "~~"));
	add(Glyph::Highlight, tr("Highlight"), mark("==", "=="));
	add(Glyph::Code, tr("Code"), mark("`", "`"));
	add(Glyph::Math, tr("Inline Math"), mark("$", "$"));
	add(Glyph::Link, tr("Link"), [](Editor& e) { e.insertLinkMarkup(false); });
	add(Glyph::Image, tr("Image"), [](Editor& e) { e.insertLinkMarkup(true); });
	for (const bool text : { true, false })
	{
		auto button =
		  new FormatButton(this,
						   owner,
						   text ? Glyph::Text : Glyph::Background,
						   text ? tr("Text Color") : tr("Background Color"));
		buttons->addWidget(button);
		connect(button,
				&QToolButton::clicked,
				this,
				[this, text]
				{ openColors(text ? "color" : "background-color"); });
	}
	add(Glyph::Clear, tr("Clear Format"), [](Editor& e) { e.clearStyle(); });
	colors = new QWidget(this);
	colors->setObjectName("formatColors");
	colors->hide();
	box->addWidget(colors);
}
void FormatBar::reset()
{
	property.clear();
	colors->hide();
}
void FormatBar::openColors(const QString& wanted)
{
	struct Swatch
	{
		const char* name;
		QRgb ink, paper;
	};
	static const QList<Swatch> swatches{
		{ QT_TR_NOOP("Red"), 0xd14343, 0xfbd5d5 },
		{ QT_TR_NOOP("Orange"), 0xc2620a, 0xfde0c2 },
		{ QT_TR_NOOP("Yellow"), 0xa67c00, 0xfaedb0 },
		{ QT_TR_NOOP("Green"), 0x2f8f4e, 0xcdeed6 },
		{ QT_TR_NOOP("Blue"), 0x2878b5, 0xcfe5f8 },
		{ QT_TR_NOOP("Purple"), 0x7d55c7, 0xe3d8f7 },
		{ QT_TR_NOOP("Pink"), 0xc2417f, 0xf9d3e5 },
		{ QT_TR_NOOP("Gray"), 0x777777, 0xe4e4e4 }
	};
	const bool same = std::exchange(property, wanted) == wanted;
	if (same && !colors->isHidden())
	{
		reset();
		emit applied();
		return;
	}
	qDeleteAll(colors->findChildren<QToolButton*>(Qt::FindDirectChildrenOnly));
	delete colors->layout();
	auto row = new QHBoxLayout(colors);
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(1);
	const auto add = [&](Glyph glyph, const QString& name, const QString& value)
	{
		auto button =
		  new FormatButton(colors, editor(), glyph, name, QColor(value));
		row->addWidget(button);
		connect(button,
				&QToolButton::clicked,
				this,
				[this, value]
				{
					editor().setColor(property, value);
					emit applied();
				});
	};
	for (const auto& swatch : swatches)
		add(Glyph::Swatch,
			tr(swatch.name),
			QColor(wanted == "color" ? swatch.ink : swatch.paper).name());
	add(Glyph::None, tr("No Color"), {});
	row->addStretch();
	colors->show();
	emit applied();
}

HoverCard::HoverCard(Editor& owner)
  : Popup(owner)
{
	setObjectName("hoverCard");
	auto box = new QHBoxLayout(this);
	box->setContentsMargins(12, 8, 8, 8);
	box->setSpacing(4);
	label = new QLabel(this);
	label->setTextFormat(Qt::PlainText);
	box->addWidget(label, 1);
	address = new QLineEdit(this);
	address->setAccessibleName(tr("Address"));
	address->setMinimumWidth(280);
	address->installEventFilter(this);
	box->addWidget(address, 1);
	const auto button = [&](const QString& text)
	{
		auto result = new QToolButton(this);
		result->setText(text);
		result->setFocusPolicy(Qt::NoFocus);
		box->addWidget(result, 0, Qt::AlignBottom);
		return result;
	};
	openButton = button(tr("Open"));
	editButton = button(tr("Edit"));
	removeButton = button(tr("Remove Link"));
	connect(openButton,
			&QToolButton::clicked,
			this,
			[this]
			{
				const auto run = content.open;
				hide();
				if (run)
					run();
			});
	connect(editButton,
			&QToolButton::clicked,
			this,
			[this]
			{
				label->hide();
				editButton->hide();
				removeButton->hide();
				openButton->hide();
				address->setText(content.text);
				address->show();
				address->selectAll();
				address->setFocus();
				layout()->activate();
				adjustSize();
			});
	connect(removeButton,
			&QToolButton::clicked,
			this,
			[this]
			{
				const auto run = content.remove;
				hide();
				if (run)
					run();
			});
}
void HoverCard::setContent(Content next)
{
	content = std::move(next);
	const auto metrics = label->fontMetrics();
	const bool link = bool(content.edit) || !content.text.contains(' ');
	const int limit = qMax(120, qMin(420, editor().width() - 80));
	label->setMinimumWidth(0);
	if (link)
	{
		label->setWordWrap(false);
		label->setText(
		  metrics.elidedText(content.text, Qt::ElideMiddle, limit * 2 / 3));
	}
	else
	{
		label->setWordWrap(true);
		label->setText(content.text);
		label->setMinimumWidth(
		  qMin(limit, metrics.horizontalAdvance(content.text) + 12));
	}
	label->show();
	address->hide();
	openButton->setText(content.openLabel);
	openButton->setVisible(bool(content.open));
	editButton->setVisible(bool(content.edit));
	removeButton->setVisible(bool(content.remove));
}
bool HoverCard::editing() const
{
	return isVisible() && !address->isHidden();
}
void HoverCard::leaveEvent(QEvent* event)
{
	Popup::leaveEvent(event);
	emit left();
}
bool HoverCard::eventFilter(QObject* target, QEvent* event)
{
	if (target == address && event->type() == QEvent::KeyPress)
	{
		const auto key = static_cast<QKeyEvent*>(event)->key();
		const bool accept = key == Qt::Key_Return || key == Qt::Key_Enter;
		if (accept || key == Qt::Key_Escape)
		{
			const auto run = content.edit;
			const auto text = address->text().trimmed();
			hide();
			emit finished();
			if (accept && run && !text.isEmpty())
				run(text);
			return true;
		}
	}
	if (target == address && event->type() == QEvent::FocusOut)
		QMetaObject::invokeMethod(this, &QWidget::hide, Qt::QueuedConnection);
	return Popup::eventFilter(target, event);
}

Grip::Grip(Editor& owner, Shape form)
  : QWidget(&owner)
  , page(&owner)
  , shape(form)
{
	setFocusPolicy(Qt::NoFocus);
	setCursor(Qt::OpenHandCursor);
	setToolTip(form == Block ? tr("Block. Click for a menu, drag to move.")
			   : form == Row
				 ? tr("Table row. Click for a menu, drag to move.")
				 : tr("Table column. Click for a menu, drag to move."));
	setAccessibleName(form == Block ? tr("Block handle")
					  : form == Row ? tr("Table row handle")
									: tr("Table column handle"));
	setObjectName(form == Block ? "blockHandle"
				  : form == Row ? "rowHandle"
								: "columnHandle");
	setFixedSize(form == Block ? QSize(18, 22)
				 : form == Row ? QSize(12, 24)
							   : QSize(28, 12));
	hide();
}
void Grip::cancel()
{
	pressed.reset();
	moving = false;
}
void Grip::paintEvent(QPaintEvent*)
{
	if (!page)
		return;
	const auto& theme = page->colors;
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const bool hot = underMouse() || moving;
	if (shape != Block || hot)
	{
		painter.setPen(shape == Block ? QPen(Qt::NoPen) : QPen(theme.border));
		painter.setBrush(hot ? theme.active : theme.paper);
		painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
								4,
								4);
	}
	painter.setPen(Qt::NoPen);
	painter.setBrush(hot ? theme.accent : theme.muted);
	const auto middle = QRectF(rect()).center();
	const int across = shape == Column ? 3 : 2, down = shape == Column ? 1 : 3;
	for (int x = 0; x < across; ++x)
		for (int y = 0; y < down; ++y)
			painter.drawEllipse(middle + QPointF((x - (across - 1) / 2.0) * 5,
												 (y - (down - 1) / 2.0) * 5),
								1.3,
								1.3);
}
void Grip::enterEvent(QEnterEvent*)
{
	update();
}
void Grip::leaveEvent(QEvent*)
{
	update();
}
void Grip::mousePressEvent(QMouseEvent* event)
{
	if (event->button() == Qt::LeftButton)
		pressed = event->globalPosition().toPoint();
}
void Grip::mouseMoveEvent(QMouseEvent* event)
{
	const auto now = event->globalPosition().toPoint();
	if (!pressed || !page)
		return;
	if (!moving && (now - *pressed).manhattanLength() <
					 QApplication::startDragDistance())
		return;
	moving = true;
	setCursor(Qt::ClosedHandCursor);
	emit dragged(page->viewport()->mapFromGlobal(now));
}
void Grip::mouseReleaseEvent(QMouseEvent* event)
{
	if (event->button() != Qt::LeftButton || !pressed || !page)
		return;
	pressed.reset();
	setCursor(Qt::OpenHandCursor);
	const auto now = event->globalPosition().toPoint();
	if (std::exchange(moving, false))
		emit dropped(page->viewport()->mapFromGlobal(now));
	else
		emit clicked(now);
}
