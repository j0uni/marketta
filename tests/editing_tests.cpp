#include "blocks.h"
#include "popups.h"
#include "preferences.h"
#include "window.h"
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QMimeData>
#include <QToolButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <array>
#include <memory>

using Op = Editor::BlockOp;
using md::Form;

class EditingTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;
	std::unique_ptr<Window> window;

	Editor& page() { return window->editor(); }
	// Loads text with a cursor at |, or a selection between two of them.
	void put(QString text)
	{
		auto& e = page();
		const auto a = text.indexOf('|');
		text.remove(a, 1);
		const auto b = text.indexOf('|', a);
		if (b >= 0)
			text.remove(b, 1);
		set(text, int(a), int(b));
		QCOMPARE(e.source(), text);
	}
	void set(const QString& text, int a, int b = -1)
	{
		auto& e = page();
		TextFile file;
		file.text = text;
		e.load(file, {});
		auto cursor = e.textCursor();
		cursor.setPosition(a);
		if (b >= 0)
			cursor.setPosition(b, QTextCursor::KeepAnchor);
		e.setTextCursor(cursor);
	}
	// The text with a mark at the cursor.
	QString now()
	{
		auto text = page().source();
		const auto cursor = page().textCursor();
		if (cursor.hasSelection())
			text.insert(cursor.selectionEnd(), '|');
		return text.insert(cursor.selectionStart(), '|');
	}
	void type(const QString& keys) { QTest::keyClicks(&page(), keys); }
	static void prefer(const std::function<void(Preferences&)>& change)
	{
		Preferences next;
		change(next);
		PreferenceStore::instance().set(next, false);
	}
	void undone(const QString& before)
	{
		QVERIFY(page().document()->isUndoAvailable());
		page().undo();
		QCOMPARE(page().source(), before);
		QVERIFY(!page().document()->isUndoAvailable());
	}
	void move(QPoint at)
	{
		auto view = page().viewport();
		QMouseEvent event(QEvent::MouseMove,
						  at,
						  view->mapToGlobal(at),
						  Qt::NoButton,
						  Qt::NoButton,
						  Qt::NoModifier);
		QApplication::sendEvent(view, &event);
	}
	void drag(QWidget* grip, QPoint viewportTarget)
	{
		const auto start = grip->rect().center();
		const auto end =
		  grip->mapFromGlobal(page().viewport()->mapToGlobal(viewportTarget));
		const auto send = [&](QEvent::Type kind, QPoint at)
		{
			QMouseEvent event(kind,
							  at,
							  grip->mapToGlobal(at),
							  kind == QEvent::MouseMove ? Qt::NoButton
														: Qt::LeftButton,
							  kind == QEvent::MouseButtonRelease ? Qt::NoButton
																 : Qt::LeftButton,
							  Qt::NoModifier);
			QApplication::sendEvent(grip, &event);
		};
		send(QEvent::MouseButtonPress, start);
		send(QEvent::MouseMove, (start + end) / 2);
		send(QEvent::MouseMove, end);
		send(QEvent::MouseButtonRelease, end);
	}
	QRect cursorBox(int position)
	{
		QTextCursor cursor(page().document());
		cursor.setPosition(position);
		return page().cursorRect(cursor);
	}
	Suggestions* list() { return page().findChild<Suggestions*>(); }
	bool listed() { return list() && !list()->isHidden(); }

  private slots:
	void initTestCase()
	{
		QVERIFY(profile.isValid());
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Editing");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
#ifdef Q_OS_MACOS
		QApplication::setFont(QFont("Helvetica Neue", 13));
#endif
	}
	void init()
	{
		PreferenceStore::instance().set({}, false);
		window = std::make_unique<Window>(true);
		window->resize(900, 700);
		window->show();
		window->activateWindow();
		page().setFocus();
		QVERIFY(QTest::qWaitForWindowActive(window.get()));
	}
	void cleanup()
	{
		page().document()->setModified(false);
		window.reset();
	}

	void pairs_data()
	{
		QTest::addColumn<QString>("before");
		QTest::addColumn<QString>("keys");
		QTest::addColumn<QString>("after");
		const auto row = [](const char* name,
							const QString& before,
							const QString& keys,
							const QString& after)
		{ QTest::newRow(name) << before << keys << after; };
		row("bracket", "|", "(", "(|)");
		row("nested", "|", "([", "([|])");
		row("over", "|", "(a)", "(a)|");
		row("before a word", "|word", "(", "(|word");
		row("before a style", "|**b**", "(", "(|**b**");
		row("strong with a mark", "a **b!|", "**", "a **b!**|");
		row("call", "f|", "(x)", "f(x)|");
		row("task", "|", "- [ ] a", "- [ ] a|");
		row("escaped", "\\|", "(", "\\(|");
		row("double quote", "say |", "\"hi\"", "say \"hi\"|");
		row("apostrophe", "|", "don't", "don't|");
		row("possessive", "|", "dogs' 'a'", "dogs' 'a'|");
		row("inches", "5|", "\"", "5\"|");
		row("closing quote", "\"a b|", "\"", "\"a b\"|");
		row("inner apostrophe", "|", "'it's'", "'it's'|");
		row("opening before quote", "x |\"a\"", "\"", "x \"|\"a\"");
		row("years", "the |", "'90s", "the '90s|");
		row("emphasis", "|", "*a*", "*a*|");
		row("strong", "|", "**a**", "**a**|");
		row("nested styles", "|", "**a *b***", "**a *b***|");
		row("code at the start", "|", "`a` `b`", "`a` `b`|");
		row("math at the start", "|", "$a$", "$a$|");
		row("strike at the start", "|", "~~a~~", "~~a~~|");
		row("both", "a |", "***b***", "a ***b***|");
		row("bullet", "|", "* a", "* a|");
		row("rule", "|", "***", "***|");
		row("times", "2 |", "* 3", "2 * 3|");
		row("product", "2|", "*3", "2*3|");
		row("snake", "|", "snake_case", "snake_case|");
		row("underscore", "|", "_a_", "_a_|");
		row("code", "|", "`a`", "`a`|");
		row("fence", "|", "```cpp", "```cpp|");
		row("wave fence", "|", "~~~", "~~~|");
		row("strike", "a |", "~~b~~", "a ~~b~~|");
		row("highlight", "a |", "==b==", "a ==b==|");
		row("equals", "a |", "= b", "a = b|");
		row("underline", "Title\n|", "=====", "Title\n=====|");
		row("math", "a |", "$x$", "a $x$|");
		row("price", "a |", "$5 b", "a $5 b|");
		row("math block", "|", "$$", "$$|");
		row("inside code", "`a|b`", "(\"*", "`a(\"*|b`");
		row("code brackets", "`(a|)`", ")", "`(a)|)`");
		row("inside formula", "$a|b$", "([", "$a([|b$");
		row("in a fence", "```\n|\n```", "(\"*", "```\n(\"*|\n```");
		row("next style", "**a** |**b**", "*", "**a** *|**b**");
		row("quoted style", "|", "\"**a**\"", "\"**a**\"|");
		row("table", "| a | b |\n| --- | --- |\n| | c |", "", "");
	}
	void pairs()
	{
		QFETCH(QString, before);
		QFETCH(QString, keys);
		QFETCH(QString, after);
		if (keys.isEmpty())
		{
			// The mark for the cursor means something else in tables.
			const QString source = "| a | b |\n| --- | --- |\n|  | c |";
			set(source, 27);
			type("(x) \"y\" a|b");
			QCOMPARE(page().source(),
					 "| a | b |\n| --- | --- |\n| (x) \"y\" a\\|b | c |");
			return;
		}
		put(before);
		type(keys);
		QCOMPARE(now(), after);
	}
	void pairsOff()
	{
		prefer(
		  [](Preferences& p)
		  { p.pairBrackets = p.pairMarkdown = p.pairQuotes = false; });
		put("|");
		type("(\"* `");
		QCOMPARE(now(), "(\"* `|");
		QTest::keyClick(&page(), Qt::Key_Backspace);
		QCOMPARE(now(), "(\"* |");
		page().view(true, false, false);
		PreferenceStore::instance().set({}, false);
		put("|");
		type("([\"*");
		QCOMPARE(now(), "([\"*|");
		page().view(false, false, false);
	}
	void unpair_data()
	{
		QTest::addColumn<QString>("before");
		QTest::addColumn<QString>("after");
		QTest::newRow("bracket") << "a (|) b" << "a | b";
		QTest::newRow("quote") << "\"|\"" << "|";
		QTest::newRow("strong") << "**|**" << "*|*";
		QTest::newRow("mark") << "a ==|==" << "a =|";
		QTest::newRow("filled") << "(a|)" << "(|)";
		QTest::newRow("other") << "(|]" << "|]";
		QTest::newRow("between styles") << "*a*|*b*" << "*a|*b*";
		QTest::newRow("in code") << "```\n(|)\n```" << "```\n|)\n```";
	}
	void unpair()
	{
		QFETCH(QString, before);
		QFETCH(QString, after);
		put(before);
		QTest::keyClick(&page(), Qt::Key_Backspace);
		QCOMPARE(now(), after);
	}
	void wrapping_data()
	{
		QTest::addColumn<QString>("before");
		QTest::addColumn<QString>("key");
		QTest::addColumn<QString>("after");
		QTest::newRow("bracket") << "a |b| c" << "(" << "a (|b|) c";
		QTest::newRow("again") << "a (|b|) c" << "(" << "a ((|b|)) c";
		QTest::newRow("quote") << "a |b| c" << "'" << "a '|b|' c";
		QTest::newRow("star") << "a |b| c" << "*" << "a *|b|* c";
		QTest::newRow("strong") << "a *|b|* c" << "*" << "a **|b|** c";
		QTest::newRow("lines") << "|a\nb|" << "[" << "[|a\nb|]";
		QTest::newRow("code") << "`a |b| c`" << "(" << "`a (| c`";
		QTest::newRow("letter") << "a |b| c" << "x" << "a x| c";
		QTest::newRow("closing") << "a |b| c" << ")" << "a )| c";
	}
	void wrapping()
	{
		QFETCH(QString, before);
		QFETCH(QString, key);
		QFETCH(QString, after);
		put(before);
		const auto source = page().source();
		type(key);
		QCOMPARE(now(), after);
		undone(source);
	}
	void inputMethods()
	{
		const auto send = [this](const QString& preedit, const QString& commit)
		{
			QInputMethodEvent event(preedit, {});
			event.setCommitString(commit);
			QApplication::sendEvent(&page(), &event);
		};
		put("a |");
		// A dead key shows itself first, then arrives.
		send("~", {});
		send({}, "~");
		QCOMPARE(now(), "a ~|~");
		QVERIFY(page().textCursor().block().layout()->preeditAreaText().isEmpty());
		send("´", {});
		send({}, "é");
		QCOMPARE(now(), "a ~é|~");
		send({}, "~");
		QCOMPARE(now(), "a ~é~|");
		put("a |bc| d");
		send("`", {});
		send({}, "`");
		QCOMPARE(now(), "a `|bc|` d");
		undone("a bc d");
		put("a |bc| d");
		send("´", {});
		send({}, "é");
		QCOMPARE(now(), "a é| d");
		undone("a bc d");
		put("|");
		send("に", {});
		send({}, "日本");
		QCOMPARE(now(), "日本|");
		put("|");
		send("n", {});
		QVERIFY(page().source().isEmpty());
		send({}, {});
		QVERIFY(page().source().isEmpty());
	}

	void emoji()
	{
		put("|");
		type("a :D");
		QVERIFY(!listed());
		put("|");
		type("a :smil");
		QVERIFY(listed());
		QVERIFY(page().hasFocus());
		QVERIFY(list()->choices().first().label.endsWith("  smile"));
		QTest::keyClick(&page(), Qt::Key_Return);
		QCOMPARE(now(), "a :smile:|");
		QVERIFY(!listed());
		page().undo();
		QCOMPARE(page().source(), "a :smil");
		QVERIFY(!listed());
		// Escape keeps the text and does not ask again.
		put("|");
		type(":he");
		QVERIFY(listed());
		QTest::keyClick(&page(), Qt::Key_Escape);
		type("art");
		QVERIFY(!listed());
		QCOMPARE(now(), ":heart|");
		type(" :sm");
		QVERIFY(listed());
		type(" ");
		QVERIFY(!listed());
		for (const auto text : { "12:ab", "http://a", "`:smi", "x::smile" })
		{
			put("|");
			type(text);
			QVERIFY2(!listed(), text);
		}
		// In a table, the list opens beside the cell.
		set("| a | b |\n| --- | --- |\n|  | c |", 27);
		type(":smil");
		QVERIFY(listed());
		QTest::keyClick(&page(), Qt::Key_Tab);
		QCOMPARE(page().source(), "| a | b |\n| --- | --- |\n| :smile: | c |");
		put("|");
		page().showEmojiPicker();
		const auto picker = window->findChild<QDialog*>("picker");
		QVERIFY(picker);
		const auto query = picker->findChild<QLineEdit*>();
		QTest::keyClicks(query, "tada");
		QTest::keyClick(query, Qt::Key_Return);
		QCOMPARE(page().source(), ":tada:");
	}
	void quickInsert_data()
	{
		QTest::addColumn<QString>("before");
		QTest::addColumn<QString>("keys");
		QTest::addColumn<QString>("after");
		const auto row = [](const char* name,
							const QString& before,
							const QString& keys,
							const QString& after)
		{ QTest::newRow(name) << before << keys << after; };
		row("heading", "|", "/heading 2", "## |");
		row("alias", "a\n\n|\n\nb", "/h3", "a\n\n### |\n\nb");
		row("bullets", "|", "/unord", "- |");
		row("numbers", "|", "/numb", "1. |");
		row("tasks", "|", "/task", "- [ ] |");
		row("code", "|", "/code", "```\n|\n```");
		row("html", "|", "/html", "<div>\n|\n</div>");
		row("math", "a\n|\nb", "/math", "a\n\n$$\n|\n$$\nb");
		row("quote", "|", "/quote", "> |");
		row("alert", "|", "/warn", "> [!WARNING]\n> |");
		row("rule", "a\n|\n\nb", "/horiz", "a\n\n---\n|\n\nb");
		row("contents", "|", "/table of", "[TOC]\n|");
		row("front matter", "a\n\n|", "/front", "---\ntitle: |\n---\n\na\n\n");
		row("diagram",
			"|",
			"/flow",
			"```mermaid\nflowchart LR|\n  A[Start] --> B[End]\n```");
		row("indented", "- a\n\n  |", "/code", "- a\n\n  ```\n  |\n  ```");
	}
	void quickInsert()
	{
		QFETCH(QString, before);
		QFETCH(QString, keys);
		QFETCH(QString, after);
		put(before);
		type(keys);
		QVERIFY(listed());
		const auto source = page().source();
		QTest::keyClick(&page(), Qt::Key_Return);
		QVERIFY(!listed());
		QCOMPARE(now(), after);
		page().undo();
		QCOMPARE(page().source(), source);
	}
	void popupsStayInTheirFrame()
	{
		// A change of style must not take the room for the shadow away.
		for (const int theme : { 1, 0 })
		{
			window->setTheme(theme);
			put("|");
			type("/");
			QVERIFY(listed());
			const auto popup = list();
			const QRect panel =
			  popup->body().translated(-popup->pos());
			for (const auto child : popup->findChildren<QWidget*>(
				   Qt::FindDirectChildrenOnly))
				if (child->isVisible())
					QVERIFY(panel.contains(child->geometry()));
			QTest::keyClick(&page(), Qt::Key_Escape);
		}
	}
	void quickInsertLimits()
	{
		put("|");
		type("/");
		QVERIFY(listed());
		QVERIFY(list()->choices().size() > 25);
		QTest::keyClick(&page(), Qt::Key_Down);
		QTest::keyClick(&page(), Qt::Key_Return);
		QCOMPARE(now(), "# |");
		put("|");
		type("/");
		QTest::keyClick(&page(), Qt::Key_Escape);
		QCOMPARE(now(), "/|");
		type("ta");
		QVERIFY(!listed());
		for (const auto text : { "/usr/", "a /", "/zzz", "`/" })
		{
			put("|");
			type(text);
			QVERIFY2(!listed(), text);
		}
		put("```\n|\n```");
		type("/");
		QVERIFY(!listed());
		prefer([](Preferences& p) { p.quickInsert = false; });
		put("|");
		type("/");
		QVERIFY(!listed());
		PreferenceStore::instance().set({}, false);
		// A click elsewhere leaves the text.
		put("one\n\n|");
		type("/");
		QVERIFY(listed());
		QTest::mouseClick(page().viewport(), Qt::LeftButton, {}, { 5, 40 });
		QVERIFY(!listed());
		QCOMPARE(page().source(), "one\n\n/");
	}

	void formatBar()
	{
		const auto bar = [this] { return page().findChild<FormatBar*>(); };
		const auto shown = [&] { return bar() && !bar()->isHidden(); };
		const auto press = [&](const QString& name)
		{
			for (auto button : bar()->findChildren<QToolButton*>())
				if (button->accessibleName() == name)
				{
					button->click();
					return true;
				}
			return false;
		};
		put("one\n\nsome |words here\n\nlast");
		for (int i = 0; i < 5; ++i)
			QTest::keyClick(&page(), Qt::Key_Right, Qt::ShiftModifier);
		QVERIFY(!shown());
		QTRY_VERIFY(shown());
		QVERIFY(page().hasFocus());
		const auto rect =
		  cursorBox(page().textCursor().position())
			.united(cursorBox(page().textCursor().anchor()))
			.translated(page().viewport()->pos());
		QVERIFY(!bar()->body().intersects(rect));
		QVERIFY(press("Strong"));
		QCOMPARE(now(), "one\n\nsome **|words|** here\n\nlast");
		QVERIFY(shown());
		QVERIFY(press("Emphasis"));
		QCOMPARE(now(), "one\n\nsome ***|words|*** here\n\nlast");
		QVERIFY(press("Clear Format"));
		QCOMPARE(now(), "one\n\nsome |words| here\n\nlast");
		QVERIFY(press("Text Color"));
		QVERIFY(press("Red"));
		QCOMPARE(
		  now(),
		  "one\n\nsome <span style=\"color:#d14343\">|words|</span> here\n\nlast");
		QTest::keyClick(&page(), Qt::Key_Escape);
		QVERIFY(!shown());
		QVERIFY(page().textCursor().hasSelection());
		QTest::keyClick(&page(), Qt::Key_Left, Qt::ShiftModifier);
		QTRY_VERIFY(shown());
		type("x");
		QVERIFY(!shown());
		// A selection by a command, over blocks or in code gets no bar.
		put("one |two\nthree\n\n```\ncode\n```");
		auto cursor = page().textCursor();
		cursor.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, 3);
		page().setTextCursor(cursor);
		QTest::qWait(350);
		QVERIFY(!shown());
		QTest::keyClick(&page(), Qt::Key_Down, Qt::ShiftModifier);
		QTest::qWait(350);
		QVERIFY(!shown());
		prefer([](Preferences& p) { p.formatPopup = false; });
		put("|one two");
		QTest::keyClick(&page(), Qt::Key_Right, Qt::ShiftModifier);
		QTest::qWait(350);
		QVERIFY(!shown());
	}
	void formatBarWithMouse()
	{
		put("|one\n\nsome words here\n\nlast");
		const auto from = cursorBox(5).center(), to = cursorBox(12).center();
		QTest::mousePress(page().viewport(), Qt::LeftButton, {}, from);
		QMouseEvent moving(QEvent::MouseMove,
						   to,
						   page().viewport()->mapToGlobal(to),
						   Qt::NoButton,
						   Qt::LeftButton,
						   Qt::NoModifier);
		QApplication::sendEvent(page().viewport(), &moving);
		QVERIFY(page().textCursor().hasSelection());
		QTest::qWait(350);
		const auto bar = [this] { return page().findChild<FormatBar*>(); };
		QVERIFY(!bar() || bar()->isHidden());
		QTest::mouseRelease(page().viewport(), Qt::LeftButton, {}, to);
		QTRY_VERIFY(bar() && !bar()->isHidden());
		window->resize(900, 200);
		QVERIFY(bar()->isHidden());
	}
	void colors()
	{
		put("a |b| c");
		page().setColor("color", "#112233");
		QCOMPARE(now(), "a <span style=\"color:#112233\">|b|</span> c");
		page().setColor("background-color", "#eeeeee");
		QCOMPARE(
		  now(),
		  "a <span style=\"color:#112233;background-color:#eeeeee\">|b|</span> c");
		page().setColor("color", "#445566");
		page().setColor("background-color", {});
		QCOMPARE(now(), "a <span style=\"color:#445566\">|b|</span> c");
		page().setColor("color", {});
		QCOMPARE(now(), "a |b| c");
		page().setColor("color", {});
		QCOMPARE(now(), "a |b| c");
	}
	void clearFormat_data()
	{
		QTest::addColumn<QString>("before");
		QTest::addColumn<QString>("after");
		QTest::newRow("whole line")
		  << "## **a** *b* ~~c~~ ==d== `e` <u>f</u>|" << "## a b c d e f|";
		QTest::newRow("around") << "x **|bold|** *y*" << "x |bold| *y*";
		QTest::newRow("spans")
		  << "x |<span style=\"color:red\">a <span "
			 "style=\"background-color:blue\">b</span></span>| y"
		  << "x |a b| y";
		QTest::newRow("in a span")
		  << "x <span style=\"color:red\">|a|</span> y" << "x |a| y";
		QTest::newRow("link") << "|[a](b)|" << "|a|";
		QTest::newRow("image") << "|![a](b) *c*|" << "|![a](b) c|";
		QTest::newRow("code keeps stars") << "|`**a**`|" << "|**a**|";
		QTest::newRow("lines") << "|**a**\n\n- *b*|" << "|a\n\n- b|";
		QTest::newRow("fence") << "|**a**\n```\n**b**\n```|"
							   << "|a\n```\n**b**\n```|";
	}
	void clearFormat()
	{
		QFETCH(QString, before);
		QFETCH(QString, after);
		put(before);
		const auto source = page().source();
		page().clearStyle();
		QCOMPARE(now(), after);
		undone(source);
	}

	void units_data()
	{
		QTest::addColumn<QString>("source");
		QTest::addColumn<int>("line");
		QTest::addColumn<int>("kind");
		QTest::addColumn<int>("first");
		QTest::addColumn<int>("last");
		using U = md::Unit;
		const auto row = [](const char* name,
							const QString& source,
							int line,
							U::Kind kind,
							int first,
							int last)
		{ QTest::newRow(name) << source << line << int(kind) << first << last; };
		row("paragraph", "a\nb\n\nc", 1, U::Paragraph, 0, 1);
		row("below heading", "# a\nb\nc", 2, U::Paragraph, 1, 2);
		row("underlined", "a\n===\nb", 1, U::Underlined, 0, 1);
		row("front", "---\na: b\n---\nc", 1, U::Front, 0, 2);
		row("fence", "a\n```\n# b\n\n```\nc", 3, U::Fence, 1, 4);
		row("open fence", "```\nb\n\nc", 2, U::Fence, 0, 3);
		row("math", "$$\nx\n$$", 1, U::Math, 0, 2);
		row("table", "| a |\n| - |\n| b |\nc", 2, U::Table, 0, 2);
		row("item", "- a\n  - b\n    c\n- d", 0, U::Item, 0, 2);
		row("nested", "- a\n  - b\n    c\n- d", 2, U::Item, 1, 2);
		row("loose child", "- a\n\n  b\n\n- d", 2, U::Paragraph, 2, 2);
		row("loose item", "- a\n\n  b\n\n- d", 0, U::Item, 0, 2);
		row("lazy", "- a\nb\n\nc", 1, U::Item, 0, 1);
		row("fence in item", "- a\n  ```\nx\n  ```\n- b", 0, U::Item, 0, 3);
		row("quote", "a\n> b\nc\n> d\n\ne", 2, U::Quote, 1, 3);
		row("html", "<div>\n# a\n</div>\n\nb", 1, U::Html, 0, 2);
		row("rule", "a\n\n---\nb", 2, U::Rule, 2, 2);
		row("number", "1. a\n   b\n2. c", 1, U::Item, 0, 1);
	}
	void units()
	{
		QFETCH(QString, source);
		QFETCH(int, line);
		QFETCH(int, kind);
		QFETCH(int, first);
		QFETCH(int, last);
		const auto unit = md::BlockMap(source).at(line);
		QCOMPARE(int(unit.kind), kind);
		QCOMPARE(unit.first, first);
		QCOMPARE(unit.last, last);
	}
	void blocks_data()
	{
		QTest::addColumn<QString>("before");
		QTest::addColumn<int>("op");
		QTest::addColumn<QString>("after");
		const auto row = [](const char* name,
							const QString& before,
							Op op,
							const QString& after)
		{ QTest::newRow(name) << before << int(op) << after; };
		row("copy", "a|b\n\nc\n", Op::Duplicate, "ab\n\na|b\n\nc\n");
		row("copy last", "a|", Op::Duplicate, "a\n\na|");
		row("copy item",
			"1. a\n2. b|\n3. c",
			Op::Duplicate,
			"1. a\n2. b\n3. b|\n4. c");
		row("copy loose item", "- a|\n\n- b", Op::Duplicate, "- a\n\n- a|\n\n- b");
		row("copy parent",
			"- a|\n  - b\n- c",
			Op::Duplicate,
			"- a\n  - b\n- a|\n  - b\n- c");
		row("copy fence",
			"```\nx|\n```\ny",
			Op::Duplicate,
			"```\nx\n```\n\n```\nx|\n```\ny");
		row("tenth",
			"9. a|\n   - c",
			Op::Duplicate,
			"9. a\n   - c\n10. a|\n    - c");
		row("ones", "1. a|\n1. b", Op::Duplicate, "1. a\n1. a|\n1. b");
		row("space", "a|\n\nb", Op::SpaceAfter, "a\n\n|\n\nb");
		row("space at end", "a|\n", Op::SpaceAfter, "a\n\n|\n");
		row("space tight", "# a|\nb", Op::SpaceAfter, "# a\n\n|\n\nb");
		row("space before", "a|", Op::SpaceBefore, "|\n\na");
		row("space before heading",
			"b\n# a|",
			Op::SpaceBefore,
			"b\n\n|\n\n# a");
		row("space below list",
			"1. a|\n2. b\n\nc",
			Op::SpaceAfter,
			"1. a\n2. b\n\n|\n\nc");
		row("space in item",
			"- a\n  - b|\n- c",
			Op::SpaceAfter,
			"- a\n  - b\n\n  |\n\n- c");
		row("delete", "a\n\nb|\n\nc", Op::Remove, "a\n\n|c");
		row("delete last", "a\n\nb|\n", Op::Remove, "a\n|");
		row("delete end", "a\n\nb|", Op::Remove, "a|");
		row("delete first", "a|\n\nb", Op::Remove, "|b");
		row("delete only", "a|", Op::Remove, "|");
		row("delete item", "1. a\n2. b|\n3. c", Op::Remove, "1. a\n|2. c");
		row("delete first item", "1. a|\n2. b", Op::Remove, "|1. b");
		row("delete children",
			"- a|\n  - b\n\n  c\n- d",
			Op::Remove,
			"|- d");
		row("delete seam", "a\n# h|\nb", Op::Remove, "a\n\n|b");
		row("up", "a\n\n\nb|\n\nc", Op::Up, "b|\n\n\na\n\nc");
		row("down", "a|\n\nb\n", Op::Down, "b\n\na|\n");
		row("down at end", "a\n\nb|\n", Op::Down, "a\n\nb|\n");
		row("up at front", "---\na: b\n---\n\nc|", Op::Up, "---\na: b\n---\n\nc|");
		row("item up", "1. a\n2. b|\n3. c", Op::Up, "1. b|\n2. a\n3. c");
		row("item down with children",
			"- a|\n  - x\n- b",
			Op::Down,
			"- b\n- a|\n  - x");
		row("nested stays",
			"- a\n  - b|\n- c",
			Op::Down,
			"- a\n  - b|\n- c");
		row("past a list",
			"a|\n\n1. b\n2. c\n\nd",
			Op::Down,
			"1. b\n2. c\n\na|\n\nd");
		row("out of a list", "a\n\n- b|\n- c", Op::Up, "- b|\n\na\n\n- c");
		row("heading over text", "# a|\nb", Op::Down, "b\n# a|");
		row("text over heading", "# a\nb|\n\nc", Op::Up, "b|\n# a\n\nc");
		row("tight text", "a\n- b|\n\nc", Op::Up, "- b|\n\na\n\nc");
		row("table", "| a |\n| - |\n\nb$", Op::Down, {});
		row("ten",
			"9. a\n   x\n10. b|\n    y",
			Op::Up,
			"9. b|\n    y\n10. a\n    x");
	}
	void blocks()
	{
		QFETCH(QString, before);
		QFETCH(int, op);
		QFETCH(QString, after);
		if (after.isEmpty())
		{
			const QString source = "| a |\n| - |\n\nb";
			set(source, 2);
			page().editBlock(Op::Down);
			QCOMPARE(page().source(), "b\n\n| a |\n| - |");
			undone(source);
			return;
		}
		put(before);
		const auto source = page().source();
		page().editBlock(Op(op));
		QCOMPARE(now(), after);
		if (page().source() != source)
			undone(source);
	}
	void turning_data()
	{
		QTest::addColumn<QString>("before");
		QTest::addColumn<int>("form");
		QTest::addColumn<int>("level");
		QTest::addColumn<QString>("after");
		const auto row = [](const char* name,
							const QString& before,
							Form form,
							int level,
							const QString& after)
		{ QTest::newRow(name) << before << int(form) << level << after; };
		row("heading", "a|\nb", Form::Heading, 2, "## a b|");
		row("plain", "## a ##|\nb", Form::Paragraph, 0, "a|\n\nb");
		row("underlined", "a|\n---\n", Form::Paragraph, 0, "a|\n");
		row("code", "a `b`|\nc", Form::Code, 0, "```\na `b`|\nc\n```");
		row("long fence", "a ```` b|", Form::Code, 0, "`````\na ```` b|\n`````");
		row("from code", "```c\nx|\n\ny\n```", Form::Paragraph, 0, "x|\n\ny");
		row("math", "x|", Form::Math, 0, "$$\nx|\n$$");
		row("quote", "a|\nb\n\nc", Form::Quote, 0, "> a|\n> b\n\nc");
		row("from quote",
			"> a|\n>\n> b",
			Form::Paragraph,
			0,
			"a|\n\nb");
		row("list", "a|\nb", Form::Bullets, 0, "- a|\n  b");
		row("numbers",
			"- a\n  - x\n- [ ] b|",
			Form::Numbers,
			0,
			"1. a\n   - x\n2. b|");
		row("tasks", "1. a|\n2. [x] b", Form::Tasks, 0, "- [ ] a|\n- [x] b");
		row("out of list",
			"- a\n- b|\n  - x\n- c",
			Form::Paragraph,
			0,
			"- a\n\nb|\n\n- x\n- c");
		row("html", "a|", Form::Html, 0, "<div>\na|\n</div>");
		row("from html", "<div>\na|\n</div>", Form::Paragraph, 0, "a|");
		row("empty", "|", Form::Heading, 3, "### |");
		row("nested",
			"- a\n  - b|",
			Form::Code,
			0,
			"- a\n  ```\n  b|\n  ```");
	}
	void turning()
	{
		QFETCH(QString, before);
		QFETCH(int, form);
		QFETCH(int, level);
		QFETCH(QString, after);
		put(before);
		const auto source = page().source();
		page().turnInto(Form(form), level);
		QCOMPARE(now(), after);
		if (page().source() != source)
			undone(source);
	}
	void oddBlocks()
	{
		// HTML right below an item is a block of its own beside it.
		for (const QString source :
			 { "1. n\n</div>", "\n1. n\n</div>\n2. m", "- a\n<div>\n- b" })
			for (int at = 0; at <= source.size(); at += 3)
				for (const auto op : { Op::Duplicate, Op::Remove, Op::Up, Op::Down })
				{
					set(source, at);
					page().editBlock(op);
					if (page().source() != source)
						undone(source);
				}
		// Undo removes the line that had the cursor.
		put("- x|");
		page().editBlock(Op::SpaceAfter);
		page().undo();
		page().redo();
		page().jump(5);
		page().undo();
		QCOMPARE(page().source(), "- x");
		put("a\n\n|- q");
		type("(");
		QCOMPARE(page().source(), "a\n\n(- q");
		undone("a\n\n- q");
	}
	void turningRefused()
	{
		const QString table = "| a |\n| - |\n";
		set(table, 2);
		page().turnInto(Form::Code);
		QCOMPARE(page().source(), table);
		put("a|");
		page().setReadOnly(true);
		page().turnInto(Form::Code);
		page().editBlock(Op::Duplicate);
		page().toggleLoose();
		QCOMPARE(page().source(), "a");
		page().setReadOnly(false);
	}
	void copying()
	{
		put("- a\n  - **b**|\n    c\n- d");
		page().copyBlock(Editor::CopyKind::Markdown);
		QCOMPARE(QApplication::clipboard()->text(), "- **b**\n  c");
		page().copyBlock(Editor::CopyKind::Html);
		QVERIFY(QApplication::clipboard()->text().contains("<strong>b</strong>"));
		page().copyBlock(Editor::CopyKind::Rich);
		QVERIFY(QApplication::clipboard()->mimeData()->hasHtml());
		QCOMPARE(now(), "- a\n  - **b**|\n    c\n- d");
	}

	void notation()
	{
		prefer(
		  [](Preferences& p)
		  {
			  p.bulletMarker = "*";
			  p.orderedDelimiter = ")";
			  p.headingStyle = "setext";
			  p.looseLists = true;
		  });
		put("|a\nb|");
		page().makeList(Form::Bullets);
		QCOMPARE(page().source(), "* a\n\n* b");
		undone("a\nb");
		put("|a\nb|");
		page().makeList(Form::Numbers);
		QCOMPARE(page().source(), "1) a\n\n2) b");
		undone("a\nb");
		put("a|");
		page().makeHeading(1);
		QCOMPARE(now(), "a|\n===");
		page().makeHeading(2);
		QCOMPARE(now(), "a|\n---");
		page().makeHeading(3);
		QCOMPARE(now(), "### a|");
		page().shiftHeading(1);
		QCOMPARE(now(), "a|\n---");
		page().makeHeading(0);
		QCOMPARE(now(), "a|");
		put("a|");
		page().toggleTask();
		QCOMPARE(page().source(), "* [ ] a");
		put("* a|");
		QTest::keyClick(&page(), Qt::Key_Return);
		QCOMPARE(now(), "* a\n\n* |");
		put("* a\n* b|");
		QTest::keyClick(&page(), Qt::Key_Return);
		QCOMPARE(now(), "* a\n* b\n* |");
		PreferenceStore::instance().set({}, false);
		put("a\n===\n|b");
		page().jump(0);
		page().makeHeading(2);
		QCOMPARE(page().source(), "## a\nb");
		put("- a\n\n- b|");
		QTest::keyClick(&page(), Qt::Key_Return);
		QCOMPARE(now(), "- a\n\n- b\n\n- |");
		for (const auto& [type, start] :
			 QList<std::pair<QString, QString>>{ { "+", "+++" },
												 { ";", ";;;" },
												 { "{", "{" },
												 { "-", "---" } })
		{
			prefer([&](Preferences& p) { p.frontMatterType = type; });
			put("|text");
			page().insertFrontMatter();
			const auto source = page().source();
			QVERIFY(source.startsWith(start + "\n"));
			QVERIFY(md::frontMatter(source) >= 3);
			undone("text");
		}
	}
	void looseLists()
	{
		put("1. a\n   - x\n2. b|\n3. c\n\nd");
		const auto source = page().source();
		page().toggleLoose();
		QCOMPARE(now(), "1. a\n   - x\n\n2. b|\n\n3. c\n\nd");
		page().toggleLoose();
		QCOMPARE(now(), "1. a\n   - x\n2. b|\n3. c\n\nd");
		page().undo();
		undone(source);
		put("a|");
		page().toggleLoose();
		QVERIFY(!page().document()->isUndoAvailable());
	}
	void tasks()
	{
		const QString list =
		  "- [ ] a\n  - [ ] b\n  - [ ] c\n    - [ ] d\n- [ ] e";
		put("- [ ] a|\n  - [ ] b\n  - [ ] c\n    - [ ] d\n- [ ] e");
		page().toggleTask();
		QCOMPARE(page().source().count("[x]"), 1);
		undone(list);
		prefer([](Preferences& p) { p.autoCheckTasks = true; });
		page().jump(7);
		page().toggleTask();
		QCOMPARE(page().source(),
				 "- [x] a\n  - [x] b\n  - [x] c\n    - [x] d\n- [ ] e");
		undone(list);
		page().jump(int(list.indexOf('b')));
		page().toggleTask();
		QCOMPARE(page().source().count("[x]"), 1);
		page().jump(int(list.indexOf('d')));
		page().toggleTask();
		QCOMPARE(page().source(),
				 "- [x] a\n  - [x] b\n  - [x] c\n    - [x] d\n- [ ] e");
		page().toggleTask();
		QCOMPARE(page().source(),
				 "- [ ] a\n  - [x] b\n  - [ ] c\n    - [ ] d\n- [ ] e");
	}
	void pastedLinks()
	{
		const auto paste = [this](const QString& text)
		{
			auto mime = new QMimeData;
			mime->setText(text);
			QApplication::clipboard()->setMimeData(mime);
			page().pasteRich();
		};
		put("see |this| now");
		paste(" https://example.com/a_(b)\n");
		QCOMPARE(now(), "see [this](https://example.com/a_(b))| now");
		undone("see this now");
		put("see |this| now");
		paste("https://example.com/a(b");
		QCOMPARE(page().source(), "see [this](<https://example.com/a(b>) now");
		for (const auto& [before, text, after] :
			 QList<std::array<QString, 3>>{
			   { "a |b| c", "two words", "a two words| c" },
			   { "a |b\nc|", "https://x.fi", "a https://x.fi|" },
			   { "|https://a.fi|", "https://x.fi", "https://x.fi|" },
			   { "[|a|](b)", "https://x.fi", "[https://x.fi|](b)" },
			   { "a |", "https://x.fi", "a https://x.fi|" },
			   { "|a]|", "https://x.fi", "[a\\]](https://x.fi)|" } })
		{
			put(before);
			paste(text);
			QCOMPARE(now(), after);
		}
		put("a |b| c");
		page().pasteText("https://x.fi");
		QCOMPARE(page().source(), "a https://x.fi c");
	}

	void tableMoves()
	{
		const QString table = "| a | b | c |\n| :-- | --- | --: |\n| 1 | 2 | 3 "
							  "|\n| 4 | 5 | 6 |\n| 7 | 8 | 9 |";
		set("x\n\n" + table + "\n\ny", 5);
		page().moveTableRow(2, 4);
		QCOMPARE(page().source(),
				 "x\n\n| a | b | c |\n| :-- | --- | --: |\n| 4 | 5 | 6 |\n| 7 "
				 "| 8 | 9 |\n| 1 | 2 | 3 |\n\ny");
		undone("x\n\n" + table + "\n\ny");
		page().jump(5);
		page().moveTableColumn(0, 2);
		QCOMPARE(page().source(),
				 "x\n\n| b | c | a |\n| --- | --: | :-- |\n| 2 | 3 | 1 |\n| 5 "
				 "| 6 | 4 |\n| 8 | 9 | 7 |\n\ny");
		undone("x\n\n" + table + "\n\ny");
		page().moveTableRow(1, 2);
		page().moveTableRow(2, 9);
		page().moveTableColumn(0, 3);
		QCOMPARE(page().source(), "x\n\n" + table + "\n\ny");

		// The same by dragging the handles.
		const auto cell = [this](int row, int column)
		{
			const auto block = page().document()->findBlockByNumber(2 + row);
			const auto rect =
			  page().document()->documentLayout()->blockBoundingRect(block);
			return QPoint(
			  page().viewport()->width() * (2 * column + 1) / 6,
			  int(rect.top()) - page().verticalScrollBar()->value() + 18);
		};
		move(cell(2, 0));
		const auto rows = page().findChild<QWidget*>("rowHandle");
		const auto columns = page().findChild<QWidget*>("columnHandle");
		QVERIFY(rows && columns && !rows->isHidden() && !columns->isHidden());
		drag(rows, cell(4, 0) + QPoint(0, 12));
		QVERIFY(page().source().endsWith("| 7 | 8 | 9 |\n| 1 | 2 | 3 |\n\ny"));
		QVERIFY(rows->isHidden());
		undone("x\n\n" + table + "\n\ny");
		move(cell(0, 2));
		QVERIFY(rows->isHidden());
		drag(columns, cell(0, 0) - QPoint(60, 0));
		QVERIFY(page().source().startsWith("x\n\n| c | a | b |"));
		undone("x\n\n" + table + "\n\ny");
		page().setReadOnly(true);
		move(cell(2, 0));
		QVERIFY(rows->isHidden());
		page().setReadOnly(false);
	}
	void blockHandle()
	{
		put("|one\n\ntwo\n\n1. x\n2. y\n3. z\n\nend");
		const auto source = page().source();
		const auto at = [&](const QString& text)
		{ return cursorBox(int(source.indexOf(text))).center(); };
		move(at("one"));
		const auto handle = page().findChild<QWidget*>("blockHandle");
		QVERIFY(handle && !handle->isHidden());
		QVERIFY(handle->geometry().right() < page().viewport()->x());
		drag(handle, at("end") + QPoint(0, 12));
		QCOMPARE(page().source(), "two\n\n1. x\n2. y\n3. z\n\nend\n\none");
		undone(source);
		// Over a list, a paragraph goes above or below all of it.
		move(at("one"));
		drag(handle, at("z") + QPoint(0, 6));
		QCOMPARE(page().source(), "two\n\n1. x\n2. y\n3. z\n\none\n\nend");
		undone(source);
		move(at("z"));
		drag(handle, at("x") - QPoint(0, 8));
		QCOMPARE(page().source(), "one\n\ntwo\n\n1. z\n2. x\n3. y\n\nend");
		undone(source);
		// Dropped where it was
		move(at("two"));
		drag(handle, at("two") + QPoint(50, 3));
		QVERIFY(!page().document()->isUndoAvailable());
		// A click offers the commands for this block.
		QSignalSpy menu(&page(), &Editor::blockMenu);
		move(at("two"));
		QTest::mouseClick(handle, Qt::LeftButton);
		QCOMPARE(menu.size(), 1);
		QCOMPARE(page().textCursor().block().text(), "two");
		if (auto open = QApplication::activePopupWidget())
			open->close();
		move(at("two"));
		type("!");
		QVERIFY(handle->isHidden());
		page().setReadOnly(true);
		move(at("one"));
		QVERIFY(handle->isHidden());
		page().setReadOnly(false);
	}

	void linkHints()
	{
		const auto card = [this] { return page().findChild<HoverCard*>(); };
		const auto shown = [&] { return card() && !card()->isHidden(); };
		const auto button = [&](const QString& name) -> QToolButton*
		{
			for (auto item : card()->findChildren<QToolButton*>())
				if (item->text() == name && !item->isHidden())
					return item;
			return nullptr;
		};
		put("|x\n\nsee [the page](https://a.fi/x \"T\") and[^1]\n\n[^1]: Some "
			"*text*\n    more");
		const auto source = page().source();
		const auto over = [&](const QString& text)
		{ return cursorBox(int(source.indexOf(text)) + 1).center(); };
		move(over("see"));
		QTest::qWait(500);
		QVERIFY(!shown());
		move(over("the page"));
		QTRY_VERIFY(shown());
		QVERIFY(page().hasFocus());
		QSignalSpy opened(&page(), &Editor::linkRequested);
		disconnect(&page(), &Editor::linkRequested, window.get(), nullptr);
		QVERIFY(button("Open"));
		button("Open")->click();
		QCOMPARE(opened.value(0).value(0).toUrl(), QUrl("https://a.fi/x"));
		move(over("see"));
		move(over("the page"));
		QTRY_VERIFY(shown());
		button("Edit")->click();
		const auto line = card()->findChild<QLineEdit*>();
		QCOMPARE(line->text(), "https://a.fi/x");
		line->setText("https://b.fi/a b");
		QTest::keyClick(line, Qt::Key_Return);
		QVERIFY(page().source().contains(
		  "[the page](<https://b.fi/a%20b> \"T\")"));
		undone(source);
		move(over("see"));
		move(over("the page"));
		QTRY_VERIFY(shown());
		button("Remove Link")->click();
		QVERIFY(page().source().contains("see the page and[^1]"));
		undone(source);
		move(over("see"));
		QTRY_VERIFY(!shown());
		move(over("1]"));
		QTRY_VERIFY(shown());
		QCOMPARE(card()->findChild<QLabel*>()->text(), "Some text more");
		QVERIFY(!button("Edit") && !button("Remove Link"));
		button("Go to Note")->click();
		QVERIFY(page().textCursor().block().text().startsWith("[^1]:"));
	}
	void contextMenus()
	{
		put("some |words| here");
		QMenu menu;
		menu.addAction("Old");
		emit page().contextMenu(&menu);
		QStringList names;
		for (const auto action : menu.actions())
			names.append(action->text());
		for (const auto name :
			 { "Cut", "Copy", "Paste", "F&ormat", "Block", "Copy as Markdown" })
			QVERIFY2(names.contains(name), name);
		QVERIFY(!names.contains("Old"));
		const QString table = "| a |\n| - |\n| b |\n";
		set(table, 2);
		emit page().tableMenu({ 10, 10 });
		auto open = QApplication::activePopupWidget();
		QVERIFY(open);
		names.clear();
		for (const auto action : open->actions())
			names.append(action->text());
		QVERIFY(names.contains("Table") && names.contains("Cut"));
		open->close();
	}
	void trimming()
	{
		const QString text =
		  "a\n\n```c\n\n\nx\n\ny\n\n```\n\n```\n\n```\n\nb\n";
		put("a|\n\n```c\n\n\nx\n\ny\n\n```\n\n```\n\n```\n\nb\n");
		page().trimCode();
		QCOMPARE(page().source(), text);
		prefer([](Preferences& p) { p.trimCodeBlocks = true; });
		page().trimCode();
		QCOMPARE(now(), "a|\n\n```c\nx\n\ny\n```\n\n```\n\n```\n\nb\n");
		undone(text);
		// Not in the code that is being written.
		page().jump(int(text.indexOf('x')));
		page().trimCode();
		QCOMPARE(page().source(), text);
		page().jump(int(text.indexOf('b')));
		page().trimCode();
		QCOMPARE(now(), "a\n\n```c\nx\n\ny\n```\n\n```\n\n```\n\n|b\n");
	}
	void draggedText()
	{
		put("one |**two**| three *four*");
		const auto before = page().source();
		std::unique_ptr<QMimeData> mime;
		struct Reader final : QTextEdit
		{
			using QTextEdit::createMimeDataFromSelection;
		};
		mime.reset((page().*&Reader::createMimeDataFromSelection)());
		QCOMPARE(mime->text(), "**two**");
		QVERIFY(mime->hasFormat("application/x-marketta-markdown"));
		// Cutting and pasting keeps the Markdown as it is.
		page().cut();
		QCOMPARE(page().source(), "one  three *four*");
		page().moveCursor(QTextCursor::End);
		page().pasteRich();
		QCOMPARE(page().source(), "one  three *four***two**");
		page().undo();
		page().undo();
		QCOMPARE(page().source(), before);
		// Dropped text arrives as it was, not converted from its formats.
		const auto at = cursorBox(0).center();
		QDragEnterEvent enter(
		  at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(page().viewport(), &enter);
		QVERIFY(enter.isAccepted());
		QDropEvent drop(
		  at, Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
		QApplication::sendEvent(page().viewport(), &drop);
		QCOMPARE(page().source(), "**two**" + before);
	}
	void commandsHaveKeys()
	{
		QHash<QKeySequence, QString> seen;
		for (const auto action : window->commands())
			for (const auto& keys : action->shortcuts())
			{
				const auto name = action->property("command").toString();
				QVERIFY2(!seen.contains(keys),
						 qPrintable(name + " and " + seen.value(keys)));
				seen.insert(keys, name);
			}
	}
};
QTEST_MAIN(EditingTests)
#include "editing_tests.moc"
