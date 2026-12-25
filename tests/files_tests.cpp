#include "encodings.h"
#include "fileactions.h"
#include "globs.h"
#include "launch.h"
#include "openwith.h"
#include "pandoc.h"
#include "preferences.h"
#include "recovery.h"
#include "window.h"
#include <QClipboard>
#include <QCommandLineParser>
#include <QFileOpenEvent>
#include <QJsonArray>
#include <QMessageBox>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

// Tabs, the sidebar, files and windows.
class FilesTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;
	static QByteArray read(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
	}
	static void prefer(const std::function<void(Preferences&)>& edit)
	{
		auto next = preferences();
		edit(next);
		PreferenceStore::instance().set(next, false);
	}
	static QAction* named(const Window& window, const QString& name)
	{
		for (const auto action : window.commands())
			if (action->property("command").toString() == name)
				return action;
		return nullptr;
	}
	static QAction* entry(const QMenu& menu, const QString& name)
	{
		for (const auto action : menu.actions())
			if (action->text() == name)
				return action;
		return nullptr;
	}
	static QStringList names(const Window& window)
	{
		QStringList result;
		for (const auto page : window.pages())
			result.append(page->name());
		return result;
	}
	// Answers the next message boxes in this order and counts them.
	static std::shared_ptr<int> answer(
	  QObject* context,
	  QList<QMessageBox::StandardButton> buttons)
	{
		auto seen = std::make_shared<int>(0);
		auto timer = new QTimer(context);
		QObject::connect(
		  timer,
		  &QTimer::timeout,
		  context,
		  [seen, buttons, timer]
		  {
			  if (auto box = qobject_cast<QMessageBox*>(
					QApplication::activeModalWidget()))
			  {
				  const auto wanted = buttons.value(*seen, QMessageBox::Cancel);
				  ++*seen;
				  if (*seen >= buttons.size())
					  timer->stop();
				  box->button(wanted)->click();
			  }
		  });
		timer->start(10);
		return seen;
	}
	static QString folderWith(QTemporaryDir& dir, const QStringList& files)
	{
		const auto root = QFileInfo(dir.path()).canonicalFilePath();
		for (const auto& file : files)
		{
			QDir(root).mkpath(QFileInfo(root + "/" + file).absolutePath());
			if (writeBytes(root + "/" + file, file.toUtf8()))
				qFatal("The test folder is not writable.");
		}
		return root;
	}
	static QTreeWidget* outlineOf(const Window& window)
	{
		for (const auto candidate : window.findChildren<QTreeWidget*>())
			if (candidate->accessibleName() == "Outline")
				return candidate;
		return nullptr;
	}
	static QStringList children(const QTreeWidgetItem* item)
	{
		QStringList result;
		for (int i = 0; i < item->childCount(); ++i)
			result.append(item->child(i)->text(0));
		return result;
	}

  private slots:
	void initTestCase()
	{
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Files");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
		QVERIFY(QSettings().fileName().startsWith(profile.path()));
	}
	void cleanup()
	{
		PreferenceStore::instance().set({}, false);
		QSettings().clear();
		Window::ownShortcuts = true;
		Window::spellingAllowed = true;
	}

	void previewTabs()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "c.md", "d.md" });
		Window window(true);
		window.show();
		window.openPath(root + "/a.md");
		window.openPreview(root + "/b.md");
		window.openPath(root + "/c.md");
		QCOMPARE(names(window), QStringList({ "a.md", "b.md", "c.md" }));
		// The next note takes the place of the last quick look.
		window.openPreview(root + "/d.md");
		QCOMPARE(names(window), QStringList({ "a.md", "d.md", "c.md" }));
		QVERIFY(window.editor().preview);
		auto bar = window.findChild<QTabBar*>();
		QVERIFY(bar->tabData(1).toBool());
		QVERIFY(!bar->tabData(0).toBool());
		// Looking at a note that is open does not change its tab.
		window.openPreview(root + "/a.md");
		window.openPreview(root + "/d.md");
		QVERIFY(window.editor().preview);
		// Editing keeps it.
		window.editor().insertPlainText("x");
		QVERIFY(!window.editor().preview);
		QVERIFY(!bar->tabData(1).toBool());
		window.openPreview(root + "/b.md");
		QCOMPARE(window.pages().size(), 4);
		QTest::mouseDClick(
		  bar, Qt::LeftButton, {}, bar->tabRect(bar->currentIndex()).center());
		QVERIFY(!window.editor().preview);
		// A file that cannot be opened changes nothing.
		QVERIFY(!writeBytes(root + "/bad.md", QByteArray("\0\1\2\xff", 4)));
		QTest::ignoreMessage(QtWarningMsg,
							 QRegularExpression("not a text document"));
		window.openPreview(root + "/bad.md");
		QCOMPARE(window.pages().size(), 4);
		prefer([](Preferences& p) { p.previewTabs = false; });
		window.pages().first()->document()->setModified(false);
		QVERIFY(QFile::copy(root + "/a.md", root + "/e.md"));
		window.openPreview(root + "/e.md");
		QVERIFY(!window.editor().preview);
		for (const auto page : window.pages())
			page->document()->setModified(false);
	}
	void treeClicks()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "sub/c.md" });
		Window window(true);
		window.show();
		window.openFolder(root);
		auto tree = window.findChild<FolderTree*>();
		const auto click = [&](const QString& name, bool twice)
		{
			const auto item = tree->find(root + "/" + name);
			const auto at = tree->visualItemRect(item).center();
			QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, at);
			if (twice)
				QTest::mouseDClick(tree->viewport(), Qt::LeftButton, {}, at);
		};
		click("a.md", false);
		QVERIFY(window.editor().preview);
		click("b.md", false);
		QCOMPARE(names(window), QStringList("b.md"));
		click("b.md", true);
		QVERIFY(!window.editor().preview);
		click("a.md", false);
		QCOMPARE(names(window), QStringList({ "b.md", "a.md" }));
		tree->setFocus();
		QTest::keyClick(tree, Qt::Key_Return);
		QVERIFY(!window.editor().preview);
		// The active note is shown where it is.
		window.openPath(root + "/sub/c.md");
		QCOMPARE(FolderTree::pathOf(tree->currentItem()), root + "/sub/c.md");
		prefer([](Preferences& p) { p.revealInSidebar = false; });
		window.openPath(root + "/a.md");
		QCOMPARE(FolderTree::pathOf(tree->currentItem()), root + "/sub/c.md");
		window.showInSidebar(root + "/a.md");
		QCOMPARE(FolderTree::pathOf(tree->currentItem()), root + "/a.md");
	}
	void listDoubleClick()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "c.md" });
		Window window(true);
		window.show();
		window.openPath(root + "/a.md");
		named(window, "View › Files")->trigger();
		QListWidget* list = nullptr;
		for (const auto candidate : window.findChildren<QListWidget*>())
			if (candidate->accessibleName() == "Open and recent files")
				list = candidate;
		QVERIFY(list);
		const auto row = list->findItems("c.md", Qt::MatchExactly);
		QCOMPARE(row.size(), 1);
		const auto at = list->visualItemRect(row.first()).center();
		QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, at);
		QVERIFY(window.editor().preview);
		// The rows have moved. The second click must not open another note.
		QTest::mouseDClick(list->viewport(), Qt::LeftButton, {}, at);
		QCOMPARE(window.editor().name(), "c.md");
		QVERIFY(!window.editor().preview);
		QCOMPARE(window.pages().size(), 2);
	}
	void closing()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "c.md" });
		Window window(true);
		window.show();
		for (const auto name : { "/a.md", "/b.md", "/c.md" })
			window.openPath(root + name);
		const auto pages = window.pages();
		pages.at(0)->insertPlainText("one ");
		pages.at(1)->insertPlainText("two ");
		// Cancel keeps every tab, also the ones already answered.
		auto seen =
		  answer(&window, { QMessageBox::Discard, QMessageBox::Cancel });
		window.closePages(pages);
		QCOMPARE(*seen, 2);
		QCOMPARE(window.pages().size(), 3);
		QCOMPARE(pages.at(0)->source(), "one a.md");
		window.closeSaved();
		QCOMPARE(names(window), QStringList({ "a.md", "b.md" }));
		// Save writes the note before its tab goes.
		seen = answer(&window, { QMessageBox::Save });
		window.closeOthers(*pages.at(0));
		QCOMPARE(*seen, 1);
		QCOMPARE(read(root + "/b.md"), "two b.md");
		QCOMPARE(names(window), QStringList("a.md"));
		seen = answer(&window, { QMessageBox::Discard });
		window.closePages(window.pages());
		QCOMPARE(*seen, 1);
		QCOMPARE(read(root + "/a.md"), "a.md");
		QVERIFY(window.isVisible());
		QCOMPARE(names(window), QStringList("Untitled"));
		window.closePages(window.pages());
		QCOMPARE(names(window), QStringList("Untitled"));
	}
	void tabCommands()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "c.md" });
		Window window(true);
		window.show();
		for (const auto name : { "/a.md", "/b.md", "/c.md" })
			window.openPath(root + name);
		const auto run = [&](const QString& name)
		{
			const auto action = named(window, "Window › " + name);
			QVERIFY2(action, qPrintable(name));
			action->trigger();
		};
		run("Next Tab");
		QCOMPARE(window.editor().name(), "a.md");
		run("Previous Tab");
		QCOMPARE(window.editor().name(), "c.md");
		run("Move Tab Right");
		run("Move Tab Left");
		QCOMPARE(names(window), QStringList({ "a.md", "c.md", "b.md" }));
		QCOMPARE(window.editor().name(), "c.md");
		run("Switch to Tab › Tab 3");
		QCOMPARE(window.editor().name(), "b.md");
		run("Switch to Tab › Tab 10");
		QCOMPARE(window.editor().name(), "b.md");
		const std::unique_ptr<QMenu> menu(window.tabMenu(0));
		for (const auto name : { "Close",
								 "Close Others",
								 "Close Saved",
								 "Close All",
								 "Rename…",
								 "Copy Path",
								 "Show in File Manager",
								 "Show in Sidebar" })
			QVERIFY2(entry(*menu, name) && entry(*menu, name)->isEnabled(),
					 name);
		entry(*menu, "Copy Path")->trigger();
		QCOMPARE(QApplication::clipboard()->text(),
				 QDir::toNativeSeparators(root + "/a.md"));
		entry(*menu, "Close")->trigger();
		QCOMPARE(names(window), QStringList({ "c.md", "b.md" }));
		auto bar = window.findChild<QTabBar*>();
		QVERIFY(bar->isVisible());
		named(window, "View › Show Tab Bar")->trigger();
		QVERIFY(!bar->isVisible());
		window.newDocument();
		QVERIFY(!bar->isVisible());
		named(window, "View › Show Tab Bar")->trigger();
		QVERIFY(bar->isVisible());
		run("Always on Top");
		QVERIFY(window.isVisible());
		QVERIFY(window.windowFlags() & Qt::WindowStaysOnTopHint);
		run("Always on Top");
		QVERIFY(!(window.windowFlags() & Qt::WindowStaysOnTopHint));
	}
	void openedFiles()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "c.md" });
		Window window(true);
		window.show();
		window.openFolder(root);
		for (const auto name : { "/a.md", "/b.md", "/c.md" })
			window.openPath(root + name);
		auto section = window.findChild<OpenedFiles*>();
		QVERIFY(section && section->isVisible());
		auto list = section->findChild<QListWidget*>();
		QCOMPARE(list->count(), 3);
		QCOMPARE(list->currentRow(), 2);
		QVERIFY(list->model()->moveRow({}, 2, {}, 0));
		QCOMPARE(names(window), QStringList({ "c.md", "a.md", "b.md" }));
		QCOMPARE(list->item(0)->text(), "c.md");
		QVERIFY(list->model()->moveRow({}, 0, {}, 2));
		QCOMPARE(names(window), QStringList({ "a.md", "c.md", "b.md" }));
		window.editor().insertPlainText("x");
		QCOMPARE(list->item(1)->text(), "c.md •");
		QTest::mouseClick(list->viewport(),
						  Qt::LeftButton,
						  {},
						  list->visualItemRect(list->item(2)).center());
		QCOMPARE(window.editor().name(), "b.md");
		prefer([](Preferences& p) { p.openedFilesInSidebar = false; });
		QVERIFY(section->isHidden());
	}
	void renameAndMove()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "sub/x.md" });
		Window window(true);
		window.show();
		window.openPath(root + "/a.md");
		window.editor().insertPlainText("mine ");
		window.follow(root + "/a.md",
					  fileactions::rename(root + "/a.md", "n.md"));
		QCOMPARE(window.editor().path, root + "/n.md");
		QCOMPARE(window.editor().source(), "mine a.md");
		QTest::ignoreMessage(QtWarningMsg, QRegularExpression("already exists"));
		window.follow(root + "/n.md",
					  fileactions::rename(root + "/n.md", "b.md"));
		QCOMPARE(window.editor().path, root + "/n.md");
		window.follow(root + "/n.md",
					  fileactions::move(root + "/n.md", root + "/sub"));
		window.save();
		QCOMPARE(read(root + "/sub/n.md"), "mine a.md");
		QCOMPARE(read(root + "/b.md"), "b.md");
		named(window, "File › Clear Recent")->trigger();
	}
	void copyAndPaste()
	{
		QTemporaryDir dir;
		const auto root =
		  folderWith(dir, { "a.md", "sub/a.md", "deep/x/y.md", ".hidden" });
		const auto path = [](const fileactions::Outcome& result)
		{ return std::get<QString>(result); };
		QCOMPARE(path(fileactions::copy(root + "/a.md", root + "/sub")),
				 root + "/sub/a copy.md");
		QCOMPARE(path(fileactions::copy(root + "/a.md", root + "/sub")),
				 root + "/sub/a copy 2.md");
		QCOMPARE(read(root + "/sub/a.md"), "sub/a.md");
		QCOMPARE(path(fileactions::copy(root + "/.hidden", root)),
				 root + "/.hidden copy");
		QCOMPARE(path(fileactions::copy(root + "/deep", root + "/sub")),
				 root + "/sub/deep");
		QCOMPARE(read(root + "/sub/deep/x/y.md"), "deep/x/y.md");
		for (const auto inside : { "/deep", "/deep/x" })
			QVERIFY(std::holds_alternative<Failure>(
			  fileactions::copy(root + "/deep", root + inside)));
		QVERIFY(std::holds_alternative<Failure>(
		  fileactions::copy(root + "/gone", root)));
#ifndef Q_OS_WIN
		// A loop of links must not fill the disk.
		QVERIFY(QFile::link(root + "/deep", root + "/deep/loop"));
		const auto twin = path(fileactions::copy(root + "/deep", root));
		QCOMPARE(twin, root + "/deep copy");
		QVERIFY(QFileInfo(twin + "/loop").isSymLink());
#endif

		FolderTree tree(nullptr);
		tree.setFolders({ root });
		tree.reveal(root + "/sub/a.md");
		QSignalSpy moved(&tree, &FolderTree::moved);
		FolderTree::keep({ root + "/a.md" }, false);
		tree.paste(root + "/deep");
		tree.paste(root);
		QCOMPARE(read(root + "/deep/a.md"), "a.md");
		QVERIFY(tree.find(root + "/a copy.md"));
		QCOMPARE(moved.size(), 0);
		// Cutting moves, and never replaces.
		QSignalSpy problems(&tree, &FolderTree::problem);
		FolderTree::keep({ root + "/a.md" }, true);
		tree.paste(root + "/sub");
		QCOMPARE(problems.size(), 1);
		QCOMPARE(read(root + "/sub/a.md"), "sub/a.md");
		QCOMPARE(read(root + "/a.md"), "a.md");
		FolderTree::keep({ root + "/a copy.md" }, true);
		tree.paste(root + "/deep");
		QCOMPARE(moved.size(), 1);
		tree.paste(root + "/deep");
		QCOMPARE(moved.size(), 1);
	}
	void globs_data()
	{
		QTest::addColumn<QString>("pattern");
		QTest::addColumn<QString>("path");
		QTest::addColumn<bool>("matches");
		const auto row = [](const char* pattern, const char* path, bool matches)
		{ QTest::addRow("%s %s", pattern, path) << pattern << path << matches; };
		row("node_modules", "a/node_modules", true);
		row("node_modules/", "node_modules", true);
		row("node_modules", "node_modules2", false);
		row("*.txt", "a/b.TXT", true);
		row("*.txt", "a/b.txt.md", false);
		row("a/*", "a/b", true);
		row("a/*", "a/b/c", false);
		row("a/**", "a/b/c", true);
		row("**/b", "b", true);
		row("**/b/c", "x/y/b/c", true);
		row("/a", "a", true);
		row("/a", "b/a", false);
		row("./a/b", "a/b", true);
		row("{x,y}.md", "y.md", true);
		row("n?te[0-9].md", "note7.md", true);
		row("[!a].md", "a.md", false);
		row("[!a].md", "b.md", true);
		row("a.b", "axb", false);
		row("[", "x", false);
		row("", "x", false);
		row("{a", "{a", true);
	}
	void globs()
	{
		QFETCH(QString, pattern);
		QFETCH(QString, path);
		QFETCH(bool, matches);
		QCOMPARE(Globs({ pattern }).match(path), matches);
	}
	void sortingAndExclusions()
	{
		QTemporaryDir dir;
		const auto root = folderWith(
		  dir, { "note 10.md", "note 2.md", "B.md", "z/in.md", "skip/x.md" });
		const auto age = [&](const QString& name, int days)
		{
			QFile file(root + "/" + name);
			QVERIFY(file.open(QIODevice::ReadWrite));
			QVERIFY(file.setFileTime(QDateTime::currentDateTime().addDays(-days),
									 QFileDevice::FileModificationTime));
		};
		age("note 10.md", 3);
		age("note 2.md", 1);
		age("B.md", 2);
		Window window(true);
		window.show();
		window.openFolder(root);
		auto tree = window.findChild<FolderTree*>();
		const auto top = [&] { return children(tree->topLevelItem(0)); };
		QCOMPARE(
		  top(),
		  QStringList({ "skip", "z", "B.md", "note 2.md", "note 10.md" }));
		tree->find(root + "/z")->setExpanded(true);
		prefer([](Preferences& p) { p.sortDescending = true; });
		QCOMPARE(
		  top(),
		  QStringList({ "z", "skip", "note 10.md", "note 2.md", "B.md" }));
		QVERIFY(tree->find(root + "/z")->isExpanded());
		named(window, "View › Sort Files › By Date Modified")->trigger();
		QCOMPARE(
		  top(),
		  QStringList({ "skip", "z", "note 2.md", "B.md", "note 10.md" }));
		prefer([](Preferences& p) { p.treeExclusions = { "skip", "z/in.md" }; });
		QCOMPARE(top(),
				 QStringList({ "z", "note 2.md", "B.md", "note 10.md" }));
		QCOMPARE(tree->find(root + "/z")->childCount(), 0);
	}
	void outlineColumn()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md" });
		QVERIFY(!writeBytes(root + "/a.md", "# One\n\n## Two\n\n### Three\n"));
		Window window(true);
		window.show();
		window.openFolder(root);
		window.openPath(root + "/a.md");
		auto tree = outlineOf(window);
		QVERIFY(tree && !tree->isVisible());
		auto files = window.findChild<FolderTree*>();
		prefer([](Preferences& p) { p.outlineSide = "right"; });
		const auto outline = named(window, "View › Outline");
		outline->trigger();
		QVERIFY(tree->isVisible() && files->isVisible());
		QVERIFY(tree->mapToGlobal(QPoint()).x() >
				window.editor().mapToGlobal(QPoint()).x());
		window.togglePanel();
		QVERIFY(tree->isVisible() && !files->isVisible());
		outline->trigger();
		QVERIFY(!tree->isVisible());
		outline->trigger();
		window.setSource(true);
		QVERIFY(!tree->isVisible());
		window.setSource(false);
		QVERIFY(tree->isVisible());

		window.editor().jump(int(window.editor().source().indexOf("Three")));
		named(window, "View › Collapse Outline")->trigger();
		const auto first = tree->topLevelItem(0);
		QVERIFY(!first->isExpanded());
		QCOMPARE(tree->currentItem(), first);
		// Typing in a heading builds the outline again but opens nothing.
		window.editor().insertPlainText("x");
		window.updateInfo();
		QVERIFY(!tree->topLevelItem(0)->isExpanded());
		named(window, "View › Expand Outline")->trigger();
		QVERIFY(tree->topLevelItem(0)->isExpanded());
		QCOMPARE(tree->currentItem()->text(0), "xThree");
		window.editor().document()->setModified(false);

		prefer([](Preferences& p) { p.outlineSide = "left"; });
		outline->trigger();
		QVERIFY(tree->isVisible() && !files->isVisible());
		QVERIFY(tree->mapToGlobal(QPoint()).x() <
				window.editor().mapToGlobal(QPoint()).x());
	}
	void wrappedOutline()
	{
		Window window(true);
		window.show();
		window.newDocument();
		window.editor().insertPlainText(
		  "# Short\n\n# " + QStringLiteral("many long words ").repeated(8));
		window.updateInfo();
		named(window, "View › Outline")->trigger();
		auto tree = outlineOf(window);
		const auto height = [&](int row)
		{ return tree->visualItemRect(tree->topLevelItem(row)).height(); };
		QCOMPARE(height(0), height(1));
		prefer([](Preferences& p) { p.wrapOutline = true; });
		QTRY_VERIFY(height(1) > 2 * height(0));
		window.editor().document()->setModified(false);
	}

	void encodings_data()
	{
		QTest::addColumn<QString>("id");
		QTest::addColumn<QString>("text");
		QTest::addColumn<bool>("guessed");
		QTest::newRow("cp1251")
		  << "cp1251"
		  << QString("Съешь же ещё этих мягких французских булок.\n") << true;
		QTest::newRow("koi8r")
		  << "koi8r" << QString("Съешь же ещё этих мягких французских булок.\n")
		  << true;
		QTest::newRow("shiftjis")
		  << "shiftjis"
		  << QString("これは日本語の文章です。カタカナも。\n") << true;
		QTest::newRow("eucjp")
		  << "eucjp" << QString("これは日本語の文章です。カタカナも。\n")
		  << true;
		QTest::newRow("euckr")
		  << "euckr" << QString("이것은 한국어로 쓴 짧은 글입니다.\n") << true;
		QTest::newRow("gb18030")
		  << "gb18030" << QString("这是一个简单的中文文件，我们在这里写字。\n")
		  << true;
		QTest::newRow("big5")
		  << "big5" << QString("這是一個簡單的中文檔案，我們在這裡寫字。\n")
		  << true;
		QTest::newRow("cp1253")
		  << "cp1253" << QString("Καλημέρα κόσμε\n") << false;
		QTest::newRow("windows1250")
		  << "windows1250" << QString("Příliš žluťoučký kůň\n") << false;
		QTest::newRow("cp1255") << "cp1255" << QString("שלום עולם\n") << false;
	}
	void encodings()
	{
		QFETCH(QString, id);
		QFETCH(QString, text);
		QFETCH(bool, guessed);
		const auto choice = encodings::find(id);
		if (!choice)
			QSKIP("This Qt has no such codec.");
		TextFile file;
		file.text = text;
		encodings::assign(file, *choice);
		QVERIFY(file.encodable());
		const auto bytes = file.encoded();
		QVERIFY(bytes != text.toUtf8());
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, bytes));
		Window window(true);
		window.openPath(path);
		QCOMPARE(window.editor().source() == text, guessed);
		// However it was read, saving gives the same bytes.
		window.save();
		QCOMPARE(read(path), bytes);
		QVERIFY(window.reopen(id));
		QCOMPARE(window.editor().source(), text);
		QCOMPARE(encodings::of(window.editor().saved).id, id);
		window.editor().jump(0);
		window.editor().insertPlainText("x");
		window.save();
		QCOMPARE(read(path), "x" + bytes);
		// A character without a code needs an answer.
		window.editor().insertPlainText("🎉");
		auto seen = answer(&window, { QMessageBox::Cancel });
		window.save();
		QCOMPARE(*seen, id == "gb18030" ? 0 : 1);
		if (id != "gb18030")
		{
			QCOMPARE(read(path), "x" + bytes);
			seen = answer(&window, { QMessageBox::Save });
			window.save();
			QCOMPARE(read(path), ("x🎉" + text).toUtf8());
			QCOMPARE(encodings::of(window.editor().saved).id, "utf8");
		}
	}
	void latinStaysWestern()
	{
		for (const auto& sample :
			 { "Hyvää päivää, tämä on tekstiä yöstä.\n",
			   "Ça été déjà fait à l'école, où êtes-vous ?\n",
			   "Ärger über größere Bäche: ÄÖÜ äöü ß\n",
			   "¿Dónde está el niño? ¡Allí! Años, señal.\n",
			   "ÅÄÖ åäö ÅÄÖ åäö\n" })
		{
			const auto bytes = QString::fromUtf8(sample).toLatin1();
			QVERIFY2(!encodings::guess(bytes), sample);
		}
	}
	void encodingChoices()
	{
		if (!encodings::find("cp1251"))
			QSKIP("This Qt has no such codec.");
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		const auto text = QString("naïve\n");
		QVERIFY(!writeBytes(path, text.toUtf8()));
		Window window(true);
		window.openPath(path);
		QVERIFY(window.saveEncoded("utf16le"));
		QCOMPARE(read(path).first(4), QByteArray::fromHex("fffe6e00"));
		QVERIFY(window.saveEncoded("utf8bom"));
		QCOMPARE(read(path), "\xef\xbb\xbf" + text.toUtf8());
		QVERIFY(window.saveEncoded("cp1252"));
		QCOMPARE(read(path), text.toLatin1());
		QTest::ignoreMessage(QtWarningMsg,
							 QRegularExpression("without losing text"));
		QVERIFY(!window.reopen("utf8"));
		QCOMPARE(window.editor().source(), text);
		QTest::ignoreMessage(QtWarningMsg, QRegularExpression("no code"));
		QVERIFY(!window.saveEncoded("ascii"));
		QCOMPARE(read(path), text.toLatin1());
		QCOMPARE(encodings::of(window.editor().saved).id, "cp1252");
		QVERIFY(!window.saveEncoded("nonsense"));
		// Another program changes the file. It is read like before.
		QVERIFY(!writeBytes(path, "\xe4\xe5\n"));
		window.reopen("cp1251");
		const auto cyrillic = QString("де\n");
		QCOMPARE(window.editor().source(), cyrillic);
		QVERIFY(!writeBytes(path, "\xe5\xe4\xe4\n"));
		window.checkDisk();
		QCOMPARE(window.editor().source(), "едд\n");
		// Unless it is Unicode now.
		QVERIFY(!writeBytes(path, "ä\n"));
		window.checkDisk();
		QCOMPARE(window.editor().source(), "ä\n");
		// UTF-16 without a mark stays without one.
		const auto plain = QByteArray::fromHex("61000a00");
		QVERIFY(!writeBytes(path, plain));
		QVERIFY(window.reopen("UTF-16 LE"));
		QCOMPARE(window.editor().source(), "a\n");
		window.save();
		QCOMPARE(read(path), plain);
		window.checkDisk();
		QCOMPARE(window.editor().disk, Editor::Disk::Same);
		QVERIFY(!window.editor().document()->isModified());
		// Reopening asks before it drops changes.
		window.editor().insertPlainText("mine");
		auto seen = answer(&window, { QMessageBox::Cancel });
		QVERIFY(!window.reopen("utf16le"));
		QCOMPARE(*seen, 1);
		QCOMPARE(window.editor().source(), "minea\n");
		window.editor().document()->setModified(false);
	}
	void encodingDefaults()
	{
		if (!encodings::find("cp1251"))
			QSKIP("This Qt has no such codec.");
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		prefer(
		  [](Preferences& p)
		  {
			  p.defaultEncoding = "cp1251";
			  p.defaultLineEnding = "crlf";
			  p.guessEncoding = false;
		  });
		const auto greek = QByteArray("\xca\xe1\xeb");
		QVERIFY(!writeBytes(path, greek));
		Window window(true);
		window.openPath(path);
		QCOMPARE(encodings::of(window.editor().saved).id, "cp1251");
		QCOMPARE(window.editor().file().encoded(), greek);
		// Text that is valid UTF-8 is not read as anything else.
		QVERIFY(!writeBytes(dir.filePath("u.md"), "Привет"));
		window.openPath(dir.filePath("u.md"));
		QCOMPARE(window.editor().source(), "Привет");
		QVERIFY(!writeBytes(dir.filePath("a.md"), "plain"));
		window.openPath(dir.filePath("a.md"));
		QCOMPARE(encodings::of(window.editor().saved).id, "cp1251");
		window.newDocument();
		window.editor().insertPlainText("Да\nНет");
		QCOMPARE(window.editor().file().encoded(),
				 QByteArray("\xc4\xe0\r\n\xcd\xe5\xf2"));
		window.editor().document()->setModified(false);
	}
	void trailingLines()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, "a\n\n\n"));
		Window window(true);
		window.openPath(path);
		window.save();
		QCOMPARE(read(path), "a\n\n\n");
		prefer([](Preferences& p) { p.trailingNewline = 1; });
		window.save();
		QCOMPARE(read(path), "a\n");
		// The cursor may stand in the empty lines, so the editor keeps them.
		QCOMPARE(window.editor().source(), "a\n\n\n");
		QVERIFY(!window.editor().document()->isModified());
		window.save();
		window.checkDisk();
		QVERIFY(!window.editor().document()->isModified());
		prefer([](Preferences& p) { p.trailingNewline = 0; });
		window.save();
		QCOMPARE(read(path), "a");
		TextFile empty;
		prefer([](Preferences& p) { p.trailingNewline = 1; });
		Window::fitTrailingLines(empty);
		QCOMPARE(empty.encoded(), "");
		// Mixed line endings above stay.
		QVERIFY(!writeBytes(path, "a\r\nb\nc\n\n"));
		window.reopen({});
		window.save();
		QCOMPARE(read(path), "a\r\nb\nc\n");
	}
	void draftsKeepTheEncoding()
	{
		if (!encodings::find("koi8r"))
			QSKIP("This Qt has no such codec.");
		QTemporaryDir dir;
		{
			Recovery old(dir.path());
			Draft draft;
			draft.id = "named";
			draft.file.text = "текст";
			encodings::assign(draft.file, *encodings::find("koi8r"));
			old.save(draft);
			old.wait();
		}
		// A draft of an older version has no codec.
		QVERIFY(QDir(dir.path()).mkpath("older"));
		QVERIFY(!writeBytes(dir.filePath("older/x.draft"),
							"{\"version\":1,\"name\":\"n\",\"encoding\":3}\nä"));
		Recovery now(dir.path());
		int found = 0;
		for (const auto& draft : now.abandoned())
		{
			++found;
			if (draft.id == "named")
				QCOMPARE(encodings::of(draft.file).id, "koi8r");
			else
			{
				QCOMPARE(draft.file.encoding, TextFile::Western);
				QCOMPARE(draft.file.encoded(), "\xe4");
			}
		}
		QCOMPARE(found, 2);
	}

	void foldsAndScroll()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md" });
		QByteArray text;
		for (int i = 0; i < 60; ++i)
			text += "# Heading " + QByteArray::number(i) + "\n\nBody\n\n";
		QVERIFY(!writeBytes(root + "/a.md", text));
		QVERIFY(!writeBytes(root + "/b.md", text));
		QJsonObject state;
		QList<int> folds;
		int place = 0;
		{
			Window window(true);
			window.show();
			for (const auto name : { "/a.md", "/b.md" })
			{
				window.openPath(root + name);
				window.editor().jump(2);
				window.editor().toggleFold();
				window.editor().jump(
				  int(window.editor().source().indexOf("Heading 3\n")));
				window.editor().toggleFold();
				folds = window.editor().foldedLines();
				QCOMPARE(folds, QList<int>({ 0, 12 }));
				QTest::qWait(50);
				window.editor().verticalScrollBar()->setValue(900);
				place = window.editor().verticalScrollBar()->value();
				QCOMPARE(place, 900);
			}
			state = window.session();
		}
		Window window(true);
		window.restoreSession(state);
		window.show();
		QTRY_COMPARE(window.editor().verticalScrollBar()->value(), place);
		QCOMPARE(window.editor().foldedLines(), folds);
		// A page that was not looked at yet keeps its place in the session.
		QCOMPARE(window.session()
				   .value("tabs")
				   .toArray()
				   .first()
				   .toObject()
				   .value("scroll")
				   .toInt(),
				 place);
		window.stepTab(-1);
		QCOMPARE(window.editor().name(), "a.md");
		QTRY_COMPARE(window.editor().verticalScrollBar()->value(), place);
		QCOMPARE(window.editor().foldedLines(), folds);
		window.stepTab(1);
		window.editor().verticalScrollBar()->setValue(100);
		window.stepTab(1);
		window.stepTab(1);
		QTest::qWait(20);
		QCOMPARE(window.editor().verticalScrollBar()->value(), 100);
	}
	void sessionKeepsTheEncoding()
	{
		if (!encodings::find("cp1253"))
			QSKIP("This Qt has no such codec.");
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md" });
		QVERIFY(!writeBytes(root + "/a.md", "\xca\xe1\xeb\n"));
		QJsonObject state;
		{
			Window window(true);
			window.openPath(root + "/a.md");
			QVERIFY(window.reopen("cp1253"));
			state = window.session();
		}
		Window later(true);
		later.restoreSession(state);
		QCOMPARE(later.editor().source(), "Καλ\n");
		QCOMPARE(encodings::of(later.editor().saved).id, "cp1253");
	}
	void startingUp()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md" });
		const QJsonObject last{
			{ "folders", QJsonArray{ root } },
			{ "tabs", QJsonArray{ QJsonObject{ { "path", root + "/a.md" } } } }
		};
		const auto begins =
		  [&](const QString& how, const QString& name, int folders)
		{
			prefer(
			  [&](Preferences& p)
			  {
				  p.startUp = how;
				  p.startFolder = root;
			  });
			Window window(true);
			window.newDocument();
			window.startUp(last);
			QCOMPARE(window.editor().name(), name);
			QCOMPARE(window.findChild<FolderTree*>()->folders().size(),
					 folders);
		};
		begins("restore", "a.md", 1);
		begins("blank", "Untitled", 0);
		begins("folder", "Untitled", 1);
		begins("lastFolder", "Untitled", 1);
		// The setting of older versions still counts.
		PreferenceStore::instance().set({}, false);
		QSettings().setValue("restoreSession", false);
		PreferenceStore::instance().load();
		QCOMPARE(preferences().startUp, "blank");
		{
			Window window;
			window.startUp();
		}
		QCOMPARE(preferences().startUp, "blank");
	}
	void openModes()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "c.md", "f/x.md" });
		Window window(true);
		window.newDocument();
		prefer(
		  [](Preferences& p)
		  {
			  p.openMode = "read";
			  p.filesInNewWindow = true;
			  p.foldersInNewWindow = true;
		  });
		// An empty window takes the first note.
		window.openOutside(root + "/a.md");
		QCOMPARE(window.editor().name(), "a.md");
		QVERIFY(window.editor().isReadOnly());
		window.openOutside(root + "/b.md");
		QCOMPARE(window.findChildren<Window*>().size(), 1);
		QCOMPARE(window.findChildren<Window*>().first()->editor().name(),
				 "b.md");
		window.openOutside(root + "/a.md");
		QCOMPARE(window.findChildren<Window*>().size(), 1);
		window.openOutside(root + "/f");
		QCOMPARE(window.findChildren<Window*>().size(), 1);
		window.openOutside(root);
		QCOMPARE(window.findChildren<Window*>().size(), 2);
		QTest::ignoreMessage(QtWarningMsg,
							 QRegularExpression("local text document"));
		window.openOutside(root + "/none.md");
		QCOMPARE(window.findChildren<Window*>().size(), 2);
		window.newDocument();
		QVERIFY(!window.editor().isReadOnly());
	}
	void commandLine()
	{
		const auto parse = [](const QStringList& arguments)
		{
			QCommandLineParser parser;
			Launch::describe(parser);
			if (!parser.parse(QStringList("marketta") + arguments))
				qWarning().noquote() << parser.errorText();
			return Launch::from(parser);
		};
		const auto all = parse({ "-n",
								 "--safe",
								 "--disable-spellcheck",
								 "--verbose",
								 "--user-data-dir",
								 "/tmp/x",
								 "a.md" });
		QVERIFY(all.newWindow && all.safe && all.noSpelling && all.verbose);
		QCOMPARE(all.recoveryFolder(),
				 QFileInfo("/tmp/x").absoluteFilePath() + "/recovery");
		QCOMPARE(all.paths, QStringList("a.md"));
		QVERIFY(!parse({}).newWindow);

		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md" });
		Window window(true);
		window.show();
		window.newDocument();
		parse({ "--read-only",
				root + "/a.md",
				root + "/new.md",
				root + "/other.md",
				root + "/new.md" })
		  .open(window);
		QCOMPARE(names(window),
				 QStringList({ "a.md", "new.md", "other.md" }));
		QVERIFY(window.pages().first()->isReadOnly());
		auto& page = window.editor();
		QVERIFY(!page.isReadOnly() && !page.document()->isModified());
		QVERIFY(!QFileInfo::exists(root + "/other.md"));
		page.insertPlainText("text");
		window.save();
		QCOMPARE(read(root + "/other.md"), "text");
		QCOMPARE(page.path, root + "/other.md");

		QSettings().setValue("shortcuts/Format › Strong", "Ctrl+Alt+9");
		{
			Window changed;
			QCOMPARE(named(changed, "Format › Strong")->shortcut(),
					 QKeySequence("Ctrl+Alt+9"));
		}
		Launch safe;
		safe.safe = safe.noSpelling = true;
		safe.prepare();
		Window usual;
		QCOMPARE(named(usual, "Format › Strong")->shortcut(),
				 QKeySequence("Ctrl+B"));
		QVERIFY(!named(usual, "Edit › Check Spelling"));
		QCOMPARE(named(usual, "View › Read Only")->shortcut(),
				 QKeySequence("Ctrl+Meta+R"));
	}
	void pandocJobs()
	{
#ifndef Q_OS_UNIX
		QSKIP("The stand-in for pandoc is a shell script.");
#endif
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "in $(x).html" });
		const auto script = [&](const QByteArray& body)
		{
			const auto path = root + "/bin/pandoc";
			QDir(root).mkpath("bin");
			QFile file(path);
			if (!file.open(QIODevice::WriteOnly) ||
				file.write("#!/bin/sh\n" + body) < 0)
				qFatal("The test folder is not writable.");
			file.close();
			file.setPermissions(QFile::ReadOwner | QFile::WriteOwner |
								QFile::ExeOwner);
		};
		const auto before = qgetenv("PATH");
		const auto restore =
		  qScopeGuard([&] { qputenv("PATH", before); });
		qputenv("PATH", QFile::encodeName(root + "/bin:") + before);
		script("for last; do :; done\ncat \"$last\"\nprintf '\\n# Heading'\n");
		QCOMPARE(pandoc::program(), root + "/bin/pandoc");
		Window window(true);
		window.show();
		window.newDocument();
		const auto item = named(window, "File › Import");
		const auto target =
		  named(window, "File › Convert with Pandoc › Word");
		QVERIFY(item && target);
		QVERIFY(!item->isVisible() && !item->isEnabled() &&
				!target->isEnabled());
		prefer([](Preferences& p) { p.pandoc = true; });
		QVERIFY(item->isVisible() && item->isEnabled() && target->isEnabled());
		window.importNote(root + "/in $(x).html");
		QTRY_COMPARE(window.editor().source(), "in $(x).html\n# Heading");
		auto& page = window.editor();
		QCOMPARE(page.name(), "in $(x).md");
		QVERIFY(page.path.isEmpty() && page.document()->isModified());
		// Conversion gets the text as typed and writes one complete file.
		script("for a; do case \"$a\" in --output=*) out=\"${a#--output=}\";; "
			   "esac; done\n{ echo \"$@\"; cat; } > \"$out\"\n");
		const auto& word = pandoc::formats().first();
		const auto to = root + "/out.docx";
		window.convertNote(word, to);
		QTRY_VERIFY(read(to).endsWith("in $(x).html\n# Heading"));
		QVERIFY(read(to).contains("--to=docx"));
		QVERIFY(read(to).contains("--lua-filter="));
		script("echo 'line 3 is odd' >&2\nexit 4\n");
		QTest::ignoreMessage(QtWarningMsg,
							 QRegularExpression("line 3 is odd"));
		QVERIFY(QFile::remove(to));
		window.convertNote(word, to);
		QTRY_VERIFY(window.findChildren<QProcess*>().isEmpty());
		QVERIFY(!QFileInfo::exists(to));
		pandoc::Result result;
		pandoc::run(&window,
					"Test",
					{ root + "/missing", {}, {}, {} },
					[&](const pandoc::Result& r) { result = r; });
		QTRY_VERIFY(result.problem.contains("could not be started"));
		page.document()->setModified(false);
	}
	void openRequests()
	{
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md", "b.md", "c.md", "d.md" });
		const auto ask = [&](const QString& name)
		{
			QFileOpenEvent event(root + "/" + name);
			QCoreApplication::sendEvent(qApp, &event);
		};
		OpenRequests requests(*qApp);
		// Asked before there is a window.
		ask("a.md");
		Window window(true);
		window.newDocument();
		window.show();
		QCoreApplication::processEvents();
		QCOMPARE(window.editor().path, QString{});
		requests.begin(window);
		QCOMPARE(names(window), QStringList{ "a.md" });
		// Later ones become tabs. One that is open already is shown again.
		ask("b.md");
		ask("c.md");
		QTRY_COMPARE(names(window), QStringList({ "a.md", "b.md", "c.md" }));
		ask("a.md");
		QTRY_COMPARE(window.editor().name(), "a.md");
		QCOMPARE(window.pages().size(), 3);
		// They wait for a dialog.
		{
			QMessageBox box(&window);
			box.setModal(true);
			box.show();
			QTRY_COMPARE(QApplication::activeModalWidget(), &box);
			ask("d.md");
			QTest::qWait(300);
			QCOMPARE(window.pages().size(), 3);
		}
		QTRY_COMPARE(window.editor().name(), "d.md");
	}
	void markdownDefault()
	{
		const auto usual = MarkdownHandler::instance();
		const auto restore = qScopeGuard(
		  [&]
		  {
			  MarkdownHandler::instance() = usual;
			  QSettings().remove("askedForMarkdown");
		  });
		// A test never registers itself, and has no such command.
		QVERIFY(!usual.available());
		const QString command = "File › Make Default for Markdown Files";
		{
			Window window(true);
			QVERIFY(!named(window, command));
			window.offerMarkdown();
			QVERIFY(!QSettings().contains("askedForMarkdown"));
		}
		bool chosen = false, works = true;
		int calls = 0;
		MarkdownHandler::instance() = {
			[] { return true; },
			[&] { return chosen; },
			[&](const std::function<void(bool)>& done)
			{
				++calls;
				chosen = works;
				done(works);
			}
		};
		Window window(true);
		window.show();
		QStringList seen;
		QMessageBox::ButtonRole press = QMessageBox::RejectRole;
		QTimer timer;
		connect(&timer,
				&QTimer::timeout,
				&window,
				[&]
				{
					const auto box = qobject_cast<QMessageBox*>(
					  QApplication::activeModalWidget());
					if (!box)
						return;
					seen.append(box->text());
					for (const auto button : box->buttons())
						if (box->buttonRole(button) == press ||
							box->buttons().size() == 1)
						{
							button->click();
							return;
						}
				});
		timer.start(10);
		const QString question = "Open Markdown files with Marketta?";
		window.offerMarkdown();
		QCOMPARE(seen, QStringList{ question });
		QCOMPARE(calls, 0);
		// Never again, also after No.
		window.offerMarkdown();
		QCOMPARE(seen.size(), 1);
		// The menu still does it, and says so.
		QVERIFY(named(window, command));
		named(window, command)->trigger();
		QCOMPARE(calls, 1);
		QTRY_COMPARE(seen.size(), 2);
		QCOMPARE(seen.last(), "Markdown files now open with Marketta.");
		// No question when the app is the default already.
		QSettings().remove("askedForMarkdown");
		window.offerMarkdown();
		QCOMPARE(seen.size(), 2);
		QVERIFY(!QSettings().contains("askedForMarkdown"));
		// Yes changes it without another message.
		chosen = false;
		press = QMessageBox::AcceptRole;
		window.offerMarkdown();
		QCOMPARE(calls, 2);
		QCOMPARE(seen.size(), 3);
		// A refusal by the system is reported.
		chosen = works = false;
		QSettings().remove("askedForMarkdown");
		// Isolated windows print errors instead of showing them.
		QTest::ignoreMessage(QtWarningMsg,
							 QRegularExpression("did not change"));
		window.offerMarkdown();
		QCOMPARE(calls, 3);
		QCOMPARE(seen.size(), 4);
	}
	void statistics()
	{
		const auto count = [](const QString& text)
		{ return md::details(text).paragraphs; };
		QCOMPARE(count({}), 0);
		QCOMPARE(count("a\nb\n\n\nc"), 2);
		QCOMPARE(count("```\na\n\nb\n```\n\nc"), 2);
		QCOMPARE(count("---\ntitle: x\n---\n\na"), 1);
		QCOMPARE(md::details("a b\n\tc").solid, 3);
		QTemporaryDir dir;
		const auto root = folderWith(dir, { "a.md" });
		Window window(true);
		window.show();
		window.openPath(root + "/a.md");
		named(window, "View › Word Count")->trigger();
		const auto menu = window.findChild<QMenu*>("statistics");
		QVERIFY(menu);
		QStringList rows;
		for (const auto action : menu->actions())
			rows.append(action->text());
		QVERIFY(rows.contains("1 paragraph"));
		QVERIFY(rows.contains("4 characters without spaces"));
		QVERIFY(rows.last().startsWith("Modified "));
		menu->close();
	}
};
QTEST_MAIN(FilesTests)
#include "files_tests.moc"
