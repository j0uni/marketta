#pragma once
#include "art.h"
#include "chrome.h"
#include "editor.h"
#include "exporting.h"
#include "foldertree.h"
#include "searchpane.h"
#include "pandoc.h"
#include "tabs.h"
#include <QCheckBox>
#include <QFileSystemWatcher>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <memory>

struct Draft;
struct Preferences;
class PreferenceWindow;
class Recovery;

class Window final : public QMainWindow
{
	Q_OBJECT
  public:
	explicit Window(
	  bool isolated = false,
	  std::optional<std::reference_wrapper<Window>> parent = std::nullopt);
	~Window() override;
	Editor& editor() const;
	void newDocument();
	Window& newWindow();
	void openPath(const QString& path);
	void openFolder(const QString& path);
	// Keeps the folders that are open already.
	void addFolder(const QString& path);
	void relocate(const QString& from, const QString& to);
	void leaveTrashed(const QString& path);
	void setSource(bool enabled);
	void setTheme(int index);
	void chooseTheme(int index);
	void showFind(bool replace);
	void findText(bool previous = false);
	void replaceText(bool all);
	// Opens the sidebar search, with the selection as the text to find.
	void searchFiles();
	void updateInfo();
	void saveAs();
	void closeTab(int index);
	void save();
	void showExample();
	void togglePanel();
	void startRecovery(const QString& directory);
	void rescueNow();
	void offerDrafts();
	// Asks once whether the system should open Markdown files with this app.
	void offerMarkdown();
	void useForMarkdown(bool confirm = true);
	void restoreDrafts(const QList<Draft>& drafts);
	[[nodiscard]] QJsonObject session() const;
	void restoreSession(const QJsonObject& state);
	// Until the last session is restored, the new one must not replace it.
	bool sessionReady = false;
	void checkDisk();
	QList<QAction*> commands() const;
	void showCommands();
	void loadShortcuts();
	// The command that already uses these keys, or nothing.
	QAction* shortcutOwner(const QKeySequence& keys,
						   const QAction* except = nullptr) const;
	void setShortcut(QAction& action, const QList<QKeySequence>& keys);
	void quickOpen();
	// Notes in folders and the folders below them, nearest first.
	static QStringList notesIn(const QStringList& folders, int limit);
	void setReadOnly(bool wanted);
	PreferenceWindow& showPreferences();

	// Tabs, in tabs.cpp.
	void openPreview(const QString& path);
	void keepTab(Editor& page);
	QMenu* tabMenu(int index);
	void closePages(const QList<Editor*>& wanted);
	void closeOthers(Editor& page);
	void closeSaved();
	void stepTab(int step);
	void moveTab(int step);
	QList<Editor*> pages() const;
	// Files, in documents.cpp.
	void openOutside(const QString& path);
	// A path without a file gives an empty note that is saved there.
	void openNamed(const QString& path);
	void showInSidebar(const QString& path);
	void follow(const QString& from,
				const std::variant<QString, Failure>& result);
	bool reopen(const QString& encoding);
	bool saveEncoded(const QString& encoding);
	void importNote(const QString& chosen = {});
	void convertNote(const pandoc::Format& format, const QString& chosen = {});
	void startUp();
	void startUp(const QJsonObject& last);
	static void fitTrailingLines(TextFile& note);
	// Set by the command line for this run.
	inline static bool ownShortcuts = true;
	inline static bool spellingAllowed = true;

  signals:
	void autoSaveChanged();

  protected:
	void closeEvent(QCloseEvent* event) override;
	void changeEvent(QEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void showEvent(QShowEvent* event) override;
	bool eventFilter(QObject* target, QEvent* event) override;

  private:
	enum class Pane
	{
		Outline,
		Files,
		Tree,
		Search
	};
	enum class Output
	{
		Html,
		Bare,
		Pdf,
		Text
	};
	using Operation = std::function<void(Window&)>;
	using EditAction = std::function<void(Editor&)>;
	QToolButton* tool(QWidget* owner,
					  Icon icon,
					  const QString& hint,
					  const Operation& fn);
	// A menu or command whose shortcut is stored by its English name.
	static QMenu* submenu(QMenuBar* bar, const Label& label);
	static QMenu* submenu(QMenu* parent, const Label& label);
	static QAction* item(QMenu* menu, const Label& label);
	QAction* action(QMenu* menu,
					const Label& label,
					const QString& shortcut,
					const Operation& fn);
	QAction* editing(QMenu* menu,
					 const Label& label,
					 const QString& shortcut,
					 const EditAction& fn);
	// A menu item that switches one preference.
	QAction* option(QMenu* menu, const Label& label, bool Preferences::* field);
	void buildMenus();
	void followPreferences();
	void buildThemes();
	int initialTheme() const;
	void buildChrome();
	void buildPanel();
	void buildFind();
	void syncView();
	void selectPane(Pane pane);
	void titlePane();
	void togglePane(Pane pane);
	void setPanel(bool visible);
	void activeHeading();
	void refreshFiles();
	void chooseFile();
	void chooseFolder(bool add = false);
	void syncFolders();
	void followLink(const QUrl& link);
	void editShortcuts();
	void chooseStyle();
	void addDocument(TextFile note, const QString& path, bool sample = false);
	void syncTitle();
	void autoSave(Editor& page);
	void saveLater(Editor& page);
	void rememberFile(const QString& path);
	bool write(Editor& page, bool choose, bool automatic = false);
	bool allowClose(Editor& page);
	bool deferForDiagrams(const Operation& operation);
	void exportTo(Output type);
	void chooseExportOptions();
	void openExportThemes();
	std::optional<ExportJob> exportJob();
	void print();
	void insertLink();
	void tableDialog();
	void buildBlockMenu(QMenu* paragraph);
	void fillContextMenu(QMenu& menu);
	void wordDetails();
	void updateCountVisibility();
	void placeCorner();
	void clearTitleBar();
	void changeZoom(int delta);
	void setFocusMode();
	void toggleTyping();
	void hideFind();
	void recentMenu();
	void clearRecent();
	void updateMatches();
	SearchQuery findQuery() const;
	void selectHit(const Hit& hit);
	QString searchTerm() const;
	FolderQuery searchSources() const;
	void showResult(const FileHits& file,
					const Hit& hit,
					const SearchQuery& wanted);
	void error(const QString& message);
	Window& root();
	void forgetDraft(const Editor& page);
	void saveSession();
	void buildNotice();
	void showNotice();
	void watch(Editor& page);
	void adopt(Editor& page, TextFile disk);
	void resolveDisk(Editor& page, bool reload);
	static TextFile blankNote();
	void prepareTabs();
	void popupTabMenu(int index, QPoint at);
	void decorateTabs();
	void dropTab(Editor& page);
	void openFromList(const QListWidgetItem& item);
	void applyTabBar();
	void buildWindowMenu();
	void buildFileItems(QMenu& file);
	void buildViewItems();
	void applyPandoc();
	void applyFilePreferences(const Preferences& before);
	void revealActive();
	void renameNote(Editor& page);
	void moveNote();
	void chooseEncoding(bool save);
	void placeScroll(Editor& page);
	void addStatistics(QMenu& menu);
	void buildOutline();
	void applyOutline();
	[[nodiscard]] bool outlineRight() const;
	void setOutlineColumn(bool visible);
	void layoutColumns();
	void columnMoved(int x, int handle);
	void collapseOutline();
	void expandOutline();
	void selectHeading(QTreeWidgetItem* item);
	[[nodiscard]] QSet<QString> closedHeadings() const;
	void closeHeadings(const QSet<QString>& closed);
	const Theme& theme() const { return themes().at(themeIndex); }

	bool isolated;
	int themeIndex = 0;
	double zoomFactor = 1;
	int readingSpeed = Counts::defaultSpeed;
	int countUnit = 0;
	bool centered = false;
	bool focused = false;
	bool panelWanted = true;
	int panelWidth = 270;
	Pane pane = Pane::Outline;
	QString folder;
	QStringList recent;
	QList<Heading> headings;
	QList<QTreeWidgetItem*> headingItems;
	QPointer<QWidget> canvas, panel, content, corner, cornerRoom, findBar, replaceBar, notice;
	QPointer<QSplitter> splitter;
	QPointer<QTabWidget> tabs;
	QPointer<QStackedWidget> stack;
	QPointer<QTreeWidget> tree;
	QPointer<chrome::Reveal> cornerTools;
	QPointer<QLabel> paneTitle;
	QList<std::pair<QPointer<QToolButton>, Pane>> paneButtons;
	QPointer<FolderTree> browser;
	QPointer<QListWidget> list;
	QPointer<SearchPane> searchPane;
	QPointer<QLabel> matchCount, findHint;
	// Whether a match is under the title of an alert.
	bool hiddenMatch = false;
	QPointer<QLineEdit> query, replacement, filter;
	QPointer<QToolButton> words, source, folderButton;
	QPointer<QCheckBox> caseBox, wholeBox, regexBox;
	QPointer<QMenu> recentItems, table, more, appearance, viewMenu,
	  formatMenu, blockMenu;
	QPointer<QAction> sourceAction, focusAction, typeAction, lockAction,
	  followAction, saveTimer, resumeAction, copyAction, crlfAction,
	  finalNewlineAction, alwaysShowCount;
	QList<QPointer<QAction>> themeActions;
	QPointer<QTimer> refresh, rescue, diskTimer, sessionTimer;
	QPointer<QLabel> noticeText;
	QPointer<PreferenceWindow> preferenceWindow;
	QPointer<QPushButton> noticeReload;
	QPointer<QFileSystemWatcher> watcher;
	std::shared_ptr<Recovery> recovery;
	QList<std::pair<QPointer<QToolButton>, Icon>> icons;
	bool outlineWanted = false;
	int outlineWidth = 240;
	QPointer<OpenedFiles> openedFiles;
	QPointer<QWidget> outlinePage, outlineColumn;
	QPointer<QAction> tabBarAction, outlineSideAction;
	QList<QPointer<QAction>> sortActions, pandocItems;
};
