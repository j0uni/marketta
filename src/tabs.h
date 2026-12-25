#pragma once
#include <QListWidget>
#include <QTabBar>
#include <QTabWidget>
#include <functional>

// Flat tabs. Only the current tab and the one under the pointer show a cross.
// The name of a tab is in italics when its data is true.
class TabBar final : public QTabBar
{
	Q_OBJECT
  public:
	explicit TabBar(QWidget* parent);

  protected:
	void tabInserted(int index) override;
	bool event(QEvent* event) override;
	[[nodiscard]] QSize minimumTabSizeHint(int index) const override;
	void initStyleOption(QStyleOptionTab* option, int index) const override;
	void paintEvent(QPaintEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;

  private:
	bool painting = false;
};
class Tabs final : public QTabWidget
{
	Q_OBJECT
  public:
	explicit Tabs(QWidget* parent);
};

// The open notes above the folder tree. Dragging one moves its tab.
class OpenedFiles final : public QWidget
{
	Q_OBJECT
  public:
	struct Entry
	{
		QString name, path;
		bool preview = false;
		bool operator==(const Entry&) const = default;
	};
	explicit OpenedFiles(QWidget* parent);
	void show(const QList<Entry>& next, int current, const QIcon& icon);

  signals:
	void chosen(int index);
	void kept(int index);
	void moved(int from, int to);
	void menuWanted(int index, QPoint place);

  private:
	QList<Entry> entries;
	QListWidget* list = nullptr;
};
