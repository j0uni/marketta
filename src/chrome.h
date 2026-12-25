#pragma once
#include "model.h"
#include <QGraphicsOpacityEffect>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeWidget>
#include <functional>

class QAbstractItemView;
class QLineEdit;

// The shared look of windows, popups and dialogs.
namespace chrome
{
// Makes a dialog wide enough for the labels of its forms and for its tabs,
// whose length depends on the language, but not narrower than this.
void fitTexts(QWidget& dialog, int least);
// Shows a unit with a number. The text has %1 for the number.
template<typename Spin>
void setUnit(Spin& spin, const QString& text)
{
	const auto at = text.indexOf("%1");
	spin.setPrefix(text.first(qMax(qsizetype(0), at)));
	spin.setSuffix(text.sliced(at < 0 ? 0 : at + 2));
}
constexpr int gap = 8;	   // Between controls. Other spaces are multiples of 4.
constexpr int rowHeight = 30; // Lists, trees and menus
constexpr int corner = 6;  // Buttons, fields and rows
constexpr int radius = 10; // Popups and cards
constexpr int shadow = 18; // Room around a framed popup
constexpr int fade = 120;  // Milliseconds

// The theme of the window that a widget belongs to. The window tells it here.
const Theme& theme(const QWidget& widget);
void setTheme(QWidget& window, const Theme& theme);

// Fills in the colors of a style sheet: $paper, $sidebar, $ink, $muted,
// $border, $rule, $active, $accent and $error.
QString colored(QString rules, const Theme& theme);
// Style sheets. sheet() has all of them, for a window and its dialogs.
QString sheet(const Theme& theme);
QString buttons(const Theme& theme);
QString fields(const Theme& theme);
QString lists(const Theme& theme);
QString menus(const Theme& theme);

// Paints a rounded frame with a hairline border and a soft shadow behind the
// contents of a widget, and keeps the contents inside it. Call before show().
void frame(QWidget& popup);
void paintFrame(QPainter& painter, const QRectF& body, const Theme& theme);
// The native style would let boxes with a style sheet overlap in a layout.
// Dialogs do this for their own controls.
void alignBox(QWidget& control);
// A button that empties the field, in the colors of the other icons.
void clearable(QLineEdit& field);
// Text rows that mark the current one by weight, without a selection box. A list
// that cannot take the focus belongs to a field and always shows its choice.
void quiet(QAbstractItemView& view);
void paintBranch(QPainter& painter,
				 const QTreeView& view,
				 const QRect& rect,
				 const QModelIndex& index);
// False when the user asked the system for less motion.
bool motion();
// Gives a native title bar the light or dark look of the page.
void matchTitleBar(QWidget& window, const Theme& theme);

// Muted text at the right end of a row, such as a shortcut or a path.
constexpr int detailRole = Qt::UserRole + 100;

// The background of a row under the pointer or with the keyboard focus.
QColor paintRow(QPainter& painter, const QStyleOptionViewItem& option);

class Rows : public QStyledItemDelegate
{
	Q_OBJECT
  public:
	using QStyledItemDelegate::QStyledItemDelegate;
	void paint(QPainter* painter,
			   const QStyleOptionViewItem& option,
			   const QModelIndex& index) const override;
	QSize sizeHint(const QStyleOptionViewItem& option,
				   const QModelIndex& index) const override;

  protected:
	void initStyleOption(QStyleOptionViewItem* option,
						 const QModelIndex& index) const override;
};

// An outline: chevrons show only under the pointer.
class QuietTree final : public QTreeWidget
{
	Q_OBJECT
  public:
	using QTreeWidget::QTreeWidget;

  protected:
	void drawBranches(QPainter* painter,
					  const QRect& rect,
					  const QModelIndex& index) const override;
	bool viewportEvent(QEvent* event) override;
};

// Thin, and gone a moment after scrolling, unless the system always shows them.
class ScrollBar final : public QScrollBar
{
	Q_OBJECT
	Q_PROPERTY(double strength READ strength WRITE setStrength)
  public:
	explicit ScrollBar(Qt::Orientation orientation, QWidget* parent = nullptr);
	[[nodiscard]] QSize sizeHint() const override;
	[[nodiscard]] double strength() const { return shown; }
	void setStrength(double value);

  protected:
	void paintEvent(QPaintEvent* event) override;
	void enterEvent(QEnterEvent* event) override;
	void leaveEvent(QEvent* event) override;
	void sliderChange(SliderChange change) override;

  private:
	void wake();
	double shown = 0;
	QPropertyAnimation animation;
	QTimer rest;
};

// Fades controls in while the pointer is in a zone or the focus is in them.
// They stay in place, so assistive technology always finds them.
class Reveal final : public QObject
{
	Q_OBJECT
  public:
	using Zone = std::function<QRect()>; // In coordinates of the area
	Reveal(QWidget& area, QWidget& controls, Zone zone = {});
	void show(bool wanted);
	[[nodiscard]] bool visible() const { return wanted; }
  signals:
	void toggled(bool visible);

  protected:
	bool eventFilter(QObject* target, QEvent* event) override;

  private:
	void update(QPoint pointer);
	QPointer<QWidget> area, controls;
	Zone zone;
	QPointer<QGraphicsOpacityEffect> effect;
	QPropertyAnimation animation;
	bool wanted = false;
};
} // namespace chrome
