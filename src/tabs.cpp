// Tabs: their looks, their menu, notes opened for a quick look, and the
// Window menu.
#include "tabs.h"
#include "chrome.h"
#include "fileui.h"
#include "preferences.h"
#include "reveal.h"
#include "window.h"
#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QScopedValueRollback>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QVBoxLayout>
#include <QWindow>
#include <utility>

namespace
{
class Cross final : public QAbstractButton
{
  public:
	explicit Cross(QTabBar& bar)
	  : QAbstractButton(&bar)
	  , tabs(bar)
	{
		setFixedSize(18, 18);
		setFocusPolicy(Qt::NoFocus);
		setAttribute(Qt::WA_Hover);
		setAccessibleName(tr("Close tab"));
		setToolTip(tr("Close tab"));
	}

  protected:
	void paintEvent(QPaintEvent*) override
	{
		const int here = tabs.tabAt(geometry().center());
		const auto pointer = tabs.mapFromGlobal(QCursor::pos());
		if (here != tabs.currentIndex() && !tabs.tabRect(here).contains(pointer))
			return;
		const auto& look = chrome::theme(*this);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (underMouse())
		{
			painter.setPen(Qt::NoPen);
			painter.setBrush(look.active);
			painter.drawRoundedRect(rect(), 5, 5);
		}
		painter.setPen(QPen(underMouse() ? look.ink : look.muted,
							1.2,
							Qt::SolidLine,
							Qt::RoundCap));
		painter.drawLine(QPointF(6, 6), QPointF(12, 12));
		painter.drawLine(QPointF(6, 12), QPointF(12, 6));
	}

  private:
	QTabBar& tabs;
};
} // namespace

TabBar::TabBar(QWidget* parent)
  : QTabBar(parent)
{
	setContextMenuPolicy(Qt::CustomContextMenu);
	setMouseTracking(true);
	setAttribute(Qt::WA_Hover);
}
void TabBar::tabInserted(int index)
{
	QTabBar::tabInserted(index);
	if (!tabsClosable())
		return;
	for (const auto side : { LeftSide, RightSide })
		if (const auto old = tabButton(index, side))
		{
			setTabButton(index, side, nullptr);
			old->deleteLater();
		}
	auto cross = new Cross(*this);
	connect(cross,
			&QAbstractButton::clicked,
			this,
			[this, cross]
			{ emit tabCloseRequested(tabAt(cross->geometry().center())); });
	setTabButton(index, RightSide, cross);
}
bool TabBar::event(QEvent* event)
{
	if (event->type() == QEvent::HoverMove ||
		event->type() == QEvent::HoverLeave)
		for (int i = 0; i < count(); ++i)
			if (const auto cross = tabButton(i, RightSide))
				cross->update();
	return QTabBar::event(event);
}
QSize TabBar::minimumTabSizeHint(int index) const
{
	// Shorter names would say nothing. The bar scrolls instead.
	constexpr int readable = 150;
	const auto size = tabSizeHint(index);
	return { qMin(size.width(), readable), size.height() };
}
void TabBar::initStyleOption(QStyleOptionTab* option, int index) const
{
	QTabBar::initStyleOption(option, index);
	if (painting && tabData(index).toBool())
		option->text.clear();
}
void TabBar::paintEvent(QPaintEvent* event)
{
	{
		const QScopedValueRollback guard(painting, true);
		QTabBar::paintEvent(event);
	}
	QStylePainter painter(this);
	auto face = font();
	face.setItalic(true);
	painter.setFont(face);
	const auto pointer = mapFromGlobal(QCursor::pos());
	for (int i = 0; i < count(); ++i)
	{
		if (!tabData(i).toBool() || !isTabVisible(i))
			continue;
		QStyleOptionTab option;
		initStyleOption(&option, i);
		const auto place =
		  style()->subElementRect(QStyle::SE_TabBarTabText, &option, this);
		const auto& look = chrome::theme(*this);
		painter.setPen(i == currentIndex() || i == tabAt(pointer) ? look.ink
																  : look.muted);
		painter.drawText(place,
						 Qt::AlignCenter | Qt::TextShowMnemonic |
						   Qt::TextSingleLine,
						 option.text);
	}
}
void TabBar::mouseReleaseEvent(QMouseEvent* event)
{
	const int index = tabAt(event->position().toPoint());
	QTabBar::mouseReleaseEvent(event);
	if (event->button() == Qt::MiddleButton && index >= 0)
		emit tabCloseRequested(index);
}
Tabs::Tabs(QWidget* parent)
  : QTabWidget(parent)
{
	setTabBar(new TabBar(this));
	setDocumentMode(true);
	tabBar()->setDrawBase(false);
	tabBar()->setElideMode(Qt::ElideMiddle);
	tabBar()->setExpanding(false);
	// Otherwise macOS offers no way to the tabs that do not fit.
	tabBar()->setUsesScrollButtons(true);
}

OpenedFiles::OpenedFiles(QWidget* parent)
  : QWidget(parent)
{
	setObjectName("openedFiles");
	auto layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	list = new QListWidget(this);
	list->setFrameShape(QFrame::NoFrame);
	list->setAccessibleName(tr("Opened files"));
	list->setDragDropMode(QAbstractItemView::InternalMove);
	chrome::quiet(*list);
	list->setContextMenuPolicy(Qt::CustomContextMenu);
	layout->addWidget(list);
	// The title of the sidebar is for this list. The folders come next.
	//: Title of the sidebar, in capitals where the language has them
	auto title = new QLabel(tr("FOLDERS"), this);
	title->setObjectName("sectionTitle");
	title->setAlignment(Qt::AlignCenter);
	title->setFixedHeight(32);
	layout->addWidget(title);
	connect(list,
			&QListWidget::itemClicked,
			this,
			[this](QListWidgetItem* item) { emit chosen(list->row(item)); });
	connect(list,
			&QListWidget::itemDoubleClicked,
			this,
			[this](QListWidgetItem* item) { emit kept(list->row(item)); });
	connect(list,
			&QWidget::customContextMenuRequested,
			this,
			[this](QPoint at)
			{
				if (const auto item = list->itemAt(at))
					emit menuWanted(list->row(item),
									list->viewport()->mapToGlobal(at));
			});
	connect(list->model(),
			&QAbstractItemModel::rowsMoved,
			this,
			[this](const QModelIndex&, int from, int, const QModelIndex&, int to)
			{
				const int target = to > from ? to - 1 : to;
				entries.move(from, target);
				emit moved(from, target);
			});
}
void OpenedFiles::show(const QList<Entry>& next, int current, const QIcon& icon)
{
	// Building the list again would end a drag or a double click.
	if (next != entries)
	{
		entries = next;
		while (list->count() > entries.size())
			delete list->takeItem(list->count() - 1);
		while (list->count() < entries.size())
			new QListWidgetItem(list);
		for (int i = 0; i < entries.size(); ++i)
		{
			const auto item = list->item(i);
			const auto& entry = entries.at(i);
			item->setText(entry.name);
			item->setToolTip(QDir::toNativeSeparators(entry.path));
			item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
						   Qt::ItemIsDragEnabled);
			auto face = list->font();
			face.setItalic(entry.preview);
			item->setFont(face);
		}
		const int rows = int(qBound(qsizetype(1), entries.size(), qsizetype(6)));
		list->setFixedHeight(rows * chrome::rowHeight + 8);
	}
	for (int i = 0; i < list->count(); ++i)
		list->item(i)->setIcon(icon);
	list->setCurrentRow(current);
}

void Window::prepareTabs()
{
	const auto strip = tabs->tabBar();
	connect(strip,
			&QTabBar::tabBarDoubleClicked,
			this,
			[this](int index)
			{
				if (index >= 0)
					keepTab(*static_cast<Editor*>(tabs->widget(index)));
			});
	connect(strip,
			&QWidget::customContextMenuRequested,
			this,
			[this](QPoint at)
			{
				if (const int index = tabs->tabBar()->tabAt(at); index >= 0)
					popupTabMenu(index, tabs->tabBar()->mapToGlobal(at));
			});
	connect(strip, &QTabBar::tabMoved, this, &Window::decorateTabs);
	connect(strip, &QTabBar::tabMoved, sessionTimer, qOverload<>(&QTimer::start));
}
void Window::popupTabMenu(int index, QPoint at)
{
	const auto menu = tabMenu(index);
	connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
	menu->popup(at);
}
QMenu* Window::tabMenu(int index)
{
	auto menu = new QMenu(this);
	menu->setObjectName("tabMenu");
	const auto page = QPointer(static_cast<Editor*>(tabs->widget(index)));
	const auto add =
	  [&](const Label& label, const EditAction& run, bool enabled = true)
	{
		action(menu,
			   label,
			   {},
			   [page, run](Window&)
			   {
				   if (page)
					   run(*page);
			   })
		  ->setEnabled(enabled);
	};
	const bool stored = !page->path.isEmpty();
	add(QT_TR_NOOP("Close"),
		[this](Editor& e) { closeTab(tabs->indexOf(&e)); });
	add(
	  QT_TR_NOOP("Close Others"),
	  [this](Editor& e) { closeOthers(e); },
	  tabs->count() > 1);
	add(QT_TR_NOOP("Close Saved"), [this](Editor&) { closeSaved(); });
	add(QT_TR_NOOP("Close All"), [this](Editor&) { closePages(pages()); });
	menu->addSeparator();
	add(QT_TR_NOOP("Rename…"), [this](Editor& e) { renameNote(e); });
	add(
	  QT_TR_NOOP("Copy Path"),
	  [](Editor& e)
	  { QApplication::clipboard()->setText(QDir::toNativeSeparators(e.path)); },
	  stored);
	add(
	  QT_TR_NOOP("Show in File Manager"),
	  [](Editor& e) { revealInFileManager(e.path); },
	  stored);
	add(
	  QT_TR_NOOP("Show in Sidebar"),
	  [this](Editor& e) { showInSidebar(e.path); },
	  stored);
	return menu;
}
void Window::keepTab(Editor& page)
{
	if (std::exchange(page.preview, false))
		decorateTabs();
}
void Window::decorateTabs()
{
	QList<OpenedFiles::Entry> entries;
	for (int i = 0; i < tabs->count(); ++i)
	{
		const auto page = static_cast<Editor*>(tabs->widget(i));
		if (tabs->tabBar()->tabData(i).toBool() != page->preview)
		{
			tabs->tabBar()->setTabData(i, page->preview);
			tabs->tabBar()->update();
		}
		entries.append(
		  { page->title() + (page->document()->isModified() ? " •" : ""),
			page->path,
			page->preview });
	}
	if (openedFiles)
		openedFiles->show(
		  entries, tabs->currentIndex(), symbol(Icon::Page, theme().muted));
}
void Window::openPreview(const QString& path)
{
	const auto name = absoluteName(path);
	for (const auto page : pages())
		if (page->path == name)
		{
			tabs->setCurrentWidget(page);
			page->setFocus();
			return;
		}
	if (!preferences().previewTabs || QFileInfo(path).isDir())
	{
		openPath(path);
		return;
	}
	QPointer<Editor> old;
	for (const auto page : pages())
		if (page->preview)
			old = page;
	openPath(path);
	auto& fresh = editor();
	// Nothing changes when the file could not be opened.
	if (fresh.path != name)
		return;
	fresh.preview = true;
	if (old && tabs->indexOf(old) >= 0)
	{
		tabs->tabBar()->moveTab(tabs->indexOf(&fresh), tabs->indexOf(old));
		dropTab(*old);
	}
	syncTitle();
}
void Window::openFromList(const QListWidgetItem& item)
{
	const auto tab = item.data(Qt::UserRole + 1);
	const auto path = item.data(Qt::UserRole).toString();
	if (tab.isValid())
		tabs->setCurrentIndex(tab.toInt());
	else if (pane == Pane::Files)
		openPreview(path);
	else
		openPath(path);
}
void Window::dropTab(Editor& page)
{
	const int index = tabs->indexOf(&page);
	if (index < 0)
		return;
	forgetDraft(page);
	tabs->removeTab(index);
	page.deleteLater();
}
void Window::closeOthers(Editor& page)
{
	auto others = pages();
	others.removeAll(&page);
	closePages(others);
}
void Window::closeSaved()
{
	auto saved = pages();
	saved.removeIf([](const Editor* page)
				   { return page->document()->isModified(); });
	closePages(saved);
}
void Window::closePages(const QList<Editor*>& wanted)
{
	QList<QPointer<Editor>> leaving;
	for (const auto page : wanted)
		leaving.append(page);
	// Ask about every note first. Cancel keeps all of them.
	for (const auto& page : std::as_const(leaving))
		if (page && page->document()->isModified())
		{
			tabs->setCurrentWidget(page);
			if (!allowClose(*page))
				return;
		}
	if (leaving.size() >= tabs->count())
	{
		const auto& last = editor();
		if (tabs->count() == 1 && last.path.isEmpty() &&
			last.document()->isEmpty())
			return;
		newDocument();
	}
	for (const auto& page : std::as_const(leaving))
		if (page && page != &editor())
			dropTab(*page);
	for (const auto& page : std::as_const(leaving))
		if (page && tabs->count() > 1)
			dropTab(*page);
	syncTitle();
	refreshFiles();
	sessionTimer->start();
}
void Window::stepTab(int step)
{
	const int count = tabs->count();
	tabs->setCurrentIndex((tabs->currentIndex() + step + count) % count);
}
void Window::moveTab(int step)
{
	const int from = tabs->currentIndex(), to = from + step;
	if (to >= 0 && to < tabs->count())
		tabs->tabBar()->moveTab(from, to);
}
void Window::applyTabBar()
{
	const bool wanted = preferences().showTabBar;
	// One note needs no tab.
	tabs->setTabBarAutoHide(wanted);
	if (!wanted)
		tabs->tabBar()->hide();
}
void Window::buildWindowMenu()
{
#ifdef Q_OS_MACOS
	const QString step = "Meta+", jump = "Meta+";
#else
	const QString step = "Ctrl+", jump = "Alt+";
#endif
	auto menu = submenu(menuBar(), QT_TR_NOOP("&Window"));
	action(menu,
		   QT_TR_NOOP("Minimize"),
		   "Ctrl+M",
		   [](Window& w) { w.showMinimized(); });
	action(menu,
		   //: Menu command: makes the window as large as the screen
		   QT_TR_NOOP("Zoom"),
		   {},
		   [](Window& w)
		   {
			   if (w.isMaximized())
				   w.showNormal();
			   else
				   w.showMaximized();
		   });
	auto top = action(menu, QT_TR_NOOP("Always on Top"), {}, [](Window&) {});
	top->setCheckable(true);
	connect(top,
			&QAction::toggled,
			this,
			[this](bool wanted)
			{
				// Changing the flags of the widget would hide the window.
				overrideWindowFlags(
				  windowFlags().setFlag(Qt::WindowStaysOnTopHint, wanted));
				if (windowHandle())
					windowHandle()->setFlag(Qt::WindowStaysOnTopHint, wanted);
			});
	action(menu,
		   QT_TR_NOOP("Bring All to Front"),
		   {},
		   [](Window& w)
		   {
			   auto& first = w.root();
			   auto all = first.findChildren<Window*>();
			   all.append(&first);
			   for (const auto window : std::as_const(all))
				   if (window != &w && window->isVisible() &&
					   !window->isMinimized())
					   window->raise();
			   w.raise();
			   w.activateWindow();
		   });
	menu->addSeparator();
	action(menu,
		   QT_TR_NOOP("Next Tab"),
		   step + "Tab",
		   [](Window& w) { w.stepTab(1); });
	action(menu,
		   QT_TR_NOOP("Previous Tab"),
		   step + "Shift+Tab",
		   [](Window& w) { w.stepTab(-1); });
	action(
	  menu, QT_TR_NOOP("Move Tab Left"), {}, [](Window& w) { w.moveTab(-1); });
	action(
	  menu, QT_TR_NOOP("Move Tab Right"), {}, [](Window& w) { w.moveTab(1); });
	auto places = submenu(menu, QT_TR_NOOP("Switch to Tab"));
	for (int i = 1; i <= 10; ++i)
		action(places,
			   Label(QT_TR_NOOP("Tab %1")).arg(QString::number(i)),
			   jump + QString::number(i % 10),
			   [i](Window& w)
			   {
				   if (i <= w.tabs->count())
					   w.tabs->setCurrentIndex(i - 1);
			   });
	menu->addSeparator();
	action(menu,
		   QT_TR_NOOP("Keep Tab Open"),
		   {},
		   [](Window& w) { w.keepTab(w.editor()); });
	action(menu,
		   QT_TR_NOOP("Close Other Tabs"),
		   {},
		   [](Window& w) { w.closeOthers(w.editor()); });
	action(menu, QT_TR_NOOP("Close Saved Tabs"), {}, &Window::closeSaved);
	action(menu,
		   QT_TR_NOOP("Close All Tabs"),
		   {},
		   [](Window& w) { w.closePages(w.pages()); });
}
