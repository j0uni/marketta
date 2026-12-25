#pragma once
#include "model.h"
#include <QWidget>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QToolButton>
#include <functional>

class Editor;

// A small panel over the text. It is a part of the editor and not a window, so
// it never takes the keyboard by itself.
class Popup : public QWidget
{
	Q_OBJECT
  public:
	explicit Popup(Editor& owner);
	// Shows the panel above or below a place in the editor without covering
	// it. Returns whether there was room.
	bool showBeside(QRect place, bool preferAbove, bool centered);

	// Its place in the editor without the shadow around it.
	[[nodiscard]] QRect body() const;

  protected:
	void mousePressEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	[[nodiscard]] Editor& editor() const { return *page; }

  private:
	QPointer<Editor> page;
};

// Completions for what is typed at the cursor.
class Suggestions final : public Popup
{
	Q_OBJECT
  public:
	struct Choice
	{
		QString label, detail;
		std::function<void()> run;
	};
	explicit Suggestions(Editor& owner);
	void setChoices(QList<Choice> entries);
	void step(int rows);
	void choose();
	[[nodiscard]] const QList<Choice>& choices() const { return items; }

  private:
	QList<Choice> items;
	QPointer<QListWidget> list;
};

class FormatBar final : public Popup
{
	Q_OBJECT
  public:
	explicit FormatBar(Editor& owner);
	// Buttons only, without the colors.
	void reset();
  signals:
	void applied();

  private:
	void openColors(const QString& property);
	QPointer<QWidget> colors;
	QString property;
};

// Shows where a link leads, or what a footnote says.
class HoverCard final : public Popup
{
	Q_OBJECT
  public:
	struct Content
	{
		QString text;
		std::function<void()> open;
		QString openLabel;
		std::function<void(const QString&)> edit;
		std::function<void()> remove;
	};
	explicit HoverCard(Editor& owner);
	void setContent(Content next);
	[[nodiscard]] bool editing() const;
  signals:
	void left();
	void finished();

  protected:
	void leaveEvent(QEvent* event) override;
	bool eventFilter(QObject* target, QEvent* event) override;

  private:
	Content content;
	QPointer<QLabel> label;
	QPointer<QLineEdit> address;
	QPointer<QToolButton> openButton, editButton, removeButton;
};

// A grip that opens a menu when clicked and moves something when dragged.
class Grip final : public QWidget
{
	Q_OBJECT
  public:
	enum Shape
	{
		Block,
		Row,
		Column
	};
	Grip(Editor& owner, Shape shape);
	[[nodiscard]] bool dragging() const { return moving; }
	void cancel();
  signals:
	void clicked(QPoint global);
	// Positions in the viewport.
	void dragged(QPoint position);
	void dropped(QPoint position);

  protected:
	void paintEvent(QPaintEvent* event) override;
	void enterEvent(QEnterEvent* event) override;
	void leaveEvent(QEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;

  private:
	QPointer<Editor> page;
	Shape shape;
	std::optional<QPoint> pressed;
	bool moving = false;
};
