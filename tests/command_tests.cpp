#include "picker.h"
#include "window.h"
#include <QClipboard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest/QTest>

class CommandTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;
	static QAction* named(const Window& window, const QString& name)
	{
		for (const auto action : window.commands())
			if (action->property("command").toString() == name)
				return action;
		return nullptr;
	}

  private slots:
	void initTestCase()
	{
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Commands");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
		QVERIFY(QSettings().fileName().startsWith(profile.path()));
	}
	void defaultsAreUnique()
	{
		Window window(true);
		QStringList names;
		for (const auto action : window.commands())
		{
			const auto name = action->property("command").toString();
			QVERIFY2(!names.contains(name), qPrintable(name));
			names.append(name);
			for (const auto& keys : action->shortcuts())
				if (const auto owner = window.shortcutOwner(keys, action))
					QFAIL(qPrintable(name + " and " +
									 owner->property("command").toString()));
		}
		QVERIFY(names.size() > 100);
		QVERIFY(names.contains("Paragraph › Heading 1"));
		QVERIFY(names.contains("File › Export › PDF"));
	}
	void changedShortcuts()
	{
		{
			Window window;
			auto fold = named(window, "View › Fold All Sections");
			auto bold = named(window, "Format › Strong");
			QVERIFY(fold && bold);
			const QKeySequence keys("Ctrl+B");
			QCOMPARE(window.shortcutOwner(keys, fold), bold);
			QVERIFY(!window.shortcutOwner(keys, bold));
			QVERIFY(window.shortcutOwner(QKeySequence("Ctrl+B, X"), fold));
			QVERIFY(!window.shortcutOwner(QKeySequence(), fold));
			window.setShortcut(*bold, {});
			window.setShortcut(*fold, { keys });
			auto& child = window.newWindow();
			QCOMPARE(named(child, "View › Fold All Sections")->shortcut(),
					 keys);
			QVERIFY(window.close());
		}
		Window later;
		auto bold = named(later, "Format › Strong");
		QVERIFY(bold->shortcuts().isEmpty());
		QCOMPARE(named(later, "View › Fold All Sections")->shortcut(),
				 QKeySequence("Ctrl+B"));
		later.setShortcut(*named(later, "View › Fold All Sections"), {});
		later.setShortcut(*bold, { QKeySequence("Ctrl+B") });
		QVERIFY(!QSettings().contains("shortcuts/Format › Strong"));
		auto fresh = named(later, "File › New");
		QCOMPARE(fresh->shortcuts().size(), 2);
	}
	void matching()
	{
		QVERIFY(Picker::score("Heading 1", "head") >
				Picker::score("Subheading", "head"));
		QVERIFY(Picker::score("Heading 1", "hd1") > 0);
		QVERIFY(Picker::score("Heading 1", "xyz") < 0);
		QVERIFY(Picker::score("a.md", "a") >
				Picker::score("a long name.md", "a"));
	}
	void palette()
	{
		Window window(true);
		window.show();
		window.newDocument();
		window.editor().insertPlainText("text");
		window.showCommands();
		auto picker = window.findChild<Picker*>();
		QVERIFY(picker);
		auto query = picker->findChild<QLineEdit*>();
		QTest::keyClicks(query, "heading 2");
		QTest::keyClick(query, Qt::Key_Return);
		QCOMPARE(window.editor().source(), "## text");
	}
	void openByName()
	{
		QTemporaryDir dir;
		QVERIFY(QDir(dir.path()).mkpath("deep/er"));
		QVERIFY(QDir(dir.path()).mkpath("node_modules"));
		for (const auto& name : { "one.md",
								  "deep/two.md",
								  "deep/er/three.txt",
								  "deep/no.png",
								  "node_modules/readme.md" })
			QVERIFY(!writeBytes(dir.filePath(name), "x"));
		const auto notes = Window::notesIn({ dir.path() }, 100);
		QCOMPARE(notes.size(), 3);
		QVERIFY(notes.first().endsWith("one.md"));
		QCOMPARE(Window::notesIn({ dir.path() }, 2).size(), 2);
		Window window(true);
		window.show();
		window.openPath(dir.filePath("one.md"));
		window.quickOpen();
		auto picker = window.findChild<Picker*>();
		QVERIFY(picker);
		auto query = picker->findChild<QLineEdit*>();
		QTest::keyClicks(query, "three");
		QTest::keyClick(query, Qt::Key_Return);
		QCOMPARE(window.editor().name(), "three.txt");
	}
	void copyTypes()
	{
		Editor e(nullptr);
		e.setPlainText("# T\n\n- **a** [b](c)");
		e.selectAll();
		e.copyPlain();
		const auto plain = QApplication::clipboard()->text();
		QVERIFY(plain.contains("a b"));
		QVERIFY(!plain.contains('*') && !plain.contains('#'));
		e.copyStyled(false);
		QCOMPARE(QApplication::clipboard()->text(), e.source());
		e.copyStyled(true);
		QVERIFY(
		  QApplication::clipboard()->text().contains("<strong>a</strong>"));
	}
	void readOnlyReading()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("a.md");
		QVERIFY(!writeBytes(path, "**bold** word\n"));
		Window window(true);
		window.show();
		window.openPath(path);
		window.setReadOnly(true);
		auto& e = window.editor();
		QTest::keyClicks(&e, "x");
		e.wrap("*", "*");
		QCOMPARE(e.source(), "**bold** word\n");
		// The cursor does not bring back the markup of its line.
		e.jump(3);
		const auto formats = e.document()->firstBlock().layout()->formats();
		QVERIFY(!formats.isEmpty());
		QCOMPARE(formats.first().format.foreground().color().alpha(), 0);
		window.showFind(false);
		for (auto line : window.findChildren<QLineEdit*>())
			if (line->placeholderText() == "Find")
				line->setText("word");
		window.findText();
		QCOMPARE(e.textCursor().selectedText(), "word");
	}
	void exportStyle()
	{
		Editor e(nullptr);
		e.setPlainText("x");
		Editor::exportStyle = "p{color:red}</style><script>";
		const auto page = e.html(true);
		QVERIFY(page.contains("p{color:red}"));
		QVERIFY(!page.contains("</style><script>"));
		QVERIFY(!e.html(false).contains("color:red"));
		Editor::exportStyle.clear();
	}
};
QTEST_MAIN(CommandTests)
#include "command_tests.moc"
