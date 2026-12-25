#include "chrome.h"
#include "themes.h"
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>

namespace
{
QColor mix(QColor color, double alpha)
{
	color.setAlphaF(float(alpha));
	return color;
}
constexpr auto themeProperty = "markettaTheme";
class Frame final : public QObject
{
  public:
	explicit Frame(QWidget& popup)
	  : QObject(&popup)
	{
		popup.installEventFilter(this);
	}

  protected:
	bool eventFilter(QObject* target, QEvent* event) override
	{
		if (event->type() != QEvent::Paint)
			return false;
		const auto popup = static_cast<QWidget*>(target);
		QPainter painter(popup);
		constexpr int s = chrome::shadow;
		chrome::paintFrame(painter,
						   QRectF(popup->rect()).adjusted(s, s, -s, -s),
						   chrome::theme(*popup));
		// The widget would paint its square background over the frame.
		return true;
	}
};
// Dialogs get a title bar and native controls that match the page.
class Dresser final : public QObject
{
  public:
	using QObject::QObject;

  protected:
	bool eventFilter(QObject* target, QEvent* event) override
	{
		if (event->type() == QEvent::Polish && target->isWidgetType())
			if (const auto dialog = qobject_cast<QDialog*>(target))
				tidy(*dialog);
		if (event->type() == QEvent::Show && target->isWidgetType())
			if (const auto dialog = qobject_cast<QDialog*>(target))
			{
				chrome::matchTitleBar(*dialog, chrome::theme(*dialog));
				// Windows do not inherit colors from their parents.
				if (dialog->parentWidget())
					dialog->setPalette(dialog->parentWidget()->palette());
			}
		return false;
	}

  private:
	static void tidy(QDialog& dialog)
	{
		// The text says what it is about. A large picture only shouts.
		if (const auto message = qobject_cast<QMessageBox*>(&dialog))
			message->setIcon(QMessageBox::NoIcon);
		for (const auto child : dialog.findChildren<QWidget*>())
			if (qobject_cast<QAbstractButton*>(child) ||
				qobject_cast<QAbstractSpinBox*>(child) ||
				qobject_cast<QComboBox*>(child) ||
				qobject_cast<QLineEdit*>(child))
				chrome::alignBox(*child);
		// Room for a file name or an address.
		if (const auto input = qobject_cast<QInputDialog*>(&dialog);
			input && input->inputMode() == QInputDialog::TextInput)
			for (const auto field : input->findChildren<QLineEdit*>())
				field->setMinimumWidth(320);
	}
};
} // namespace

namespace chrome
{
const Theme& theme(const QWidget& widget)
{
	for (auto next = &widget; next; next = next->parentWidget())
		if (const auto name = next->property(themeProperty).toString();
			!name.isEmpty())
			for (const auto& entry : themes())
				if (entry.name == name)
					return entry;
	return themes().first();
}
void setTheme(QWidget& window, const Theme& theme)
{
	static const QPointer<Dresser> dresser = []
	{
		auto filter = new Dresser(qApp);
		qApp->installEventFilter(filter);
		return filter;
	}();
	window.setProperty(themeProperty, theme.name);
	matchTitleBar(window, theme);
}
void fitTexts(QWidget& dialog, int least)
{
	for (const auto form : dialog.findChildren<QFormLayout*>())
		for (int row = 0; row < form->rowCount(); ++row)
			if (const auto label = form->itemAt(row, QFormLayout::LabelRole))
				// Qt gives the labels at most a third of the width.
				least = qMax(least, 3 * label->sizeHint().width() + 60);
	for (const auto tabs : dialog.findChildren<QTabWidget*>())
		least = qMax(least, tabs->tabBar()->sizeHint().width() + 40);
	dialog.setMinimumWidth(least);
}
void alignBox(QWidget& control)
{
	control.setAttribute(Qt::WA_LayoutUsesWidgetRect);
	control.updateGeometry();
}
void clearable(QLineEdit& field)
{
	field.setClearButtonEnabled(true);
	if (const auto button = field.findChild<QToolButton*>())
		if (const auto action = button->defaultAction())
			action->setIcon(QIcon(":/chrome/clear.png"));
}
QString colored(QString rules, const Theme& theme)
{
	for (const auto& [name, color] :
		 { std::pair{ "$paper", theme.paper },
		   { "$sidebar", theme.sidebar },
		   { "$ink", theme.ink },
		   { "$muted", theme.muted },
		   { "$border", theme.border },
		   { "$rule", theme.rule },
		   { "$active", theme.active },
		   { "$accent", theme.accent },
		   { "$error", legible(theme.removed, { theme.paper }, 4.5) } })
		rules.replace(QLatin1StringView(name), color.name());
	const bool light = theme.accent.lightness() < 150;
	return rules.replace(QLatin1StringView("$check"),
						 QLatin1StringView(light ? "light" : "dark"));
}
QString buttons(const Theme& theme)
{
	return colored(R"(
QToolButton { border:1px solid transparent; border-radius:6px; background:transparent; color:$ink; padding:3px 6px; font-size:13px; }
QToolButton:hover, QToolButton:pressed { background:$active; }
QToolButton:checked { color:$accent; }
QToolButton:focus { border-color:$accent; }
QToolButton:disabled { color:$muted; }
QToolButton::menu-indicator { image:none; width:0px; }
QPushButton { border:1px solid $border; border-radius:6px; background:$paper; color:$ink; padding:5px 14px; min-height:18px; font-size:13px; }
QPushButton:hover, QPushButton:pressed { background:$active; }
QPushButton:default { background:$accent; border-color:$accent; color:$paper; }
QPushButton:default:hover { border-color:$ink; }
QPushButton:focus { border:2px solid $accent; padding:4px 13px; }
QPushButton:default:focus { border:2px solid $ink; }
QPushButton:disabled { background:$sidebar; border-color:$border; color:$muted; }
)",
				theme);
}
QString fields(const Theme& theme)
{
	return colored(R"(
QLineEdit { background:$paper; color:$ink; border:1px solid $border; border-radius:6px; padding:5px 7px; font-size:13px; }
QLineEdit:focus { border-color:$accent; }
QLineEdit:disabled { background:$sidebar; color:$muted; }
QPlainTextEdit { background:$paper; color:$ink; border:1px solid $border; border-radius:6px; font-size:13px; }
QAbstractSpinBox, QComboBox { background:$paper; color:$ink; border:1px solid $border; border-radius:6px; padding:4px 7px; min-height:18px; font-size:13px; selection-background-color:$active; selection-color:$ink; }
QAbstractSpinBox:focus, QComboBox:focus { border-color:$accent; }
QAbstractSpinBox:disabled, QComboBox:disabled { background:$sidebar; color:$muted; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { subcontrol-origin:border; width:18px; border:none; background:transparent; }
QAbstractSpinBox::up-button { subcontrol-position:top right; margin-top:2px; }
QAbstractSpinBox::down-button { subcontrol-position:bottom right; margin-bottom:2px; }
QAbstractSpinBox::up-arrow { image:url(:/chrome/up.png); width:10px; height:10px; }
QAbstractSpinBox::down-arrow, QComboBox::down-arrow { image:url(:/chrome/down.png); width:10px; height:10px; }
QComboBox::drop-down { subcontrol-position:center right; width:20px; border:none; }
QComboBox QAbstractItemView { background:$paper; color:$ink; border:1px solid $border; padding:4px; selection-background-color:$active; selection-color:$ink; }
QCheckBox { spacing:7px; }
QCheckBox::indicator { width:14px; height:14px; border:1px solid $muted; border-radius:4px; background:$paper; }
QCheckBox::indicator:checked { background:$accent; border-color:$accent; image:url(:/chrome/check-$check.png); }
QCheckBox::indicator:focus { border:2px solid $accent; width:12px; height:12px; }
QCheckBox::indicator:checked:focus { border-color:$ink; }
QCheckBox::indicator:disabled { border-color:$border; }
QLabel, QCheckBox, QRadioButton, QGroupBox { color:$ink; font-size:13px; }
QRadioButton:focus { color:$accent; }
#note { color:$muted; font-size:12px; }
#problem { color:$error; font-size:12px; }
)",
				theme);
}
QString lists(const Theme& theme)
{
	return colored(R"(
QTreeView, QListView { background:transparent; color:$ink; border:none; outline:none; font-size:13px; selection-background-color:transparent; selection-color:$ink; }
QTableView { background:$paper; color:$ink; border:none; outline:none; font-size:13px; selection-background-color:$active; selection-color:$ink; }
QTableView::item { border:none; padding:0px 8px; }
QTableView::item:selected { background:$active; color:$ink; }
QHeaderView, QHeaderView::section { background:$paper; color:$muted; border:none; font-size:12px; font-weight:400; }
QHeaderView::section { border-bottom:1px solid $rule; padding:5px 8px; }
QScrollArea, #scrolled { background:transparent; border:none; }
QScrollBar:vertical { width:10px; background:transparent; }
QScrollBar:horizontal { height:10px; background:transparent; }
QScrollBar::handle { background:$border; border-radius:3px; margin:2px; }
QScrollBar::handle:vertical { min-height:28px; }
QScrollBar::handle:horizontal { min-width:28px; }
QScrollBar::add-line, QScrollBar::sub-line { width:0px; height:0px; }
QScrollBar::add-page, QScrollBar::sub-page { background:none; }
)",
				theme);
}
QString menus(const Theme& theme)
{
	return colored(R"(
QMenu { background:$paper; color:$ink; border:1px solid $border; padding:5px; font-size:13px; }
QMenu::item { padding:5px 22px 5px 24px; border-radius:5px; }
QMenu::item:selected { background:$active; }
QMenu::item:disabled { color:$muted; }
QMenu::separator { height:1px; background:$border; margin:5px 8px; }
QToolTip { background:$paper; color:$ink; border:1px solid $border; padding:4px 6px; }
)",
				theme);
}
QString sheet(const Theme& theme)
{
	return colored("QDialog { background:$paper; color:$ink; } QMessageBox QLabel { font-weight:400; }\n", theme) +
		   buttons(theme) + fields(theme) + lists(theme) + menus(theme);
}

void paintFrame(QPainter& painter, const QRectF& body, const Theme& theme)
{
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	const bool dark = theme.paper.lightness() < 128;
	// Many faint layers add up to a soft edge.
	painter.setBrush(mix(Qt::black, dark ? 0.02 : 0.0045));
	for (int i = shadow - 4; i > 0; --i)
		painter.drawRoundedRect(
		  body.adjusted(-i, 4 - i, i, 4 + i), radius + i, radius + i);
	painter.setBrush(theme.paper);
	painter.setPen(QPen(theme.border, 1));
	painter.drawRoundedRect(
	  body.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
	painter.restore();
}
void frame(QWidget& popup)
{
	new Frame(popup);
	popup.setContentsMargins(shadow, shadow, shadow, shadow);
	if (!popup.isWindow())
		return;
	popup.setAttribute(Qt::WA_TranslucentBackground);
	popup.setWindowFlag(Qt::FramelessWindowHint);
	popup.setWindowFlag(Qt::NoDropShadowWindowHint);
}

void quiet(QAbstractItemView& view)
{
	view.setItemDelegate(new Rows(&view));
	view.setVerticalScrollBar(new ScrollBar(Qt::Vertical, &view));
	view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	view.setTextElideMode(Qt::ElideRight);
	view.setAttribute(Qt::WA_MacShowFocusRect, false);
	view.viewport()->setAttribute(Qt::WA_Hover);
	view.viewport()->setAutoFillBackground(false);
}
void Rows::initStyleOption(QStyleOptionViewItem* option,
						   const QModelIndex& index) const
{
	QStyledItemDelegate::initStyleOption(option, index);
	const auto view = qobject_cast<const QAbstractItemView*>(option->widget);
	if (option->state & QStyle::State_Selected ||
		(view && view->currentIndex() == index))
		option->font.setWeight(QFont::DemiBold);
}
QColor paintRow(QPainter& painter, const QStyleOptionViewItem& option)
{
	const auto view = qobject_cast<const QAbstractItemView*>(option.widget);
	const bool selected = option.state & QStyle::State_Selected;
	const bool focus =
	  view && (view->hasFocus() || view->focusPolicy() == Qt::NoFocus);
	const bool several =
	  view && view->selectionModel() &&
	  view->selectionModel()->selectedIndexes().size() > 1;
	const auto& look = theme(*option.widget);
	QColor back = Qt::transparent;
	// Several selected rows, or the keyboard, need more than weight.
	if (selected && (focus || several))
		back = look.active;
	else if (option.state & QStyle::State_MouseOver)
		back = mix(look.ink, 0.05);
	if (back.alpha())
	{
		painter.save();
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(back);
		painter.drawRoundedRect(
		  QRectF(option.rect).adjusted(-2, 1, -4, -1), corner, corner);
		painter.restore();
	}
	return back;
}
void Rows::paint(QPainter* painter,
				 const QStyleOptionViewItem& option,
				 const QModelIndex& index) const
{
	const bool selected = option.state & QStyle::State_Selected;
	const auto& look = theme(*option.widget);
	const auto back = paintRow(*painter, option);
	auto plain = option;
	plain.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver |
					 QStyle::State_HasFocus);
	plain.rect.adjust(4, 0, -8, 0);
	// The font needs the state that the style must not see.
	if (selected)
		plain.font.setWeight(QFont::DemiBold);
	if (const auto detail = index.data(detailRole).toString();
		!detail.isEmpty())
	{
		// The name matters more, so the detail takes at most half of the row.
		const int room = qMin(option.fontMetrics.horizontalAdvance(detail) + 4,
							  plain.rect.width() / 2);
		painter->setFont(option.font);
		painter->setPen(back == look.active ? look.ink : look.muted);
		painter->drawText(
		  plain.rect.adjusted(plain.rect.width() - room, 0, 0, 0),
		  Qt::AlignVCenter | Qt::AlignRight,
		  option.fontMetrics.elidedText(detail, Qt::ElideMiddle, room));
		plain.rect.setRight(plain.rect.right() - room - 12);
	}
	QStyledItemDelegate::paint(painter, plain, index);
}
QSize Rows::sizeHint(const QStyleOptionViewItem& option,
					 const QModelIndex& index) const
{
	auto size = QStyledItemDelegate::sizeHint(option, index);
	const int line = option.fontMetrics.height();
	size.setHeight(
	  size.height() < 2 * line ? qMax(rowHeight, size.height())
							   : size.height() + rowHeight - line);
	return size;
}

void paintBranch(QPainter& painter,
				 const QTreeView& view,
				 const QRect& rect,
				 const QModelIndex& index)
{
	if (!index.model()->hasChildren(index))
		return;
	const QPointF center(rect.right() - 6.5, rect.center().y() + 0.5);
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(QPen(theme(view).muted,
						1.3,
						Qt::SolidLine,
						Qt::RoundCap,
						Qt::RoundJoin));
	const bool open = view.isExpanded(index);
	painter.drawPolyline(
	  open ? QPolygonF{ center + QPointF(-3.5, -1.5),
						center + QPointF(0, 2),
						center + QPointF(3.5, -1.5) }
		   : QPolygonF{ center + QPointF(-1.5, -3.5),
						center + QPointF(2, 0),
						center + QPointF(-1.5, 3.5) });
	painter.restore();
}
void QuietTree::drawBranches(QPainter* painter,
							 const QRect& rect,
							 const QModelIndex& index) const
{
	const auto pointer = viewport()->mapFromGlobal(QCursor::pos());
	const bool near = viewport()->rect().contains(pointer) &&
					  pointer.y() >= rect.top() && pointer.y() <= rect.bottom();
	// A closed branch hides something, so it always shows.
	if (near || !isExpanded(index))
		paintBranch(*painter, *this, rect, index);
}
bool QuietTree::viewportEvent(QEvent* event)
{
	switch (event->type())
	{
		case QEvent::HoverMove:
		case QEvent::HoverEnter:
		case QEvent::HoverLeave:
			viewport()->update();
			break;
		default:
			break;
	}
	return QTreeWidget::viewportEvent(event);
}

ScrollBar::ScrollBar(Qt::Orientation orientation, QWidget* parent)
  : QScrollBar(orientation, parent)
  , animation(this, "strength")
{
	animation.setDuration(2 * fade);
	rest.setSingleShot(true);
	rest.setInterval(900);
	setAttribute(Qt::WA_OpaquePaintEvent, false);
	connect(&rest,
			&QTimer::timeout,
			this,
			[this]
			{
				if (underMouse() || isSliderDown())
					return;
				if (!motion())
				{
					setStrength(0);
					return;
				}
				animation.setStartValue(shown);
				animation.setEndValue(0.0);
				animation.start();
			});
}
QSize ScrollBar::sizeHint() const
{
	constexpr int width = 12;
	return orientation() == Qt::Vertical ? QSize(width, 60) : QSize(60, width);
}
void ScrollBar::setStrength(double value)
{
	shown = value;
	update();
}
void ScrollBar::wake()
{
	animation.stop();
	if (shown < 1)
		setStrength(1);
	// Some people ask the system to keep scroll bars visible.
	if (QApplication::style()->styleHint(QStyle::SH_ScrollBar_Transient))
		rest.start();
}
void ScrollBar::sliderChange(SliderChange change)
{
	QScrollBar::sliderChange(change);
	wake();
}
void ScrollBar::enterEvent(QEnterEvent* event)
{
	QScrollBar::enterEvent(event);
	wake();
	update();
}
void ScrollBar::leaveEvent(QEvent* event)
{
	QScrollBar::leaveEvent(event);
	wake();
	update();
}
void ScrollBar::paintEvent(QPaintEvent*)
{
	if (maximum() <= minimum() || shown <= 0)
		return;
	QStyleOptionSlider option;
	initStyleOption(&option);
	const auto groove = style()->subControlRect(
	  QStyle::CC_ScrollBar, &option, QStyle::SC_ScrollBarGroove, this);
	const bool upright = orientation() == Qt::Vertical;
	const double length = upright ? groove.height() : groove.width();
	const double range = double(maximum()) - minimum();
	const double size = qMax(28.0, length * pageStep() / (range + pageStep()));
	const double at = (length - size) * (sliderPosition() - minimum()) / range;
	const double thick = underMouse() || isSliderDown() ? 7 : 5;
	const QRectF handle =
	  upright ? QRectF(width() - thick - 3, groove.top() + at, thick, size)
			  : QRectF(groove.left() + at, height() - thick - 3, size, thick);
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(mix(theme(*this).ink,
						 shown * (isSliderDown() ? 0.45 : 0.24)));
	painter.drawRoundedRect(handle, thick / 2, thick / 2);
}

Reveal::Reveal(QWidget& host, QWidget& target, Zone place)
  : QObject(&target)
  , area(&host)
  , controls(&target)
  , zone(std::move(place))
  , effect(new QGraphicsOpacityEffect(&target))
  , animation(effect, "opacity")
{
	animation.setDuration(fade);
	effect->setOpacity(0);
	target.setGraphicsEffect(effect);
	qApp->installEventFilter(this);
	connect(qApp,
			&QApplication::focusChanged,
			this,
			[this](QWidget*, QWidget* now)
			{
				if (controls && now && controls->isAncestorOf(now))
					show(true);
				else
					update(QCursor::pos());
			});
}
void Reveal::show(bool next)
{
	if (wanted == next || !effect)
		return;
	wanted = next;
	animation.stop();
	if (motion())
	{
		animation.setStartValue(effect->opacity());
		animation.setEndValue(wanted ? 1.0 : 0.0);
		animation.start();
	}
	else
		effect->setOpacity(wanted ? 1 : 0);
	emit toggled(wanted);
}
void Reveal::update(QPoint pointer)
{
	if (!area || !controls)
		return;
	const auto focus = QApplication::focusWidget();
	const auto place = zone ? zone() : area->rect();
	show(area->isVisible() && area->window()->isActiveWindow() &&
		 (place.contains(area->mapFromGlobal(pointer)) ||
		  (focus && controls->isAncestorOf(focus))));
}
bool Reveal::eventFilter(QObject* target, QEvent* event)
{
	switch (event->type())
	{
		case QEvent::MouseMove:
		case QEvent::HoverMove:
			if (const auto widget = qobject_cast<QWidget*>(target);
				widget && area && widget->window() == area->window())
				update(static_cast<QSinglePointEvent*>(event)
						 ->globalPosition()
						 .toPoint());
			break;
		case QEvent::Enter:
		case QEvent::Leave:
			if (target == area || (area && target == area->window()))
				update(QCursor::pos());
			break;
		default:
			break;
	}
	return false;
}

#ifndef Q_OS_MACOS
bool motion()
{
	return QApplication::style()->styleHint(
			 QStyle::SH_Widget_Animation_Duration) > 0;
}
void matchTitleBar(QWidget&, const Theme&) {}
#endif
} // namespace chrome
