#include "fileactions.h"
#include "window.h"
#include <QTemporaryDir>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

class FolderTests final : public QObject
{
	Q_OBJECT
	static QByteArray read(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
	}
	static bool failed(const fileactions::Outcome& result)
	{
		return std::holds_alternative<Failure>(result);
	}

  private slots:
	void actions()
	{
		QTemporaryDir dir;
		const auto root = QFileInfo(dir.path()).canonicalFilePath();
		const auto note = fileactions::createNote(root, "one");
		QCOMPARE(std::get<QString>(note), root + "/one.md");
		QVERIFY(failed(fileactions::createNote(root, "one.md")));
		for (const auto& bad : { "", "  ", "..", "a/b", "a\\b", "a\nb" })
		{
			QVERIFY2(failed(fileactions::createNote(root, bad)), bad);
			QVERIFY2(failed(fileactions::createFolder(root, bad)), bad);
			QVERIFY2(failed(fileactions::rename(root + "/one.md", bad)), bad);
		}
		QVERIFY(!failed(fileactions::createFolder(root, "sub")));
		QVERIFY(failed(fileactions::createFolder(root, "sub")));
		QVERIFY(!writeBytes(root + "/two.md", "two"));
		QVERIFY(!writeBytes(root + "/sub/two.md", "inner"));
		// Nothing is ever replaced.
		QVERIFY(failed(fileactions::rename(root + "/one.md", "two.md")));
		QVERIFY(failed(fileactions::rename(root + "/one.md", "sub")));
		QVERIFY(failed(fileactions::move(root + "/two.md", root + "/sub")));
		QCOMPARE(read(root + "/two.md"), "two");
		QCOMPARE(read(root + "/sub/two.md"), "inner");
		QVERIFY(failed(fileactions::move(root + "/sub", root + "/sub")));
		QVERIFY(!failed(fileactions::createFolder(root + "/sub", "deep")));
		QVERIFY(failed(fileactions::move(root + "/sub", root + "/sub/deep")));
		QVERIFY(
		  failed(fileactions::move(root + "/sub/deep", root + "/two.md")));
		QCOMPARE(
		  std::get<QString>(fileactions::move(root + "/one.md", root + "/sub")),
		  root + "/sub/one.md");
		QVERIFY(failed(fileactions::rename(root + "/gone.md", "x.md")));
		QCOMPARE(fileactions::relocated("/a/b/c", "/a/b", "/d").value(),
				 "/d/c");
		QVERIFY(!fileactions::relocated("/a/bc", "/a/b", "/d"));
	}
	void tree()
	{
		QTemporaryDir one, two;
		QVERIFY(QDir(one.path()).mkpath("sub"));
		QVERIFY(!writeBytes(one.filePath("a.md"), "a"));
		QVERIFY(!writeBytes(one.filePath("b.png"), "b"));
		QVERIFY(!writeBytes(one.filePath("sub/c.md"), "c"));
		FolderTree tree(nullptr);
		tree.setFolders({ one.path(), two.path(), one.path(), "/missing" });
		QCOMPARE(tree.folders(), QStringList({ one.path(), two.path() }));
		const auto top = tree.topLevelItem(0);
		QCOMPARE(top->childCount(), 2);
		QCOMPARE(top->child(0)->text(0), "sub");
		QCOMPARE(top->child(1)->text(0), "a.md");
		QCOMPARE(top->child(0)->childCount(), 0);
		top->child(0)->setExpanded(true);
		QVERIFY(tree.find(one.filePath("sub/c.md")));
		// Changes on disk show up and keep what is open.
		QVERIFY(!writeBytes(one.filePath("d.md"), "d"));
		QTRY_VERIFY_WITH_TIMEOUT(tree.find(one.filePath("d.md")), 5000);
		QVERIFY(tree.find(one.filePath("sub"))->isExpanded());
		QVERIFY(tree.find(one.filePath("sub/c.md")));
		QSignalSpy moved(&tree, &FolderTree::moved);
		tree.moveInto({ one.filePath("a.md"), one.filePath("d.md") },
					  two.path());
		QCOMPARE(moved.size(), 2);
		QVERIFY(tree.find(two.filePath("a.md")));
		QVERIFY(!tree.find(one.filePath("a.md")));
		QSignalSpy problems(&tree, &FolderTree::problem);
		QVERIFY(!writeBytes(one.filePath("a.md"), "other"));
		tree.moveInto({ one.filePath("a.md") }, two.path());
		QCOMPARE(problems.size(), 1);
		QCOMPARE(read(two.filePath("a.md")), "a");
	}
	void openNotesFollow()
	{
		QTemporaryDir dir;
		const auto root = QFileInfo(dir.path()).canonicalFilePath();
		QVERIFY(QDir(root).mkpath("old"));
		QVERIFY(!writeBytes(root + "/old/a.md", "a"));
		Window window(true);
		window.show();
		window.openFolder(root);
		window.openPath(root + "/old/a.md");
		auto& e = window.editor();
		e.insertPlainText("mine ");
		const auto result = fileactions::rename(root + "/old", "new");
		window.relocate(root + "/old", std::get<QString>(result));
		QCOMPARE(e.path, root + "/new/a.md");
		QTest::qWait(400);
		QVERIFY(window.findChild<QWidget*>("notice")->isHidden());
		window.save();
		QCOMPARE(read(root + "/new/a.md"), "mine a");
		QVERIFY(!QFileInfo::exists(root + "/old"));
	}
	void trashedNotes()
	{
		QTemporaryDir dir;
		const auto root = QFileInfo(dir.path()).canonicalFilePath();
		QVERIFY(!writeBytes(root + "/a.md", "a"));
		QVERIFY(!writeBytes(root + "/b.md", "b"));
		Window window(true);
		window.show();
		window.openPath(root + "/a.md");
		window.openPath(root + "/b.md");
		window.editor().insertPlainText("mine ");
		// Stands in for the Trash, which tests must not fill.
		QVERIFY(QFile::remove(root + "/a.md"));
		QVERIFY(QFile::remove(root + "/b.md"));
		window.leaveTrashed(root + "/a.md");
		window.leaveTrashed(root + "/b.md");
		QCOMPARE(window.findChild<QTabWidget*>()->count(), 1);
		QCOMPARE(window.editor().source(), "mine b");
		QVERIFY(!window.findChild<QWidget*>("notice")->isHidden());
		window.editor().document()->setModified(false);
		window.leaveTrashed(root + "/b.md");
		QVERIFY(window.isVisible());
		QVERIFY(window.editor().source().isEmpty());
	}
	void severalFolders()
	{
		QTemporaryDir one, two;
		QVERIFY(QDir(two.path()).mkpath("deep"));
		QVERIFY(!writeBytes(one.filePath("a.md"), "x"));
		QVERIFY(!writeBytes(two.filePath("deep/b.md"), "find the needle"));
		QJsonObject state;
		{
			Window window(true);
			window.show();
			window.openFolder(one.path());
			window.addFolder(two.path());
			auto search = window.findChild<QLineEdit*>("searchQuery");
			QVERIFY(search);
			for (const auto action : window.commands())
				if (action->property("command") == "Edit › Search Files")
					action->trigger();
			search->setText("needle");
			auto list = window.findChild<QTreeWidget*>("searchResults");
			QTRY_COMPARE(list->topLevelItemCount(), 1);
			QCOMPARE(list->topLevelItem(0)->text(0), "b.md");
			state = window.session();
		}
		Window later(true);
		later.restoreSession(state);
		QCOMPARE(later.findChild<FolderTree*>()->folders().size(), 2);
	}
};
QTEST_MAIN(FolderTests)
#include "folder_tests.moc"
