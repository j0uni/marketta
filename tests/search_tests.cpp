#include "foldersearch.h"
#include "preferences.h"
#include "searchpane.h"
#include "window.h"
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>
#include <limits>

class SearchTests final : public QObject
{
	Q_OBJECT
	static constexpr int all = std::numeric_limits<int>::max();
	static QStringList matches(const QString& text, const SearchQuery& query)
	{
		QStringList result;
		for (const auto& hit : findAll(text, query, all, 10000).hits)
			result.append(text.mid(hit.start, hit.length));
		return result;
	}
	struct Found
	{
		QList<FileHits> files;
		FolderSummary summary;
		QStringList names() const
		{
			QStringList result;
			for (const auto& file : files)
				result.append(file.name);
			result.sort();
			return result;
		}
	};
	static Found run(const FolderQuery& query)
	{
		Found result;
		FolderSearch search(nullptr);
		connect(&search,
				&FolderSearch::found,
				&search,
				[&](const QList<FileHits>& files) { result.files += files; });
		connect(&search,
				&FolderSearch::finished,
				&search,
				[&](const FolderSummary& summary)
				{ result.summary = summary; });
		search.start(query);
		[&] { QTRY_VERIFY_WITH_TIMEOUT(result.summary.finished, 20000); }();
		return result;
	}
	static void put(const QString& path, const QByteArray& bytes)
	{
		QVERIFY(QDir().mkpath(QFileInfo(path).path()));
		QVERIFY(!writeBytes(path, bytes));
	}
	static void press(Window& window, const QString& command)
	{
		for (const auto action : window.commands())
			if (action->property("command") == command)
				return action->trigger();
		QFAIL(qPrintable(command));
	}
	static QLineEdit* field(Window& window, const QString& hint)
	{
		for (auto line : window.findChildren<QLineEdit*>())
			if (line->placeholderText() == hint)
				return line;
		return nullptr;
	}
	static QCheckBox* option(QWidget* owner, const QString& hint)
	{
		for (auto box : owner->findChildren<QCheckBox*>())
			if (box->toolTip().startsWith(hint))
				return box;
		return nullptr;
	}

  private slots:
	void init() { PreferenceStore::instance().set(Preferences{}, false); }
	void literalText()
	{
		QCOMPARE(matches("a.b A.B axb", { "a.b" }).size(), 2);
		QCOMPARE(matches("a.b A.B axb", { "a.b", true }).size(), 1);
		QCOMPARE(matches("cat concat cat_ cat", { "cat", false, true }).size(),
				 3);
		QCOMPARE(matches("C++ C++x", { "C++", true, true }).size(), 1);
		QCOMPARE(matches("a\u00a0b", { "a b" }).size(), 1);
		QCOMPARE(matches("ÄITI äiti", { "äiti" }).size(), 2);
		QCOMPARE(matches("aaaa", { "aa" }).size(), 2);
		QVERIFY(matches("text", { "" }).isEmpty());
		// Half of a character outside the basic plane.
		const auto broken = QString("ab") + QChar(0xd83d) + "ab";
		QCOMPARE(matches(broken, { "ab" }).size(), 2);
	}
	void expressions()
	{
		const auto find = [](const QString& text, const QString& pattern)
		{ return matches(text, { pattern, false, false, true }); };
		QCOMPARE(find("one two", R"(\w+)"), QStringList({ "one", "two" }));
		// Lines stay apart unless the expression names a line break.
		QCOMPARE(find("a \n b", R"(\s+)"), QStringList({ " ", " " }));
		QCOMPARE(find("a\nb", R"([^x]+)"), QStringList({ "a", "b" }));
		QCOMPARE(find("a\nb", R"(a\nb)"), QStringList({ "a\nb" }));
		QCOMPARE(find("a\nb", R"(a[\s\S]b)"), QStringList({ "a\nb" }));
		QCOMPARE(find("a\nb", "(?s)a.b"), QStringList({ "a\nb" }));
		QVERIFY(find("a\nb", "a.b").isEmpty());
		QCOMPARE(find("a\nb\n", "^").size(), 3);
		QCOMPARE(find("a\nb", R"(\\n)").size(), 0);
		QCOMPARE(find("abc\n", ".*"), QStringList({ "abc", "" }));
		QCOMPARE(find("😀", "x*").size(), 2);
		QCOMPARE(matches("foobar foo", { "foo|foobar", false, true, true }),
				 QStringList({ "foobar", "foo" }));
		QCOMPARE(matches("Foo foo", { "f(o)\\1", true, true, true }).size(), 1);
		QVERIFY(!TextSearch({ "(a", false, false, true }).error().isEmpty());
		QVERIFY(
		  !TextSearch({ "a)|(?:b", false, true, true }).error().isEmpty());
		QVERIFY(TextSearch({ "(a", false, false, false }).error().isEmpty());
	}
	void runaways()
	{
		QVERIFY(findAll(QString("a").repeated(100) + "!",
						{ "(a+)+$", false, false, true },
						all,
						5000)
				  .outcome.end == TextSearch::End::TooComplex);
		QElapsedTimer timer;
		timer.start();
		for (const auto pattern : { "(a+)+$",
									"(a|aa)+$",
									"(.*)*x",
									"(?s)a.*b",
									"(*LIMIT_MATCH=4000000000)(a+)+$" })
		{
			const auto result = findAll(QString("a").repeated(19000) + "!",
										{ pattern, false, false, true },
										all,
										2000);
			QVERIFY(result.outcome.end != TextSearch::End::Complete ||
					result.hits.isEmpty());
		}
		QVERIFY2(timer.elapsed() < 20000,
				 qPrintable(QString::number(timer.elapsed())));
		const auto wide = QString("b").repeated(TextSearch::maxLine + 1);
		const auto result =
		  findAll(wide + "\nb", { "b", false, false, true }, all, 2000);
		QVERIFY(result.outcome.skippedLines);
		QCOMPARE(result.hits.size(), 1);
		QCOMPARE(findAll(wide, { "b" }, all, 2000).hits.size(), wide.size());
	}
	void replacements()
	{
		const auto replaced =
		  [](const QString& text, const QString& pattern, const QString& with)
		{
			auto result = text;
			const auto found =
			  findAll(text, { pattern, false, false, true }, all, 5000, &with);
			for (auto i = found.hits.size() - 1; i >= 0; --i)
				result.replace(found.hits.at(i).start,
							   found.hits.at(i).length,
							   found.replacements.at(i));
			return result;
		};
		QCOMPARE(replaced("ab", "(a)(b)", R"(\2$1)"), "ba");
		QCOMPARE(replaced("ab", "(?<x>a)(b)", "${x}-${2}$&$$"), "a-bab$");
		QCOMPARE(replaced("ab", "(a)(c)?", "$1$2$3"), "a$3b");
		QCOMPARE(replaced("a", "(a)", "$10"), "a0");
		QCOMPARE(replaced("a", "a", R"(\n\t\\n${no}\)"), "\n\t\\n${no}\\");
		QCOMPARE(replaced("abxx", "x*", "-"), "-a-b-");
		QCOMPARE(replaced("a\nb", ".*", "x"), "x\nx");
		QCOMPARE(replaced("a\nb", "^", "> "), "> a\n> b");
	}
	void findBar()
	{
		Window window(true);
		window.newDocument();
		auto& e = window.editor();
		e.insertPlainText("John Smith\nJane Roe\nend");
		window.showFind(true);
		auto count = window.findChild<QLabel*>("matchCount");
		auto query = field(window, "Find");
		auto with = field(window, "Replace with");
		auto regex =
		  option(window.findChild<QWidget*>("finder"), "Regular expression");
		QVERIFY(count && query && with && regex);
		regex->setChecked(true);
		query->setText("(");
		QCOMPARE(count->text(), "Invalid");
		QVERIFY(!window.findChild<QLabel*>("findHint")->text().isEmpty());
		window.replaceText(true);
		query->setText(R"(^(\w+) (\w+)$)");
		QCOMPARE(count->text(), "2 / 2");
		with->setText(R"(\2, $1)");
		if (const auto shot = qEnvironmentVariable("FIND_SHOT");
			!shot.isEmpty())
		{
			window.resize(760, 420);
			window.show();
			QVERIFY(window.grab().save(shot + "1.png"));
			window.resize(520, 420);
			query->setText("(a");
			QVERIFY(window.grab().save(shot + "2.png"));
			query->setText(R"(^(\w+) (\w+)$)");
		}
		window.findText();
		QCOMPARE(e.textCursor().selectedText(), "John Smith");
		window.replaceText(false);
		QCOMPARE(e.source(), "Smith, John\nJane Roe\nend");
		QCOMPARE(e.textCursor().selectedText(), "Jane Roe");
		// Opening the bar again keeps the expression.
		window.showFind(true);
		QCOMPARE(query->text(), R"(^(\w+) (\w+)$)");
		e.undo();
		window.replaceText(true);
		QCOMPARE(e.source(), "Smith, John\nRoe, Jane\nend");
		e.undo();
		QCOMPARE(e.source(), "John Smith\nJane Roe\nend");
		// Matches without text neither loop nor get stuck.
		query->setText("$");
		with->setText(";");
		QCOMPARE(count->text().right(4), " / 3");
		window.replaceText(true);
		QCOMPARE(e.source(), "John Smith;\nJane Roe;\nend;");
		e.undo();
		QCOMPARE(e.source(), "John Smith\nJane Roe\nend");
		e.jump(0);
		QList<int> places;
		for (int i = 0; i < 4; ++i)
		{
			window.findText();
			places.append(e.textCursor().position());
		}
		QCOMPARE(places, QList<int>({ 10, 19, 23, 10 }));
		window.findText(true);
		QCOMPARE(e.textCursor().position(), 23);
		window.setReadOnly(true);
		window.replaceText(true);
		QCOMPARE(e.source(), "John Smith\nJane Roe\nend");
		query->setText("j");
		window.findText();
		QCOMPARE(e.textCursor().selectedText().toLower(), "j");
	}
	void selectedTerm()
	{
		Window window(true);
		window.newDocument();
		auto& e = window.editor();
		e.insertPlainText("a.b\nc");
		window.showFind(false);
		auto query = field(window, "Find");
		query->setText("before");
		e.selectAll();
		window.showFind(false);
		QCOMPARE(query->text(), "before");
		option(window.findChild<QWidget*>("finder"), "Regular expression")
		  ->setChecked(true);
		auto c = e.textCursor();
		c.setPosition(0);
		c.setPosition(3, QTextCursor::KeepAnchor);
		e.setTextCursor(c);
		window.showFind(false);
		QCOMPARE(query->text(), "a\\.b");
	}
	void titleOfAnAlert()
	{
		// The marker of an alert is hidden, so nothing may be marked there.
		Window window(true);
		window.resize(900, 700);
		window.show();
		window.newDocument();
		auto& e = window.editor();
		e.setPlainText("a note\n\n> [!NOTE]\n> note b\n\nend");
		auto c = e.textCursor();
		c.movePosition(QTextCursor::End);
		e.setTextCursor(c);
		window.showFind(false);
		field(window, "Find")->setText("note");
		QCOMPARE(e.extraSelections().size(), 2);
		for (const auto& mark : e.extraSelections())
			QVERIFY(mark.cursor.blockNumber() != 2);
		QVERIFY(
		  window.findChild<QLabel*>("matchCount")->text().endsWith("/ 3"));
		// The marker shows while the cursor is on its line.
		c.setPosition(e.document()->findBlockByNumber(2).position() + 2);
		e.setTextCursor(c);
		QTRY_COMPARE(e.extraSelections().size(), 3);
		c.movePosition(QTextCursor::End);
		e.setTextCursor(c);
		QTRY_COMPARE(e.extraSelections().size(), 2);
		window.setSource(true);
		QTRY_COMPARE(window.editor().extraSelections().size(), 3);
	}
	void largeNote()
	{
		QString text;
		for (int i = 0; text.size() < 1000 * 1000; ++i)
			text +=
			  i % 4 ? "The quick brown fox jumps over the lazy dog, item 42.\n"
					: "The quick brown fox jumps over the marker 42.\n";
		const auto literal = findAll(text, { "QUICK" }, all, 10000);
		const auto regex =
		  findAll(text, { "(\\w+) \\d+", false, true, true }, all, 10000);
		QCOMPARE(regex.hits.size(), literal.hits.size());
		Window window(true);
		window.newDocument();
		window.editor().setPlainText(text);
		window.showFind(true);
		field(window, "Find")->setText("quick");
		QCOMPARE(window.findChild<QLabel*>("matchCount")->text(), "5000+");
		option(window.findChild<QWidget*>("finder"), "Regular expression")
		  ->setChecked(true);
		field(window, "Find")->setText("marker \\d+");
		QCOMPARE(window.editor().extraSelections().size(), 4808);
		window.updateInfo();
		field(window, "Find")->setText("quick");
		field(window, "Replace with")->setText("slow");
		window.replaceText(true);
		QCOMPARE(window.editor().source(), text.replace("quick", "slow"));
		window.editor().undo();
		QVERIFY(window.editor().source().contains("quick"));
		QVERIFY(!window.editor().source().contains("slow"));
	}
	void ignoreRules()
	{
		const IgnoreRules rules({ "# comment",
								  "",
								  "*.log\r",
								  "!keep.log",
								  "/top.md",
								  "build/",
								  "docs/*.md",
								  "**/deep/x.md",
								  "a/**/z.md",
								  "all/**",
								  "q?.md",
								  "[!x]y.md",
								  "\\#odd",
								  "\\!bang",
								  "space\\ ",
								  "trail   ",
								  "[open" });
		const auto check = [&](const QString& path, bool directory = false)
		{ return rules.excludes(path, directory).value_or(false); };
		for (const auto& path : { "x.log",
								  "sub/x.log",
								  "top.md",
								  "docs/a.md",
								  "deep/x.md",
								  "s/deep/x.md",
								  "a/z.md",
								  "a/b/c/z.md",
								  "all/b/c",
								  "s/q1.md",
								  "ay.md",
								  "#odd",
								  "!bang",
								  "space ",
								  "trail",
								  "[open" })
			QVERIFY2(check(path), path);
		for (const auto& path : { "keep.log",
								  "sub/keep.log",
								  "sub/top.md",
								  "build",
								  "docs/s/a.md",
								  "sub/docs/a.md",
								  "all",
								  "q12.md",
								  "q/.md",
								  "xy.md",
								  "comment" })
			QVERIFY2(!check(path), path);
		QVERIFY(check("build", true));
		QVERIFY(check("sub/build", true));
	}
	void folders()
	{
		QTemporaryDir dir;
		const auto root = QFileInfo(dir.path()).canonicalFilePath();
		QVERIFY(QDir(root).mkpath("repo/.git"));
		put(root + "/repo/.gitignore", "drafts/\n*.txt\n/notes/b.md\n");
		put(root + "/repo/notes/.gitignore", "!c.txt\n");
		for (const auto& name : { "a.md",
								  "notes/b.md",
								  "notes/c.txt",
								  "notes/d.txt",
								  "drafts/e.md",
								  "node_modules/f.md",
								  ".secret/g.md",
								  "own/h.md",
								  "picture.png" })
			put(root + "/repo/" + name, "first\r\na needle here\r\n");
		FolderQuery query;
		query.query = { "needle" };
		query.folders = { root + "/repo" };
		query.exclusions = { "node_modules", ".git" };
		auto result = run(query);
		QCOMPARE(result.names(), QStringList({ "a.md", "c.txt", "h.md" }));
		const auto line = result.files.first().lines.first();
		QCOMPARE(line.line, 2);
		QCOMPARE(line.excerpt, "a needle here");
		QCOMPARE(line.excerpt.mid(line.from, line.length), "needle");
		QCOMPARE(line.hit, (Hit{ 8, 6 }));
		// The rules above an opened folder count, but not its own exclusion.
		query.folders = { root + "/repo/notes" };
		QCOMPARE(run(query).names(), QStringList({ "c.txt" }));
		query.folders = { root + "/repo" };
		query.ignored = true;
		QCOMPARE(run(query).files.size(), 6);
		query.hidden = true;
		QCOMPARE(run(query).files.size(), 7);
		query.exclusions = { "*.txt", "/notes/b.md" };
		QCOMPARE(run(query).names(),
				 QStringList({ "a.md", "e.md", "f.md", "g.md", "h.md" }));
		// Overlapping folders give each file once.
		query = { { "needle" }, {}, {}, {}, {} };
		query.folders = { root + "/repo/own", root + "/repo", root + "/repo" };
		QCOMPARE(run(query).names().count("h.md"), 1);
		// Names count too.
		query.query = { "a.md" };
		result = run(query);
		QCOMPARE(result.names(), QStringList({ "a.md" }));
		QVERIFY(result.files.first().lines.isEmpty());
	}
	void links()
	{
#ifdef Q_OS_WIN
		QSKIP("QFile::link makes shortcuts, which are no folders.");
#endif
		QTemporaryDir dir, other;
		const auto root = QFileInfo(dir.path()).canonicalFilePath();
		put(root + "/a/one.md", "needle");
		put(other.filePath("two.md"), "needle");
		QVERIFY(QFile::link(root, root + "/a/circle"));
		QVERIFY(QFile::link(other.path(), root + "/outside"));
		QVERIFY(QFile::link(root + "/a/one.md", root + "/a/same.md"));
		FolderQuery query;
		query.query = { "needle" };
		query.folders = { root };
		QCOMPARE(run(query).names(), QStringList({ "one.md" }));
		query.followLinks = true;
		QCOMPARE(run(query).names(), QStringList({ "one.md", "two.md" }));
	}
	void limits()
	{
		QTemporaryDir dir;
		put(dir.filePath("many.md"), QByteArray("x\n").repeated(3000));
		put(dir.filePath("big.md"), QByteArray(1100 * 1024, 'x'));
		put(dir.filePath("binary.md"), QByteArray("x\0x", 3));
		FolderQuery query;
		query.query = { "x" };
		query.folders = { dir.path() };
		query.maxMegabytes = 1;
		auto result = run(query);
		QCOMPARE(result.files.size(), 1);
		QCOMPARE(result.files.first().lines.size(), FolderSearch::maxPerFile);
		QCOMPARE(result.files.first().lines.last().line, 1000);
		QVERIFY(result.files.first().more);
		QVERIFY(result.summary.limited);
		QCOMPARE(result.summary.largeFiles, 1);
		QCOMPARE(result.summary.unreadable, 1);
		for (int i = 0; i < 8; ++i)
			put(dir.filePath(QString::number(i) + ".md"),
				QByteArray("x\n").repeated(900));
		result = run(query);
		int total = 0;
		for (const auto& file : result.files)
			total += int(file.lines.size());
		QCOMPARE(total, FolderSearch::maxMatches);
		QVERIFY(result.summary.limited);
		QTemporaryDir other;
		put(other.filePath("hard.md"), QByteArray(1000, 'x') + "!");
		put(other.filePath("easy.md"), "xx");
		query.folders = { other.path() };
		query.query = { "(x+)+$", false, false, true };
		result = run(query);
		QCOMPARE(result.summary.complexFiles, 1);
		QCOMPARE(result.names(), QStringList({ "easy.md" }));
	}
	void cancelling()
	{
		QTemporaryDir dir;
		for (int i = 0; i < 200; ++i)
			put(dir.filePath(QString::number(i % 9) + "/" + QString::number(i) +
							 ".md"),
				QByteArray("some needle text\n").repeated(200));
		FolderQuery query;
		query.query = { "needle" };
		query.folders = { dir.path() };
		for (int i = 0; i < 30; ++i)
		{
			auto search = std::make_unique<FolderSearch>(nullptr);
			search->start(query);
			QTest::qWait(i % 5);
			search->start(query);
			QTest::qWait(i % 7 * 5);
		}
		// Windows and tabs close while the search runs.
		for (int i = 0; i < 6; ++i)
		{
			auto window = std::make_unique<Window>(true);
			window->show();
			window->openFolder(dir.path());
			window->editor().insertPlainText("needle");
			window->searchFiles();
			auto input = window->findChild<QLineEdit*>("searchQuery");
			input->setText("needle");
			QTest::keyClick(input, Qt::Key_Return);
			QTest::qWait(i * 8);
			window->editor().document()->setModified(false);
			if (i % 2)
				window->closeTab(0);
		}
		QVERIFY(QThreadPool::globalInstance()->waitForDone(20000));
	}
	void pane()
	{
		QTemporaryDir dir;
		const auto root = QFileInfo(dir.path()).canonicalFilePath();
		put(root + "/a.md", "zero\nold needle, Needle\n");
		put(root + "/sub/b.md", "text\r\n\r\nthe needle 12\r\n");
		put(root + "/needle.md", "nothing");
		Window window(true);
		window.resize(1000, 700);
		window.show();
		window.openFolder(root);
		window.openPath(root + "/a.md");
		window.editor().selectAll();
		window.editor().insertPlainText("fresh Needle\nand needle");
		auto results = window.findChild<QTreeWidget*>("searchResults");
		auto status = window.findChild<QLabel*>("searchStatus");
		auto input = window.findChild<QLineEdit*>("searchQuery");
		auto side = window.findChild<SearchPane*>();
		QVERIFY(results && status && input && side);
		auto c = window.editor().textCursor();
		c.select(QTextCursor::WordUnderCursor);
		window.editor().setTextCursor(c);
		press(window, "Edit › Search Files");
		QCOMPARE(input->text(), "needle");
		// The open note counts as it is now, not as it was saved.
		QTRY_COMPARE(status->text(), "3 matches in 3 files");
		QCOMPARE(results->topLevelItemCount(), 3);
		auto item = [&](const QString& name)
		{ return results->findItems(name, Qt::MatchExactly).value(0); };
		QVERIFY(item("a.md") && item("b.md") && item("needle.md"));
		QCOMPARE(item("a.md")->childCount(), 2);
		QCOMPARE(item("a.md")->child(0)->text(0), "1: fresh Needle");
		QCOMPARE(item("needle.md")->childCount(), 0);
		const auto shot = qEnvironmentVariable("SEARCH_SHOT");
		if (!shot.isEmpty())
			QVERIFY(window.grab().save(shot));
		const auto click = [&](QTreeWidgetItem* row)
		{
			results->scrollToItem(row);
			QTest::mouseClick(results->viewport(),
							  Qt::LeftButton,
							  {},
							  results->visualItemRect(row).center());
		};
		// Positions follow edits made after the search.
		c = window.editor().textCursor();
		c.setPosition(0);
		c.insertText("more ");
		click(item("a.md")->child(1));
		QCOMPARE(window.editor().textCursor().selectionStart(), 22);
		QCOMPARE(window.editor().textCursor().selectedText(), "needle");
		click(item("b.md")->child(0));
		QCOMPARE(window.editor().name(), "b.md");
		QCOMPARE(window.editor().textCursor().selectionStart(), 10);
		QCOMPARE(window.editor().textCursor().selectedText(), "needle");
		// Opening a result keeps the results.
		QCOMPARE(results->topLevelItemCount(), 3);
		click(item("needle.md"));
		QCOMPARE(window.editor().name(), "needle.md");
		option(side, "Match case")->setChecked(true);
		option(side, "Regular expression")->setChecked(true);
		input->setText(R"(N\w+$|\d+)");
		QTRY_COMPARE(status->text(), "2 matches in 2 files");
		input->setText("(");
		QTRY_VERIFY(status->text().startsWith("Invalid pattern"));
		QCOMPARE(results->topLevelItemCount(), 0);
		input->clear();
		QTRY_VERIFY(status->text().isEmpty());
		input->setText("nowhere to be found");
		QTRY_COMPARE(status->text(), "No results");
		// Settings apply at once.
		put(root + "/.hidden/h.md", "xyzzy");
		input->setText("xyzzy");
		QTRY_COMPARE(status->text(), "No results");
		auto settings = preferences();
		settings.searchHidden = true;
		PreferenceStore::instance().set(settings, false);
		QTRY_COMPARE(status->text(), "1 match in 1 file");
		window.editor().document()->setModified(false);
	}
	void progress()
	{
		QTemporaryDir dir;
		for (int i = 0; i < 40; ++i)
			put(dir.filePath(QString::number(i) + ".md"),
				QByteArray("needle\n").repeated(100));
		Window window(true);
		window.resize(1000, 700);
		window.show();
		window.openFolder(dir.path());
		window.searchFiles();
		auto results = window.findChild<QTreeWidget*>("searchResults");
		window.findChild<QLineEdit*>("searchQuery")->setText("needle");
		QTRY_VERIFY(results->topLevelItemCount() > 0);
		QVERIFY(results->topLevelItemCount() < 40);
		QTRY_COMPARE(results->topLevelItemCount(), 40);
		// The same command closes the sidebar while the field has the focus.
		window.activateWindow();
	}
};
QTEST_MAIN(SearchTests)
#include "search_tests.moc"
