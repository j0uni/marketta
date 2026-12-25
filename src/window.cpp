#include "window.h"
#include "preferencewindow.h"
#include "preferences.h"
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyleHints>
#include <QTabBar>
#include <QToolTip>
#include <QUrl>
#include <algorithm>
#include <limits>
#include <QWindow>

namespace
{
QHBoxLayout* row(QWidget* host, int margin = 0, int gap = 0)
{
	auto layout = new QHBoxLayout(host);
	layout->setContentsMargins(margin, 0, margin, 0);
	layout->setSpacing(gap);
	return layout;
}
QVBoxLayout* column(QWidget* host)
{
	auto layout = new QVBoxLayout(host);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	return layout;
}
enum CountUnit
{
	Words,
	Characters,
	Lines,
	Minutes
};

int displayCount(const Counts& stats, int unit, int speed)
{
	switch (unit)
	{
		case Characters:
			return stats.characters;
		case Lines:
			return stats.lines;
		case Minutes:
			return stats.minutes(speed);
		default:
			return stats.words;
	}
}
Label countLabel(int value, int unit)
{
	const auto shown = unit == Words ? tr("%n word(s)", nullptr, value)
					   : unit == Characters
						 ? tr("%n character(s)", nullptr, value)
					   : unit == Lines ? tr("%n line(s)", nullptr, value)
									   : tr("%n minute(s)", nullptr, value);
	return Label::name(shown);
}
} // namespace

Window::Window(bool testMode,
			   std::optional<std::reference_wrapper<Window>> owner)
  : QMainWindow(owner ? &owner->get() : nullptr, Qt::Window)
  , isolated(testMode)
{
	setMinimumSize(520, 360);
#if defined(Q_OS_MACOS) && QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	// The sidebar and the page reach under the native title bar. They keep their
	// contents below it, see clearTitleBar().
	setWindowFlag(Qt::ExpandedClientAreaHint);
	setWindowFlag(Qt::NoTitleBarBackgroundHint);
#endif
	if (!isolated)
	{
		const QSettings settings;
		recent = settings.value("recent").toStringList().mid(0, 15);
		themeIndex = initialTheme();
		exportOptions() = ExportOptions::load();
		panelWanted = settings.value("sidebar", false).toBool();
		pane = settings.value("sidebarTab").toString() == "outline"
				 ? Pane::Outline
				 : Pane::Files;
		panelWidth =
		  qBound(160, settings.value("sidebarWidth", 270).toInt(), 1100);
		zoomFactor = restoredZoom(settings.value("zoomFactor").toDouble(),
								  settings.value("zoom", 6).toInt());
		countUnit = settings.value("wordCountDelimiter").toInt();
		if (countUnit < Words || countUnit > Minutes)
			countUnit = Words;
		centered = settings.value("typewriter", false).toBool();
		Editor::exportStyle = settings.value("exportStyle").toString();
		focused = settings.value("focus", false).toBool();
	}
	refresh = new QTimer(this);
	refresh->setSingleShot(true);
	connect(refresh, &QTimer::timeout, this, &Window::updateInfo);
	canvas = new QWidget(this);
	canvas->setObjectName("canvas");
	setCentralWidget(canvas);
	auto layout = column(canvas);
	splitter = new QSplitter(Qt::Horizontal, canvas);
	layout->addWidget(splitter, 1);
	panel = new QWidget(splitter);
	panel->setObjectName("side");
	panel->setMinimumWidth(160);
	content = new QWidget(splitter);
	content->setObjectName("page");
	content->setMinimumWidth(220);
	splitter->setHandleWidth(1);
	splitter->setStretchFactor(0, 0);
	splitter->setStretchFactor(1, 1);
	splitter->setCollapsible(1, false);
	connect(splitter,
			&QSplitter::splitterMoved,
			this,
			[w = QPointer(this)](int x, int handle)
			{
				if (w)
					w->columnMoved(x, handle);
			});
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	for (const auto filled :
		 std::initializer_list<QWidget*>{ this, canvas, splitter, panel, content })
		filled->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
#endif
	auto body = column(content);
	findBar = new QWidget(content);
	body->addWidget(findBar, 0, Qt::AlignHCenter);
	notice = new QWidget(content);
	body->addWidget(notice);
	tabs = new Tabs(content);
	tabs->setTabBarAutoHide(true);
	tabs->setTabsClosable(true);
	tabs->setMovable(true);
	body->addWidget(tabs, 1);
	// Keeps a word count that always shows from covering the text.
	cornerRoom = new QWidget(content);
	cornerRoom->setFixedHeight(32);
	body->addWidget(cornerRoom);
	// Restarting this timer on every key would leave long bursts of typing
	// without a copy.
	rescue = new QTimer(this);
	rescue->setSingleShot(true);
	rescue->setInterval(1000);
	connect(rescue, &QTimer::timeout, this, &Window::rescueNow);
	sessionTimer = new QTimer(this);
	sessionTimer->setSingleShot(true);
	sessionTimer->setInterval(2000);
	connect(sessionTimer, &QTimer::timeout, this, &Window::saveSession);
	if (owner)
		recovery = owner->get().recovery;
	prepareTabs();
	buildMenus();
	loadShortcuts();
	buildChrome();
	buildPanel();
	buildOutline();
	buildFind();
	buildNotice();
	connect(tabs, &QTabWidget::tabCloseRequested, this, &Window::closeTab);
	connect(tabs, &QTabWidget::currentChanged, this, &Window::syncView);
	auto escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
	connect(escape, &QShortcut::activated, this, &Window::hideFind);
	followPreferences();
	const bool demo = isolated && !owner;
	resize(demo ? QSize(1160, 820) : QSize(640, 600));
	if (owner)
		panelWanted = false;
	else if (!isolated)
		restoreGeometry(QSettings().value("geometry").toByteArray());
	if (width() <= 1000 && panelWidth == 270)
		panelWidth = 240;
	if (demo)
		showExample();
	else
		newDocument();
	const auto showSide = panelWanted;
	selectPane(pane);
	setPanel(showSide);
	updateCountVisibility();
	setTheme(themeIndex);
	outlineWanted = !isolated && !owner &&
					QSettings().value("outlineColumn", false).toBool();
	applyFilePreferences(preferences());
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			&Window::applyFilePreferences);
	editor().setFocus();
}
Window::~Window()
{
	// It watches events, and must not see those of a window half gone.
	delete cornerTools;
}
Editor& Window::editor() const
{
	Q_ASSERT(tabs->currentWidget());
	return *static_cast<Editor*>(tabs->currentWidget());
}
QToolButton* Window::tool(QWidget* owner,
						  Icon shape,
						  const QString& hint,
						  const Operation& fn)
{
	auto b = new QToolButton(owner);
	b->setAutoRaise(true);
	b->setFocusPolicy(Qt::NoFocus);
	b->setFixedSize(28, 28);
	b->setIconSize(QSize(17, 17));
	b->setToolTip(hint);
	b->setAccessibleName(hint);
	icons.append({ b, shape });
	connect(b,
			&QToolButton::clicked,
			this,
			[w = QPointer(this), fn]
			{
				if (w && fn)
					fn(*w);
			});
	return b;
}
void Window::buildChrome()
{
	// Everything here is in the menus too. These controls show only while the
	// pointer is near the bottom corner of the page.
	corner = new QWidget(content);
	corner->setObjectName("corner");
	auto layout = row(corner, 4, 2);
	words = new QToolButton(corner);
	words->setObjectName("words");
	words->setToolTip(tr("Document statistics"));
	words->setFocusPolicy(Qt::NoFocus);
	words->setFixedHeight(28);
	connect(words, &QToolButton::clicked, this, &Window::wordDetails);
	auto extras = new QWidget(corner);
	auto tools = row(extras, 0, 2);
	tools->addWidget(tool(extras,
						  Icon::Side,
						  tr("Toggle sidebar"),
						  [](Window& w) { w.togglePanel(); }));
	source = tool(extras,
				  Icon::Source,
				  tr("Source code mode"),
				  [](Window& w) { w.setSource(!w.editor().raw); });
	source->setCheckable(true);
	tools->addWidget(source);
	auto menu = tool(extras, Icon::More, tr("Document menu"), {});
	menu->setMenu(more);
	menu->setPopupMode(QToolButton::InstantPopup);
	tools->addWidget(menu);
	layout->addWidget(extras);
	layout->addWidget(words);
	cornerTools = new chrome::Reveal(
	  *content,
	  *extras,
	  [this]
	  {
		  return QRect(content->width() - 280,
					   content->height() - 64,
					   280,
					   64);
	  });
	connect(cornerTools,
			&chrome::Reveal::toggled,
			this,
			&Window::updateCountVisibility);
	content->installEventFilter(this);
}
void Window::placeCorner()
{
	if (!corner)
		return;
	corner->adjustSize();
	corner->move(content->width() - corner->width() - 14,
				 content->height() - corner->height() - 4);
	corner->raise();
}
void Window::buildPanel()
{
	auto layout = column(panel);
	paneTitle = new QLabel(panel);
	paneTitle->setObjectName("paneTitle");
	paneTitle->setAlignment(Qt::AlignCenter);
	paneTitle->setFixedHeight(32);
	layout->addWidget(paneTitle);
	filter = new QLineEdit(panel);
	chrome::clearable(*filter);
	filter->setPlaceholderText(tr("Search file names"));
	filter->setObjectName("filter");
	layout->addWidget(filter);
	connect(filter, &QLineEdit::textChanged, this, &Window::refreshFiles);
	connect(filter,
			&QLineEdit::returnPressed,
			this,
			[w = QPointer(this)]
			{
				if (!w || w->list->count() == 0)
					return;
				auto item = w->list->currentItem();
				if (!item)
					item = w->list->item(0);
				const auto tab = item->data(Qt::UserRole + 1);
				if (tab.isValid())
					w->tabs->setCurrentIndex(tab.toInt());
				else
					w->openPath(item->data(Qt::UserRole).toString());
				w->editor().setFocus();
			});
	stack = new QStackedWidget(panel);
	layout->addWidget(stack, 1);
	outlinePage = new QWidget(stack);
	stack->addWidget(outlinePage);
	tree = new chrome::QuietTree(outlinePage);
	column(outlinePage)->addWidget(tree);
	tree->setObjectName("outline");
	tree->setHeaderHidden(true);
	tree->setFrameShape(QFrame::NoFrame);
	tree->setAccessibleName(tr("Outline"));
	tree->setIndentation(14);
	tree->setFocusPolicy(Qt::TabFocus);
	tree->setUniformRowHeights(true);
	chrome::quiet(*tree);
	const auto visit = [w = QPointer(this)](QTreeWidgetItem* item, int)
	{
		if (!w || !item)
			return;
		w->editor().jump(item->data(0, Qt::UserRole).toInt());
		w->editor().setFocus();
	};
	connect(tree, &QTreeWidget::itemClicked, this, visit);
	connect(tree, &QTreeWidget::itemActivated, this, visit);
	list = new QListWidget(stack);
	list->setFrameShape(QFrame::NoFrame);
	list->setAccessibleName(tr("Open and recent files"));
	list->setUniformItemSizes(true);
	chrome::quiet(*list);
	list->viewport()->installEventFilter(this);
	stack->addWidget(list);
	connect(list,
			&QListWidget::itemClicked,
			this,
			[w = QPointer(this)](QListWidgetItem* item)
			{
				if (w && item)
					w->openFromList(*item);
			});
	browser = new FolderTree(stack);
	chrome::quiet(*browser);
	stack->addWidget(browser);
	connect(browser, &FolderTree::opened, this, &Window::openPath);
	connect(browser, &FolderTree::previewed, this, &Window::openPreview);
	openedFiles = new OpenedFiles(panel);
	layout->insertWidget(layout->indexOf(stack), openedFiles);
	connect(openedFiles,
			&OpenedFiles::chosen,
			tabs,
			&QTabWidget::setCurrentIndex);
	connect(openedFiles,
			&OpenedFiles::kept,
			this,
			[this](int index) { keepTab(*pages().at(index)); });
	connect(openedFiles,
			&OpenedFiles::moved,
			this,
			[this](int from, int to) { tabs->tabBar()->moveTab(from, to); });
	connect(
	  openedFiles, &OpenedFiles::menuWanted, this, &Window::popupTabMenu);
	connect(browser, &FolderTree::moved, this, &Window::relocate);
	connect(browser, &FolderTree::trashed, this, &Window::leaveTrashed);
	connect(browser, &FolderTree::problem, this, &Window::error);
	connect(browser, &FolderTree::foldersChanged, this, &Window::syncFolders);
	searchPane = new SearchPane(stack, [this] { return searchSources(); });
	stack->addWidget(searchPane);
	connect(searchPane, &SearchPane::chosen, this, &Window::showResult);
	auto foot = new QWidget(panel);
	foot->setObjectName("footer");
	foot->setFixedHeight(40);
	auto bottom = row(foot, 12, 2);
	const auto choice =
	  [&](Icon icon, const QString& hint, Pane target, const Operation& fn)
	{
		auto button = tool(foot, icon, hint, fn);
		button->setCheckable(true);
		paneButtons.append({ button, target });
		bottom->addWidget(button);
	};
	choice(Icon::Outline,
		   tr("Outline"),
		   Pane::Outline,
		   [](Window& w) { w.selectPane(Pane::Outline); });
	choice(Icon::Page,
		   tr("Files"),
		   Pane::Files,
		   [](Window& w) { w.selectPane(Pane::Files); });
	choice(Icon::Tree,
		   tr("File tree"),
		   Pane::Tree,
		   [](Window& w) { w.selectPane(Pane::Tree); });
	choice(Icon::Search,
		   tr("Search files"),
		   Pane::Search,
		   [](Window& w) { w.selectPane(Pane::Search); });
	bottom->addStretch();
	folderButton = tool(foot,
						Icon::Folder,
						tr("Open folder"),
						[](Window& w) { w.chooseFolder(); });
	bottom->addWidget(folderButton);
	bottom->addWidget(tool(foot,
						   Icon::Plus,
						   tr("New document"),
						   [](Window& w) { w.newDocument(); }));
	for (const auto button : foot->findChildren<QToolButton*>())
		button->setFocusPolicy(Qt::TabFocus);
	new chrome::Reveal(*panel, *foot);
	layout->addWidget(foot);
}
void Window::buildFind()
{
	findBar->setObjectName("finder");
	chrome::frame(*findBar);
	auto layout = column(findBar);
	auto findRow = new QWidget(findBar);
	auto top = row(findRow, 8, 6);
	findRow->setFixedHeight(42);
	query = new QLineEdit(findRow);
	query->setPlaceholderText(tr("Find"));
	chrome::clearable(*query);
	query->setMinimumWidth(60);
	top->addWidget(query, 1);
	matchCount = new QLabel(findRow);
	matchCount->setObjectName("matchCount");
	// A fixed place, so that the controls stay still while the user types.
	matchCount->setMinimumWidth(76);
	matchCount->setAlignment(Qt::AlignCenter);
	top->addWidget(matchCount);
	// These have their own row, so that they fit beside the sidebar too.
	auto choices = new QWidget(findBar);
	auto middle = row(choices, 12, 12);
	choices->setFixedHeight(26);
	caseBox = new QCheckBox("Aa", choices);
	caseBox->setToolTip(tr("Match case"));
	middle->addWidget(caseBox);
	wholeBox = new QCheckBox(tr("Words"), choices);
	wholeBox->setToolTip(tr("Whole words only"));
	middle->addWidget(wholeBox);
	regexBox = new QCheckBox(tr("Regex"), choices);
	regexBox->setToolTip(
	  tr("Regular expression. Replacements can use \\1 or $1 for a group."));
	middle->addWidget(regexBox);
	findHint = new QLabel(choices);
	findHint->setObjectName("findHint");
	findHint->setTextFormat(Qt::PlainText);
	findHint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	middle->addWidget(findHint, 1);
	for (const auto& box : { caseBox, wholeBox, regexBox })
		chrome::alignBox(*box);
	top->addWidget(tool(
	  findRow, Icon::Up, tr("Previous"), [](Window& w) { w.findText(true); }));
	top->addWidget(
	  tool(findRow, Icon::Down, tr("Next"), [](Window& w) { w.findText(); }));
	top->addWidget(
	  tool(findRow, Icon::Close, tr("Close"), [](Window& w) { w.hideFind(); }));
	layout->addWidget(findRow);
	layout->addWidget(choices);
	replaceBar = new QWidget(findBar);
	auto bottom = row(replaceBar, 8, 6);
	replaceBar->setFixedHeight(40);
	replacement = new QLineEdit(replaceBar);
	replacement->setPlaceholderText(tr("Replace with"));
	bottom->addWidget(replacement, 1);
	for (bool all : { false, true })
	{
		auto b = new QToolButton(replaceBar);
		b->setText(all ? tr("Replace All") : tr("Replace"));
		bottom->addWidget(b);
		connect(b,
				&QToolButton::clicked,
				this,
				[w = QPointer(this), all]
				{
					if (w)
						w->replaceText(all);
				});
	}
	layout->addWidget(replaceBar);
	connect(query,
			&QLineEdit::returnPressed,
			this,
			[w = QPointer(this)]
			{
				if (w)
					w->findText();
			});
	connect(query, &QLineEdit::textChanged, this, &Window::updateMatches);
	connect(replacement,
			&QLineEdit::returnPressed,
			this,
			[w = QPointer(this)]
			{
				if (w)
					w->replaceText(false);
			});
	connect(caseBox, &QCheckBox::toggled, this, &Window::updateMatches);
	connect(wholeBox, &QCheckBox::toggled, this, &Window::updateMatches);
	connect(regexBox, &QCheckBox::toggled, this, &Window::updateMatches);
	findBar->hide();
}
void Window::setTheme(int index)
{
	if (index < 0 || index >= themes().size())
		return;
	themeIndex = index;
	const auto& t = theme();
	auto pal = palette();
	pal.setColor(QPalette::Window, t.paper);
	pal.setColor(QPalette::Base, t.paper);
	pal.setColor(QPalette::Text, t.ink);
	pal.setColor(QPalette::WindowText, t.ink);
	pal.setColor(QPalette::Button, t.sidebar);
	pal.setColor(QPalette::ButtonText, t.ink);
	pal.setColor(QPalette::HighlightedText, t.ink);
	pal.setColor(QPalette::Highlight, t.selected);
	setPalette(pal);
	for (const auto& [button, shape] : icons)
		if (button)
		{
			auto icon = symbol(shape, t.muted);
			icon.addPixmap(
			  symbol(shape, t.accent).pixmap(24), QIcon::Normal, QIcon::On);
			button->setIcon(icon);
		}
	setStyleSheet(chrome::sheet(t) +
				  chrome::colored(R"(
        QMenuBar { background:$sidebar; color:$ink; font-size:13px; padding:2px 6px; }
        QMenuBar::item { background:transparent; padding:3px 7px; }
        QMenuBar::item:selected { background:$active; }
        #canvas, #page, QTabWidget::pane { background:$paper; border:none; }
        #side, #outlineColumn { background:$sidebar; border:none; }
        #notice { background:$active; }
        #corner[open="true"] { background:$paper; border-radius:6px; }
        QSplitter::handle { background:$rule; }
        #paneTitle, #sectionTitle { color:$muted; font-size:12px; letter-spacing:0.5px; }
        #words { color:$muted; font-size:12px; }
        #side QTreeView, #side QListWidget, #outlineColumn QTreeView { padding:4px 8px 0px 6px; }
        #filter { background:$paper; margin:2px 12px 6px; }
        QTabBar { background:$paper; font-size:13px; }
        QTabBar::tab { background:transparent; color:$muted; border:none; padding:7px 14px 8px; max-width:240px; }
        QTabBar::tab:hover, QTabBar::tab:selected { color:$ink; }
        QTabBar::tab:selected { border-bottom:2px solid $border; padding-bottom:6px; }
        QTabBar::scroller { width:44px; }
        QTabBar QToolButton { border:none; border-radius:0px; background:$paper; padding:0px; }
        QTabBar QToolButton:hover { background:$active; }
        QTabBar QToolButton::left-arrow { image:url(:/chrome/left.png); width:12px; height:12px; }
        QTabBar QToolButton::right-arrow { image:url(:/chrome/right.png); width:12px; height:12px; }
        QTextEdit { color:$ink; background-color:$paper; border:0px; }
    )",
								  t));
	chrome::setTheme(*this, t);
	for (int i = 0; i < tabs->count(); ++i)
		static_cast<Editor*>(tabs->widget(i))->apply(t, zoomFactor);
	for (int i = 0; i < themeActions.size(); ++i)
		themeActions.at(i)->setChecked(i == index);
	if (!isolated)
		QSettings().setValue("theme", index);
	searchPane->setTheme(t);
	if (preferenceWindow)
		preferenceWindow->setTheme(t);
	updateInfo();
}
void Window::resizeEvent(QResizeEvent* event)
{
	QMainWindow::resizeEvent(event);
	layoutColumns();
}
void Window::showEvent(QShowEvent* event)
{
	QMainWindow::showEvent(event);
	chrome::matchTitleBar(*this, theme());
	windowHandle()->installEventFilter(this);
	clearTitleBar();
	placeCorner();
}
void Window::clearTitleBar()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	// In full screen there is no title bar and the margin is 0.
	const int top = windowHandle() ? windowHandle()->safeAreaMargins().top() : 0;
	for (const auto& part : { panel, content, outlineColumn })
		part->setContentsMargins(0, top, 0, 0);
#endif
}
bool Window::eventFilter(QObject* target, QEvent* event)
{
	if (target == content && event->type() == QEvent::Resize)
		placeCorner();
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	else if (event->type() == QEvent::SafeAreaMarginsChange)
		clearTitleBar();
#endif
	// Opening a note moves the rows, so the list does not see the second click
	// on the same one. It is about the note of the first click.
	else if (list && target == list->viewport() && pane == Pane::Files &&
			 event->type() == QEvent::MouseButtonDblClick)
	{
		keepTab(editor());
		return true;
	}
	return QMainWindow::eventFilter(target, event);
}
void Window::setPanel(bool visible)
{
	panelWanted = visible;
	panel->setVisible(visible && !editor().raw);
	layoutColumns();
}
void Window::togglePanel()
{
	if (editor().raw)
	{
		setSource(false);
		setPanel(true);
	}
	else
		setPanel(!panelWanted);
}
void Window::togglePane(Pane next)
{
	if (next == Pane::Outline && outlineRight())
		setOutlineColumn(!outlineWanted);
	else if (panelWanted && !editor().raw && pane == next)
		setPanel(false);
	else
		selectPane(next);
}
void Window::selectPane(Pane next)
{
	if (next == Pane::Tree && folder.isEmpty())
	{
		if (!editor().path.isEmpty())
			openFolder(QFileInfo(editor().path).absolutePath());
		else
			chooseFolder();
		return;
	}
	if (editor().raw)
		setSource(false);
	if (next == Pane::Outline && outlineRight())
	{
		setOutlineColumn(true);
		return;
	}
	pane = next;
	setPanel(true);
	const bool outline = next == Pane::Outline;
	for (const auto& [button, target] : std::as_const(paneButtons))
		button->setChecked(target == next);
	filter->setVisible(next == Pane::Files);
	filter->setPlaceholderText(tr("Filter files"));
	stack->setCurrentIndex(outline				 ? 0
						   : next == Pane::Tree	 ? 2
						   : next == Pane::Files ? 1
												 : 3);
	titlePane();
	revealActive();
	if (next == Pane::Search)
		searchPane->begin(searchTerm());
	else
		editor().setFocus();
	refreshFiles();
}
void Window::titlePane()
{
	const bool opened =
	  pane == Pane::Tree && preferences().openedFilesInSidebar;
	openedFiles->setVisible(opened);
	//: Title of the sidebar, in capitals where the language has them
	paneTitle->setText(opened				   ? tr("OPENED FILES")
					   : pane == Pane::Outline ? tr("OUTLINE")
					   : pane == Pane::Tree	   ? tr("FOLDERS")
					   : pane == Pane::Search  ? tr("SEARCH")
											   : tr("FILES"));
}
void Window::setSource(bool enabled)
{
	editor().view(enabled, focused, centered);
	sourceAction->setChecked(enabled);
	source->setChecked(enabled);
	setPanel(panelWanted);
	updateMatches();
	editor().setFocus();
}
void Window::setFocusMode()
{
	focused = !focused;
	focusAction->setChecked(focused);
	editor().view(editor().raw, focused, centered);
}
void Window::toggleTyping()
{
	centered = !centered;
	typeAction->setChecked(centered);
	editor().view(editor().raw, focused, centered);
}
void Window::changeZoom(int delta)
{
	zoomFactor = nextZoom(zoomFactor, delta);
	if (!isolated)
		QSettings().setValue("zoomFactor", zoomFactor);
	for (int i = 0; i < tabs->count(); ++i)
		static_cast<Editor*>(tabs->widget(i))->apply(theme(), zoomFactor);
	editor().revealCursor();
	QToolTip::showText(
	  content->mapToGlobal(QPoint(content->width() / 2 - 24, 32)),
	  //: Zoom of the page in percent
	  tr("%1%").arg(qRound(zoomFactor * 100)),
	  content);
}
void Window::syncView()
{
	if (!tabs->currentWidget())
		return;
	auto& e = editor();
	e.view(e.raw, focused, centered);
	sourceAction->setChecked(e.raw);
	source->setChecked(e.raw);
	lockAction->setChecked(e.isReadOnly());
	crlfAction->setChecked(e.saved.crlf);
	finalNewlineAction->setChecked(e.saved.finalNewline);
	crlfAction->setEnabled(!e.isReadOnly());
	finalNewlineAction->setEnabled(!e.isReadOnly());
	setPanel(panelWanted);
	showNotice();
	updateInfo();
	refreshFiles();
	revealActive();
	placeScroll(e);
	e.setFocus();
	sessionTimer->start();
}
void Window::syncTitle()
{
	if (!tabs->currentWidget())
		return;
	for (int i = 0; i < tabs->count(); ++i)
	{
		auto page = static_cast<Editor*>(tabs->widget(i));
		tabs->setTabText(
		  i, page->title() + (page->document()->isModified() ? " •" : ""));
		tabs->setTabToolTip(i, page->path);
	}
	decorateTabs();
	// The marker [*] stands for the system's own sign of unsaved changes.
	const auto name = editor().title().replace("[*]", "[*][*]") + "[*]";
#ifdef Q_OS_MACOS
	setWindowTitle(name);
#else
	setWindowTitle(name + " — Marketta");
#endif
	setWindowFilePath(editor().path);
	setWindowModified(editor().document()->isModified());
}
void Window::activeHeading()
{
	if (!tabs->currentWidget())
		return;
	const int pos = editor().textCursor().position();
	int current = 0;
	while (current + 1 < headings.size() &&
		   headings.at(current + 1).position <= pos)
		++current;
	if (current < headingItems.size())
		selectHeading(headingItems.at(current));
	// Moving into the title of an alert shows its marker with the match.
	if (editor().textCursor().hasSelection() || hiddenMatch)
		refresh->start(70);
}
void Window::updateInfo()
{
	if (!tabs->currentWidget())
		return;
	syncTitle();
	const auto text = editor().toPlainText();
	const auto& file = editor().saved;
	const auto total = displayCount(
	  md::count(text, file.crlf, file.finalNewline), countUnit, readingSpeed);
	int selected = 0;
	if (countUnit <= Characters && editor().textCursor().hasSelection())
	{
		const auto part = editor().textCursor().selectedText().replace(
		  QChar::ParagraphSeparator, '\n');
		selected =
		  qMin(total, displayCount(md::count(part), countUnit, readingSpeed));
	}
	words->setText(
	  (selected > 0 ? QStringLiteral("• ") : QString{}) +
	  countLabel(selected > 0 ? selected : total, countUnit).shown);
	placeCorner();
	const auto items = md::outline(text);
	bool rebuild = items.size() != headings.size();
	if (!rebuild)
	{
		for (int i = 0; i < items.size(); ++i)
			if (items.at(i).text != headings.at(i).text ||
				items.at(i).depth != headings.at(i).depth)
			{
				rebuild = true;
				break;
			}
	}
	headings = items;
	editor().updateContents(headings);
	if (rebuild)
	{
		const auto closed = closedHeadings();
		headingItems.clear();
		tree->clear();
		QList<std::pair<int, QTreeWidgetItem*>> parents;
		for (const auto& entry : headings)
		{
			while (!parents.isEmpty() && parents.last().first >= entry.depth)
				parents.removeLast();
			auto item = parents.isEmpty()
						  ? new QTreeWidgetItem(tree)
						  : new QTreeWidgetItem(parents.last().second);
			item->setText(0, md::withEmoji(entry.text));
			item->setToolTip(0, entry.text);
			parents.append({ entry.depth, item });
			headingItems.append(item);
		}
		tree->expandAll();
		closeHeadings(closed);
	}
	for (int i = 0; i < headingItems.size(); ++i)
		headingItems.at(i)->setData(0, Qt::UserRole, headings.at(i).position);
	if (!headings.isEmpty())
	{
		int current = 0;
		while (current + 1 < headings.size() &&
			   headings.at(current + 1).position <=
				 editor().textCursor().position())
			++current;
		selectHeading(headingItems.at(current));
	}
	updateMatches();
}
void Window::updateCountVisibility()
{
	if (!words || !alwaysShowCount)
		return;
	const bool always = alwaysShowCount->isChecked() || isFullScreen();
	words->setVisible(always || cornerTools->visible());
	cornerRoom->setVisible(always);
	// Without its controls the corner must not cover the text.
	corner->setProperty("open", cornerTools->visible());
	corner->style()->unpolish(corner);
	corner->style()->polish(corner);
	placeCorner();
}
void Window::changeEvent(QEvent* event)
{
	QMainWindow::changeEvent(event);
	if (event->type() == QEvent::WindowStateChange)
		updateCountVisibility();
	else if (event->type() == QEvent::ActivationChange && isActiveWindow() &&
			 diskTimer)
		diskTimer->start();
}
void Window::wordDetails()
{
	const auto& file = editor().saved;
	const auto values =
	  md::count(editor().toPlainText(), file.crlf, file.finalNewline);
	auto menu = new QMenu(this);
	menu->setObjectName("statistics");
	connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
	const auto add = [this, menu](const Counts& stats, int unit)
	{
		const int value = displayCount(stats, unit, readingSpeed);
		auto item =
		  action(menu,
				 countLabel(value, unit),
				 {},
				 [unit](Window& w)
				 {
					 w.countUnit = unit;
					 if (!w.isolated)
						 QSettings().setValue("wordCountDelimiter", unit);
					 w.updateInfo();
				 });
		item->setCheckable(true);
		item->setChecked(unit == countUnit);
	};
	for (const int unit : { Minutes, Lines, Words, Characters })
		add(values, unit);
	const auto selection =
	  md::count(editor().textCursor().selectedText().replace(
		QChar::ParagraphSeparator, '\n'));
	if (selection.words > 0)
	{
		menu->addSection(tr("In Selection"));
		add(selection, Words);
		add(selection, Characters);
	}
	addStatistics(*menu);
	const auto size = menu->sizeHint();
	menu->popup(corner->mapToGlobal(
	  QPoint(corner->width() - size.width(), -size.height())));
}
void Window::showFind(bool replace)
{
	findBar->show();
	replaceBar->setVisible(replace);
	// A match that is still selected must not replace the expression.
	if (const auto term = searchTerm();
		!term.isEmpty() &&
		!(regexBox->isChecked() && TextSearch::covers(findQuery(), term)))
		query->setText(regexBox->isChecked() ? QRegularExpression::escape(term)
											 : term);
	query->setFocus();
	query->selectAll();
	updateMatches();
}
void Window::hideFind()
{
	if (findBar->isVisible())
	{
		findBar->hide();
		editor().setExtraSelections({});
	}
	else if (focused || centered)
	{
		focused = centered = false;
		focusAction->setChecked(false);
		typeAction->setChecked(false);
		editor().view(editor().raw, focused, centered);
	}
	else if (editor().raw)
		setSource(false);
	editor().setFocus();
}
// The selection, unless it is too long or covers several lines.
QString Window::searchTerm() const
{
	const auto cursor = editor().textCursor();
	if (!cursor.hasSelection() ||
		cursor.selectionEnd() - cursor.selectionStart() >= 256)
		return {};
	const auto text = cursor.selectedText();
	return text.contains(QChar::ParagraphSeparator) ||
			   text.contains(QChar::LineSeparator)
			 ? QString{}
			 : text;
}
SearchQuery Window::findQuery() const
{
	return { query->text(),
			 caseBox->isChecked(),
			 wholeBox->isChecked(),
			 regexBox->isChecked() };
}
void Window::updateMatches()
{
	if (findBar->isHidden() || !tabs->currentWidget())
		return;
	constexpr int maxHits = 5000;
	const auto term = findQuery();
	const auto results = findAll(editor().source(), term, maxHits + 1, 400);
	const bool skipped = results.outcome.skippedLines;
	const bool failed = results.outcome.end == TextSearch::End::TooComplex;
	const bool many = results.hits.size() > maxHits;
	const bool slow = !many && results.outcome.end == TextSearch::End::Stopped;
	const auto hint =
	  !results.error.isEmpty() ? results.error
	  : failed || slow		   ? tr("The expression needs too much work here.")
	  : skipped
		? tr("Skipped lines over %1 characters.").arg(TextSearch::maxLine)
		: QString{};
	findHint->setText(findHint->fontMetrics().elidedText(
	  hint, Qt::ElideRight, qMax(40, findHint->width())));
	findHint->setToolTip(hint);
	hiddenMatch = false;
	QList<QTextEdit::ExtraSelection> marks;
	int current = 0, found = 0;
	const int position = editor().textCursor().selectionStart();
	if (!many)
	{
		marks.reserve(results.hits.size());
		QTextEdit::ExtraSelection mark;
		mark.cursor = QTextCursor(editor().document());
		mark.format.setBackground(QColor(246, 199, 61, 125));
		for (const auto& hit : results.hits)
		{
			if (hit.start <= position)
				current = found;
			++found;
			mark.cursor.setPosition(hit.start);
			// The title of the alert is painted in this place, except while
			// the cursor is on its line.
			const auto line = mark.cursor.block();
			bool heads = false;
			if (!editor().raw && line.text().contains("[!") &&
				md::quoteAlert(line, &heads) && heads)
			{
				hiddenMatch = true;
				if (editor().alertTitled(line))
					continue;
			}
			mark.cursor.setPosition(hit.end(), QTextCursor::KeepAnchor);
			marks.append(mark);
		}
	}
	editor().setExtraSelections(marks);
	QString label;
	if (!results.error.isEmpty())
		label = tr("Invalid");
	else if (failed || slow)
		label = tr("Too complex");
	else if (many)
		label = QString::number(maxHits) + "+";
	else if (found)
		label = QStringLiteral("%1 / %2").arg(current + 1).arg(found);
	else if (!term.text.isEmpty())
		label = tr("No Results");
	matchCount->setText(label);
}
void Window::findText(bool previous)
{
	if (query->text().isEmpty())
	{
		showFind(false);
		return;
	}
	const auto hits =
	  findAll(
		editor().source(), findQuery(), std::numeric_limits<int>::max(), 1000)
		.hits;
	if (hits.isEmpty())
		return;
	const auto cursor = editor().textCursor();
	const int start = cursor.selectionStart(), end = cursor.selectionEnd();
	// An empty match at the cursor is the one found last.
	const auto passed = [&](const Hit& hit)
	{ return !hit.length && !cursor.hasSelection() && hit.start == start; };
	auto target = previous ? hits.last() : hits.first();
	if (previous)
	{
		const auto found = std::find_if(
		  hits.crbegin(),
		  hits.crend(),
		  [&](const Hit& hit) { return hit.end() <= start && !passed(hit); });
		if (found != hits.crend())
			target = *found;
	}
	else
	{
		const auto found = std::find_if(
		  hits.cbegin(),
		  hits.cend(),
		  [&](const Hit& hit) { return hit.start >= end && !passed(hit); });
		if (found != hits.cend())
			target = *found;
	}
	selectHit(target);
}
void Window::selectHit(const Hit& hit)
{
	QTextCursor match(editor().document());
	match.setPosition(hit.start);
	match.setPosition(hit.end(), QTextCursor::KeepAnchor);
	editor().setTextCursor(match);
	editor().ensureCursorVisible();
}
void Window::replaceText(bool all)
{
	if (editor().isReadOnly() || query->text().isEmpty())
		return;
	const auto with = replacement->text();
	const auto results = findAll(editor().source(),
								 findQuery(),
								 std::numeric_limits<int>::max(),
								 all ? 10000 : 1000,
								 &with);
	auto c = editor().textCursor();
	if (!all)
	{
		const auto index = results.hits.indexOf(
		  Hit{ c.selectionStart(), c.selectionEnd() - c.selectionStart() });
		if (index >= 0)
		{
			c.insertText(results.replacements.at(index));
			editor().setTextCursor(c);
		}
		findText();
	}
	// Half a replacement would be hard to notice, so do all of it or nothing.
	else if (results.outcome.end == TextSearch::End::Complete &&
			 !results.hits.isEmpty())
	{
		// Thousands of highlights would follow every single change.
		editor().setExtraSelections({});
		QTextCursor change(editor().document());
		change.beginEditBlock();
		// From the end, so that the positions before it stay right.
		for (auto i = results.hits.size() - 1; i >= 0; --i)
		{
			change.setPosition(results.hits.at(i).start);
			change.setPosition(results.hits.at(i).end(),
							   QTextCursor::KeepAnchor);
			change.insertText(results.replacements.at(i));
		}
		change.endEditBlock();
	}
	updateMatches();
}
void Window::searchFiles()
{
	// The same keys close it again when there is nothing new to look for.
	if (panelWanted && !editor().raw && pane == Pane::Search &&
		searchPane->editing())
		setPanel(false);
	else
		selectPane(Pane::Search);
}
FolderQuery Window::searchSources() const
{
	FolderQuery result;
	for (const auto page : pages())
		result.notes.append(
		  { page->id, page->title(), page->path, page->source() });
	result.files = recent;
	result.folders = browser->folders();
	if (result.folders.isEmpty() && !editor().path.isEmpty())
		result.folders.append(QFileInfo(editor().path).absolutePath());
	return result;
}
void Window::showResult(const FileHits& file,
						const Hit& hit,
						const SearchQuery& wanted)
{
	Editor* page = nullptr;
	for (const auto open : pages())
		if (!file.id.isEmpty() && open->id == file.id)
			page = open;
	if (page)
		tabs->setCurrentWidget(page);
	else if (!file.path.isEmpty())
		openPath(file.path);
	const auto real = [](const QString& path)
	{ return QFileInfo(path).canonicalFilePath(); };
	if (!page &&
		(editor().path.isEmpty() || real(editor().path) != real(file.path)))
		return;
	editor().setFocus();
	if (hit.start < 0)
		return;
	// The text can have changed since the search, so look for the match again.
	const auto hits =
	  findAll(editor().source(), wanted, std::numeric_limits<int>::max(), 1000)
		.hits;
	if (hits.isEmpty())
		return;
	selectHit(*std::min_element(
	  hits.cbegin(),
	  hits.cend(),
	  [&](const Hit& a, const Hit& b)
	  { return qAbs(a.start - hit.start) < qAbs(b.start - hit.start); }));
}
