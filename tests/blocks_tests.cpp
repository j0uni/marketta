#include "editor.h"
#include "preferences.h"
#include "structure.h"
#include "window.h"
#include <QAbstractTextDocumentLayout>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QtTest/QTest>

// Blocks that need more than one line, and the agreement between what the
// editor shows and what it exports.
class BlocksTests final : public QObject
{
	Q_OBJECT
	static QString body(const QString& source)
	{
		const auto page = md::html(source, themes().first(), false);
		const auto start = page.indexOf("<body>\n") + 7;
		return page.sliced(start, page.size() - start - 14);
	}
	static void open(Editor& e, const QString& text, const QString& path = {})
	{
		TextFile file;
		file.text = text;
		e.resize(700, 600);
		e.apply(themes().first(), 1);
		e.load(file, path);
		e.show();
	}
	template<typename F>
	static void prefer(F&& change)
	{
		auto next = preferences();
		change(next);
		PreferenceStore::instance().set(next, false);
	}
	static QTextBlock line(const Editor& e, int number)
	{
		return e.document()->findBlockByNumber(number);
	}
	static QTextCharFormat formatAt(const Editor& e, int number, int column)
	{
		for (const auto& range : line(e, number).layout()->formats())
			if (column >= range.start && column < range.start + range.length)
				return range.format;
		return {};
	}
	static bool hidden(const Editor& e, int number, int column)
	{
		return formatAt(e, number, column).foreground().color().alpha() == 0;
	}
	static QString shown(const Editor& e)
	{
		QString result;
		for (auto b = e.document()->begin(); b.isValid(); b = b.next())
			result += b.isVisible() ? '1' : '0';
		return result;
	}
	static double height(const Editor& e, int number)
	{
		auto next = line(e, number).next();
		while (!next.isVisible())
			next = next.next();
		const auto layout = e.document()->documentLayout();
		return layout->blockBoundingRect(next).top() -
			   layout->blockBoundingRect(line(e, number)).top();
	}
	// HTML from the tokens of the editor, for one paragraph.
	static QString fromTokens(const QString& text)
	{
		QString result;
		const auto tokens = md::inlineTokens(text, 0, {});
		QList<bool> skipped(text.size() + 1, false);
		QList<QString> begins(text.size() + 1), ends(text.size() + 1);
		for (const auto& token : tokens)
		{
			QString tag;
			switch (token.kind)
			{
				case md::Inline::Strong:
					tag = "strong";
					break;
				case md::Inline::Emphasis:
					tag = "em";
					break;
				case md::Inline::StrongEmphasis:
					tag = "em><strong";
					break;
				case md::Inline::Code:
					tag = "code";
					break;
				case md::Inline::Strike:
					tag = "del";
					break;
				case md::Inline::Mark:
					tag = "mark";
					break;
				case md::Inline::Link:
				case md::Inline::Address:
					tag = "a";
					break;
				default:
					break;
			}
			const int end = token.start + token.length;
			for (int i = 0; i < token.left; ++i)
				skipped[token.start + i] = true;
			for (int i = 0; i < token.right; ++i)
				skipped[end - 1 - i] = true;
			if (tag.isEmpty())
				continue;
			begins[token.start + token.left] += '<' + tag + '>';
			ends[end - token.right].prepend(
			  tag == "em><strong" ? "</strong></em>" : "</" + tag + '>');
		}
		for (int i = 0; i <= text.size(); ++i)
		{
			result += ends.at(i) + begins.at(i);
			if (i < text.size() && !skipped.at(i))
				result += QString(text.at(i)).toHtmlEscaped();
		}
		return result;
	}

  private slots:
	void initTestCase()
	{
#ifdef Q_OS_MACOS
		// The font of the app, which decides the heights.
		QApplication::setFont(QFont("Helvetica Neue", 13));
#endif
		usual = preferences();
	}
	void cleanup() { PreferenceStore::instance().set(usual, false); }

	void emphasis_data()
	{
		QTest::addColumn<QString>("source");
		// From section 6.2 of the CommonMark specification.
		for (const auto& text : { "*foo bar*",
								  "a * foo bar*",
								  "a*\"foo\"*",
								  "*$*alpha.",
								  "foo*bar*",
								  "5*6*78",
								  "_foo bar_",
								  "_ foo bar_",
								  "a_\"foo\"_",
								  "foo_bar_",
								  "5_6_78",
								  "aa_\"bb\"_cc",
								  "foo-_(bar)_",
								  "_foo*",
								  "*foo bar *",
								  "*foo bar\n*",
								  "*(*foo)",
								  "*(*foo*)*",
								  "*foo*bar",
								  "_foo bar _",
								  "_(_foo)",
								  "_(_foo_)_",
								  "_foo_bar",
								  "_foo_bar_baz_",
								  "_(bar)_.",
								  "**foo bar**",
								  "** foo bar**",
								  "a**\"foo\"**",
								  "foo**bar**",
								  "__foo bar__",
								  "__ foo bar__",
								  "__\nfoo bar__",
								  "a__\"foo\"__",
								  "foo__bar__",
								  "5__6__78",
								  "__foo, __bar__, baz__",
								  "foo-__(bar)__",
								  "**foo bar **",
								  "**(**foo)",
								  "*(**foo**)*",
								  "**Gomphocarpus (*Gomphocarpus physocarpus*, "
								  "syn.\n*Asclepias physocarpa*)**",
								  "**foo \"*bar*\" foo**",
								  "**foo**bar",
								  "__foo bar __",
								  "__(__foo)",
								  "_(__foo__)_",
								  "__foo__bar",
								  "__foo__bar__baz__",
								  "__(bar)__.",
								  "*foo [bar](/url)*",
								  "*foo\nbar*",
								  "_foo __bar__ baz_",
								  "_foo _bar_ baz_",
								  "__foo_ bar_",
								  "*foo *bar**",
								  "*foo **bar** baz*",
								  "*foo**bar**baz*",
								  "*foo**bar*",
								  "***foo** bar*",
								  "*foo **bar***",
								  "*foo**bar***",
								  "foo***bar***baz",
								  "foo******bar*********baz",
								  "*foo **bar *baz* bim** bop*",
								  "*foo [*bar*](/url)*",
								  "** is not an empty emphasis",
								  "**** is not an empty strong emphasis",
								  "**foo [bar](/url)**",
								  "**foo\nbar**",
								  "__foo _bar_ baz__",
								  "__foo __bar__ baz__",
								  "____foo__ bar__",
								  "**foo **bar****",
								  "**foo *bar* baz**",
								  "**foo*bar*baz**",
								  "***foo* bar**",
								  "**foo *bar***",
								  "**foo *bar **baz**\nbim* bop**",
								  "**foo [*bar*](/url)**",
								  "__ is not an empty emphasis",
								  "foo ***",
								  "foo *\\**",
								  "foo *_*",
								  "foo *****",
								  "foo **\\***",
								  "foo **_**",
								  "**foo*",
								  "*foo**",
								  "***foo**",
								  "****foo*",
								  "**foo***",
								  "*foo****",
								  "foo ___",
								  "foo _\\__",
								  "foo _*_",
								  "foo __\\___",
								  "__foo_",
								  "_foo__",
								  "___foo__",
								  "__foo___",
								  "**foo**",
								  "*_foo_*",
								  "__foo__",
								  "_*foo*_",
								  "****foo****",
								  "______foo______",
								  "***foo***",
								  "_____foo_____",
								  "*foo _bar* baz_",
								  "*foo __bar *baz bim__ bam*",
								  "**foo **bar baz**",
								  "*foo *bar baz*",
								  "*[bar*](/url)",
								  "_foo [bar_](/url)",
								  "**a<https://foo.bar/?q=**>",
								  "*a `*`*",
								  "_a `_`_",
								  // Marks beyond the specification.
								  "a~~b~~c ~~ d~~ ~~e ~~",
								  "a==b==c == d== ==e ==",
								  "~~a **b** c~~ ==d *e*==",
								  "**a ~~b** c~~",
								  "中文**\"加粗\"**中文",
								  "**来源：**2013年",
								  "中文__加粗__中文 a__b__c",
								  "a**中文**b *（x）*中",
								  "한국어**(강조)**는 ~~「x」~~",
								  "ｶﾅ**“x”**。**y**" })
			QTest::newRow(text) << QString(text);
	}
	void emphasis()
	{
		QFETCH(QString, source);
		auto page = body(source);
		page.replace(QRegularExpression("<a [^>]*>"), "<a>");
		for (const bool lenient : { true, false })
		{
			prefer([&](Preferences& p) { p.cjkEmphasis = lenient; });
			page = body(source);
			page.replace(QRegularExpression("<a [^>]*>"), "<a>");
			QCOMPARE("<p>" + fromTokens(source) + "</p>\n", page);
		}
	}
	void eastAsianEmphasis()
	{
		QCOMPARE(body("中文**\"加粗\"**中文"),
				 "<p>中文<strong>&quot;加粗&quot;</strong>中文</p>\n");
		QCOMPARE(body("**来源：**2013年"),
				 "<p><strong>来源：</strong>2013年</p>\n");
		prefer([](Preferences& p) { p.cjkEmphasis = false; });
		QCOMPARE(body("**来源：**2013年"), "<p>**来源：**2013年</p>\n");
	}
	void math()
	{
		QVERIFY(body("a $`x^2`$ b").contains(">x²</span>"));
		QVERIFY(body("`$` and `$`").contains("<code>$</code>"));
		const QString text = R"(\(x^2\) and \[y^2\], \\(z^2\\))";
		QVERIFY(!body(text).contains("²"));
		prefer(
		  [](Preferences& p)
		  { p.mathSingleBackslash = p.mathDoubleBackslash = true; });
		QVERIFY(body(text).contains("<span class=\"math\">x²</span>"));
		QVERIFY(body(text).contains("<div align=\"center\">y²</div>"));
		QVERIFY(body(text).contains(">z²</span>"));
		QVERIFY(body("a \\(x\ny^2\\) b").contains(">x y²</span>"));
		// Lines of a formula that look like other blocks.
		const auto block = body("a\n\\[\nx\n= y^2\n- z\n\\]\nb");
		QVERIFY(block.contains("x<br>= y²<br>- z"));
		QVERIFY(!block.contains("<h1") && !block.contains("<ul"));
		QVERIFY(body("\\\\[x\n+ y^2\\\\]").contains("x<br>+ y²</div>"));
		// Text and code that only look like formulas.
		QCOMPARE(body("\\[ open\n\ntext"), "<p>[ open</p>\n<p>text</p>\n");
		QCOMPARE(body("`\\(x\\)` \\\\\\(a"),
				 "<p><code>\\(x\\)</code> \\(a</p>\n");
		QVERIFY(body("```\n\\[\nx\n\\]\n```").contains("\\[\nx\n\\]\n</code>"));
		prefer([](Preferences& p) { p.mathDollars = p.mathGfm = false; });
		QCOMPARE(body("$a^2$ $`b`$"), "<p>$a^2$ $<code>b</code>$</p>\n");
		QCOMPARE(body("$$\nx\n$$"), "<p>$$\nx\n$$</p>\n");
	}
	void mathBlocks()
	{
		prefer(
		  [](Preferences& p)
		  { p.mathSingleBackslash = p.mathDoubleBackslash = true; });
		const QString text = "a\n\\[\nx^2\n\\]\nb\n\\\\[ y\n+ 1 \\\\]\n"
							 "```math\nz\n```\n\\[ no\n\nend *i*\n";
		const auto found = md::formulas(text, 10);
		QCOMPARE(found.size(), 3);
		QCOMPARE(found.at(0).source.trimmed(), "x^2");
		QCOMPARE(found.at(1).source.simplified(), "y + 1");
		QCOMPARE(found.at(2).source, "z");
		Editor e(nullptr);
		open(e, text);
		QCOMPARE(shown(e), "11001101001111");
		QVERIFY2(height(e, 1) > 30,
				 qPrintable(QString::number(height(e, 1))));
		QVERIFY(formatAt(e, 12, 5).fontItalic());
		// The source is shown where the cursor is.
		e.jump(int(text.indexOf("x^2")));
		QCOMPARE(shown(e), "11111101001111");
		QVERIFY(!hidden(e, 2, 0));
		QVERIFY(!e.viewport()->grab().isNull());
		QCOMPARE(e.source(), text);
		prefer([](Preferences& p) { p.mathSingleBackslash = false; });
		QCOMPARE(shown(e), "11111101001111");
		QVERIFY(hidden(e, 1, 0));
		QVERIFY(!hidden(e, 1, 1));
		// Return adds the end once.
		prefer([](Preferences& p) { p.mathSingleBackslash = true; });
		open(e, "\\[");
		e.jump(2);
		QTest::keyClick(&e, Qt::Key_Return);
		QCOMPARE(e.source(), "\\[\n\n\\]");
		QTest::keyClicks(&e, "x");
		QCOMPARE(e.source(), "\\[\nx\n\\]");
	}
	void inlineDiff()
	{
		QCOMPARE(body("{+ a +}"), "<p>{+ a +}</p>\n");
		prefer([](Preferences& p) { p.inlineDiff = true; });
		const auto page = body("{+ *a* +} [+b+] {- :tada: -} [-<b>-]");
		QCOMPARE(page.count("<ins style=\"background-color:rgba(63"), 2);
		QCOMPARE(page.count("<del style=\"background-color:rgba(209"), 2);
		QVERIFY(page.contains("> *a* </ins>"));
		QVERIFY(page.contains("> :tada: </del>"));
		QVERIFY(page.contains(">&lt;b&gt;</del>"));
		for (const QString text :
			 { "{+ +} {++}", "{+ a +]", "`{+ a +}`", "{+ a\nb +}" })
		{
			QVERIFY2(!body(text).contains("<ins"), qPrintable(text));
			for (const auto& token : md::inlineTokens(text, 0, {}))
				QVERIFY(token.kind != md::Inline::Inserted);
		}
		QVERIFY(body("- [ ] {-a-}").contains("☐ <del"));
	}
	void colors()
	{
		QCOMPARE(
		  body("<span style=\"color:red;position:fixed;background-color:"
			   "rgba(1,2,3,.5)\">x</span>"),
		  "<p><span style=\"color:#ff0000;background-color:rgba(1,2,3,0.502)"
		  "\">x</span></p>\n");
		for (const QString bad :
			 { "color:url(http://e.com)",
			   "color:expression(alert(1))",
			   "color:red\"onclick=\"x",
			   "background:url(x)",
			   "color:#f00;}</style><script>",
			   "background-image:url(x)" })
		{
			const auto page =
			  body("<span style='" + bad + "'>x</span>");
			QVERIFY2(!page.contains("url") && !page.contains("onclick") &&
					   !page.contains("script") && !page.contains("express"),
					 qPrintable(page));
		}
	}
	void switches()
	{
		prefer(
		  [](Preferences& p)
		  {
			  p.superSubScript = p.highlight = p.footnotes = p.alerts = false;
			  p.renderHtml = false;
		  });
		QCOMPARE(body("x^2^ H~2~O ==m=="), "<p>x^2^ H~2~O ==m==</p>\n");
		QVERIFY(!body("a[^1]\n\n[^1]: n").contains("<sup>"));
		QVERIFY(!body("> [!NOTE]\n> x").contains("class=\"alert"));
		QCOMPARE(body("<u>a</u> *b*"),
				 "<p>&lt;u&gt;a&lt;/u&gt; <em>b</em></p>\n");
		Editor e(nullptr);
		open(e, "x\n> [!NOTE]\n> y\n\n<div>\n*a*\n</div>\n");
		QVERIFY(!md::quoteAlert(line(e, 1)));
		QCOMPARE(shown(e), "11111111");
		QVERIFY(formatAt(e, 5, 1).fontItalic());
	}
	void softBreaks()
	{
		QCOMPARE(body("a\nb"), "<p>a\nb</p>\n");
		prefer([](Preferences& p) { p.softBreakAsSpace = true; });
		QCOMPARE(body("a\nb  \nc"), "<p>a b<br>\nc</p>\n");
	}

	void listMarks()
	{
		const auto text = [](const QString& mark, int style = -1)
		{
			const auto read = md::readListMark(mark + "  x", style);
			return read ? QString::number(read->value) + ' ' + read->text()
						: QString{};
		};
		QCOMPARE(text("iv."), "4 iv.");
		QCOMPARE(text("i)"), "1 i)");
		QCOMPARE(text("C."), "3 C.");
		QCOMPARE(text("(XII)"), "12 (XII)");
		QCOMPARE(text("(7)"), "7 (7)");
		QCOMPARE(text("#."), "1 #.");
		QCOMPARE(text("v."), "22 v.");
		QCOMPARE(text("v.", md::readListMark(u"i. ")->style), "5 v.");
		for (const auto& wrong : { "foo.", "iIi.", "ab)", "(a.", "a", "1a." })
			QCOMPARE(text(wrong), QString{});
		QVERIFY(!md::readListMark(u"B. Russell"));
		QVERIFY(!md::readListMark(u"p. 5"));
		QVERIFY(md::readListMark(u"p. x"));
		// The pattern of the editor and the parser take the same marks.
		prefer([](Preferences& p) { p.fancyLists = true; });
		for (const QString mark :
			 { "a.", "B.", "iv)", "(c)", "#.", "(#)", "(12)", "MCM.", "12.",
			   "foo.", "iIi.", "x", "(a.", "()", "p.", "mix.", "IIX.", "zz)" })
			for (const QString rest : { " x", "  x", " 5", "x", "\tx" })
				QVERIFY2(md::list.match(mark + rest).hasMatch() ==
						   md::readListMark(mark + rest).has_value(),
						 qPrintable(mark + rest));
	}
	void fancyListsExported()
	{
		QCOMPARE(body("a. x\nb. y"), "<p>a. x\nb. y</p>\n");
		prefer([](Preferences& p) { p.fancyLists = true; });
		QCOMPARE(body("a. x\nb. y"),
				 "<ol type=\"a\">\n<li>x</li>\n<li>y</li>\n</ol>\n");
		QCOMPARE(body("IV) x\nV) y"),
				 "<ol start=\"4\" type=\"I\">\n<li>x</li>\n<li>y</li>\n</ol>\n");
		QCOMPARE(body("h. x\ni. y\n\nz").count("<ol"), 1);
		QCOMPARE(body("#. x\n#. y"),
				 "<ol>\n<li>x</li>\n<li>y</li>\n</ol>\n");
		QCOMPARE(body("(1) x\n(2) y").count("<li>"), 2);
		QCOMPARE(body("a. x\na) y").count("<ol"), 2);
		QCOMPARE(body("1. x\n2. y"), "<ol>\n<li>x</li>\n<li>y</li>\n</ol>\n");
		QCOMPARE(body("I.  a\n    A.  b\n        1. c\nII. d").count("<ol"), 3);
		// Text.
		for (const QString plain :
			 { "B. Russell", "see p. 5", "text\na. x", "e.g. x", "p. 5" })
			QVERIFY2(!body(plain).contains("<ol"), qPrintable(plain));
		QCOMPARE(body("- a\n  (2024) b").count("<ol"), 0);
		QCOMPARE(body("- a\n  (1) b").count("<ol"), 1);
	}
	void fancyListsEdited()
	{
		Editor e(nullptr);
		open(e, "a. x\nb. y\n");
		QCOMPARE(line(e, 0).blockFormat().indent(), 0);
		prefer([](Preferences& p) { p.fancyLists = true; });
		QVERIFY(line(e, 0).blockFormat().indent() > 0);
		QVERIFY(!e.document()->isModified());
		const auto enter = [&](const QString& text)
		{
			open(e, text);
			e.jump(int(text.size()));
			QTest::keyClick(&e, Qt::Key_Return);
			return e.source().mid(text.size());
		};
		QCOMPARE(enter("a. x"), "\nb. ");
		QCOMPARE(enter("A.  x"), "\nB.  ");
		QCOMPARE(enter("iv) x"), "\nv) ");
		QCOMPARE(enter("h. x\ni. y"), "\nj. ");
		QCOMPARE(enter("(9) x"), "\n(10) ");
		QCOMPARE(enter("#. x"), "\n#. ");
		QCOMPARE(enter("  c. x"), "\n  d. ");
		QCOMPARE(enter("9. x"), "\n10. ");
		// An empty item ends the list.
		QTest::keyClick(&e, Qt::Key_Return);
		QCOMPARE(e.source(), "9. x\n");
		// Paragraphs stay paragraphs.
		open(e, "text\na. x\n\nB. Russell\n\n- i\n  (2024) x\n");
		QCOMPARE(line(e, 1).blockFormat().indent(), 0);
		QCOMPARE(line(e, 3).blockFormat().indent(), 0);
		QVERIFY(!md::listItem(line(e, 6)).hasMatch());
		// A # shows the number it stands for.
		open(e, "#. a\n#. b\n\n   more\n#. c\n");
		QVERIFY(md::listMark(line(e, 4)));
		QCOMPARE(md::listMark(line(e, 4))->value, 3);
		QCOMPARE(body(e.source()).count("<li>"), 3);
		QVERIFY(!e.viewport()->grab().isNull());
	}
	void outlines()
	{
		prefer([](Preferences& p) { p.fancyLists = true; });
		Editor e(nullptr);
		const auto press =
		  [&](const QString& at, Qt::Key key = Qt::Key_Tab)
		{
			e.jump(int(e.source().indexOf(at)));
			QTest::keyClick(&e, key);
		};
		open(e, "I.  l0\nII. l1\nIII. l2\nIV. l3\nV.  l4\nVI. l5\nVII. l6\n");
		for (int i = 1; i < 7; ++i)
			for (int k = 0; k < i; ++k)
				press("l" + QString::number(i));
		QCOMPARE(e.source(),
				 "I.  l0\n    A.  l1\n        1. l2\n           a. l3\n"
				 "              i. l4\n                 (1) l5\n"
				 "                     (a) l6\n");
		QCOMPARE(e.textCursor().block().text().sliced(
				   e.textCursor().positionInBlock()),
				 "l6");
		QCOMPARE(body(e.source()).count("<ol"), 7);
		for (int k = 0; k < 6; ++k)
			press("l6", Qt::Key_Backtab);
		QVERIFY(e.source().endsWith("(1) l5\nII. l6\n"));
		// One step each, and the numbers after it follow.
		const QString text = "I.  a\nII. b\n    more\nIII. c\n";
		open(e, text);
		press("b");
		QCOMPARE(e.source(), "I.  a\n    A.  b\n        more\nII. c\n");
		e.undo();
		QCOMPARE(e.source(), text);
		e.redo();
		press("b", Qt::Key_Backtab);
		QCOMPARE(e.source().simplified(), text.simplified());
		// The first item has nothing to belong to.
		press("a");
		QVERIFY(e.source().startsWith("I.  a\n"));
		// Other lists use the style of the item around them.
		open(e, "c. x\nd. y\ne. z\n");
		press("y");
		QCOMPARE(e.source(), "c. x\n   a. y\nd. z\n");
		open(e, "#. x\n#. y\n");
		press("y");
		QCOMPARE(e.source(), "#. x\n   #. y\n");
		// Plain lists behave as before.
		open(e, "1. x\n2. y\n");
		press("y");
		QCOMPARE(e.source(), "1. x\n  2. y\n");
	}

	void quotesWithoutSpace()
	{
		Editor e(nullptr);
		open(e, "x\n>a *b*\n>\n>- c\n> > d\n> 1. e\n");
		QVERIFY(hidden(e, 1, 0));
		QVERIFY(formatAt(e, 1, 4).fontItalic());
		QCOMPARE(line(e, 1).blockFormat().indent(), 19);
		QCOMPARE(line(e, 3).blockFormat().indent(), 19 + 30);
		QCOMPARE(line(e, 4).blockFormat().indent(), 19 + 19);
		QCOMPARE(line(e, 5).blockFormat().indent(), 19 + 24);
		QVERIFY(hidden(e, 3, 1));
		QVERIFY(!e.viewport()->grab().isNull());
		// Return continues all marks. On an empty item it removes one.
		const auto enter = [&](const QString& text)
		{
			open(e, text);
			e.jump(int(text.size()));
			QTest::keyClick(&e, Qt::Key_Return);
			return e.source();
		};
		QCOMPARE(enter("> - a"), "> - a\n> - ");
		QCOMPARE(enter("> - "), "> ");
		QCOMPARE(enter("> "), "");
		QCOMPARE(enter("> 1. a"), "> 1. a\n> 2. ");
		QCOMPARE(enter("- > a"), "- > a\n  > ");
		// Checks work in quotes.
		open(e, "> - [ ] a\n");
		e.jump(int(e.source().size()) - 1);
		e.toggleTask();
		QCOMPARE(e.source(), "> - [x] a\n");
	}
	void multilineQuotes()
	{
		const QString text =
		  "a\n>>>\none *i*\n\n- two\n\n```\n>>>\n```\n>>>\nb\n";
		QVERIFY(!body(text).contains("<blockquote>\n<p>one"));
		prefer([](Preferences& p) { p.multilineQuotes = true; });
		const auto page = body(text);
		QCOMPARE(page.count("<blockquote>"), 1);
		QVERIFY(page.contains("<p>one <em>i</em></p>\n<ul>\n<li>two</li>"));
		QVERIFY(page.contains("&gt;&gt;&gt;\n</code></pre>\n</blockquote>"));
		QVERIFY(page.endsWith("<p>b</p>\n"));
		Editor e(nullptr);
		open(e, text);
		const auto quoted = [&]
		{
			QString result;
			for (auto b = e.document()->begin(); b.isValid(); b = b.next())
				result += md::inQuote(b) ? '1' : '0';
			return result;
		};
		QCOMPARE(quoted(), "011111111100");
		QVERIFY(hidden(e, 1, 1) && hidden(e, 9, 1));
		QVERIFY(formatAt(e, 2, 5).fontItalic());
		QCOMPARE(line(e, 2).blockFormat().indent(), 19);
		QCOMPARE(line(e, 4).blockFormat().indent(), 19 + 30);
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.viewport()->grab().isNull());
		// Without its end it is no quote.
		auto c = e.textCursor();
		c.setPosition(line(e, 9).position());
		c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
		c.insertText("x");
		QTRY_COMPARE(quoted(), "000000000000");
		QVERIFY(!body(e.source()).contains("<p>one <em>i</em></p>\n<ul>\n"
										   "<li>two</li>\n</ul>\n</block"));
		e.undo();
		QTRY_COMPARE(quoted(), "011111111100");
		QCOMPARE(e.source(), text);
		open(e, ">>>");
		e.jump(3);
		QTest::keyClick(&e, Qt::Key_Return);
		QCOMPARE(e.source(), ">>>\n\n>>>");
		QCOMPARE(e.textCursor().blockNumber(), 1);
		prefer([](Preferences& p) { p.multilineQuotes = false; });
		QCOMPARE(quoted(), "000");
	}

	void htmlBlocks()
	{
		const auto ranges = [](const QString& text)
		{
			QString result;
			for (const auto& block : md::htmlBlocks(text, 100))
				result += QString::number(block.first) + '-' +
						  QString::number(block.last) + ' ';
			return result.trimmed();
		};
		QCOMPARE(ranges("<div>\na\n</div>\n\nb"), "0-2");
		QCOMPARE(ranges("a\n<div>x</div>\n"), "1-1");
		QCOMPARE(ranges("<!-- a\n\nb -->\nc"), "0-2");
		QCOMPARE(ranges("<!-- a -->\nc"), "0-0");
		QCOMPARE(ranges("<br>\n\n<span>\nx\n</span>\n\na\n<br>\n"), "0-0 2-4");
		QCOMPARE(ranges("<b>x</b> text\n\n`<div>`\n"), "");
		QCOMPARE(ranges("```\n<div>\n```\n<p>end"), "3-3");
		QCOMPARE(ranges("<img src=\"a.png\">\n"), "");
		QVERIFY(md::showsHtml("<div align=\"center\"><b>x</b></div>"));
		for (const auto& wrong : { "<div>",
								   "</div>",
								   "<!-- x -->",
								   "<iframe></iframe>",
								   "<div><video>x</video></div>",
								   "<script>x</script>",
								   "<p>a <b",
								   "<!-- open" })
			QVERIFY2(!md::showsHtml(wrong), wrong);
	}
	void htmlShown()
	{
		const QString text =
		  "a\n\n<div align=\"center\">\n<h2>T</h2>\n<p>p <kbd>K</kbd></p>\n"
		  "# x\n</div>\n\n<iframe src=\"x\">\n</iframe>\n\nb *i*\n";
		Editor e(nullptr);
		open(e, text);
		QCOMPARE(shown(e), "1110000111111");
		QVERIFY(hidden(e, 2, 3));
		QVERIFY2(height(e, 2) > 60,
				 qPrintable(QString::number(height(e, 2))));
		QVERIFY(!hidden(e, 8, 1));
		QVERIFY(formatAt(e, 11, 3).fontItalic());
		// HTML is no Markdown.
		QCOMPARE(md::headingDepth(line(e, 5)), 0);
		QCOMPARE(md::outline(text).size(), 0);
		QCOMPARE(e.source(), text);
		QCOMPARE(e.toPlainText(), text);
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.document()->isUndoAvailable());
		QVERIFY(!e.viewport()->grab().isNull());
		// The cursor opens the source and leaves it closed.
		e.jump(int(text.indexOf("<h2>")));
		QCOMPARE(shown(e), "1111111111111");
		QVERIFY(!hidden(e, 2, 1));
		QTest::keyClicks(&e, "x");
		e.undo();
		e.jump(0);
		QTRY_COMPARE(shown(e), "1110000111111");
		// Clicking does too.
		const auto place = e.document()
							 ->documentLayout()
							 ->blockBoundingRect(line(e, 2))
							 .center()
							 .toPoint();
		QTest::mouseClick(e.viewport(), Qt::LeftButton, {}, { 300, place.y() });
		QCOMPARE(e.textCursor().blockNumber(), 2);
		e.jump(0);
		e.view(true, false, false);
		QCOMPARE(shown(e), "1111111111111");
		e.view(false, false, false);
		QCOMPARE(shown(e), "1110000111111");
		prefer([](Preferences& p) { p.renderHtml = false; });
		QCOMPARE(shown(e), "1111111111111");
	}
	void htmlPictures()
	{
		QTemporaryDir place;
		QImage image(200, 100, QImage::Format_RGB32);
		image.fill(QColor(255, 0, 0));
		QVERIFY(image.save(place.filePath("p.png")));
		Editor e(nullptr);
		open(e,
			 "a\n\n<p align=\"center\">\n<img src=\"p.png\">\n</p>\n\n"
			 "<p><img src=\"missing.png\"></p>\n",
			 place.filePath("n.md"));
		QCOMPARE(shown(e), "11100111");
		QVERIFY2(height(e, 2) > 100,
				 qPrintable(QString::number(height(e, 2))));
		// The picture of a missing file would be empty.
		QVERIFY(!hidden(e, 6, 1));
		QTest::qWait(1);
		const auto shot = e.viewport()->grab().toImage();
		const auto box =
		  e.document()->documentLayout()->blockBoundingRect(line(e, 2));
		const auto ratio = shot.devicePixelRatio();
		QCOMPARE(shot.pixelColor(QPoint(e.viewport()->width() / 2,
										int(box.top()) + 60) *
								 ratio),
				 QColor(255, 0, 0));
	}
	void htmlLinks()
	{
		Editor e(nullptr);
		open(e, "a\n\n<p><a href=\"#t\">link to a place</a></p>\n");
		QSignalSpy links(&e, &Editor::linkRequested);
		const auto top = e.document()
						   ->documentLayout()
						   ->blockBoundingRect(line(e, 2))
						   .top();
		for (int y = 8; y < 40 && links.isEmpty(); y += 4)
			QTest::mouseClick(e.viewport(),
							  Qt::LeftButton,
							  Qt::ControlModifier,
							  { 20, int(top) + y });
		QCOMPARE(links.size(), 1);
		QCOMPARE(links.first().first().toUrl().fragment(), "t");
	}

	void anchors()
	{
		const QString text =
		  "# Same\n# Same\n## Three <a name=\"x-3\"></a>\n`<a id=\"y\">`\n"
		  "```\n<a id=\"y\">\n```\ntext <a id='y'></a>\n<div id=z>q</div>\n";
		const auto at = [&](const QString& name)
		{
			const int position = md::anchorPosition(text, name);
			return position < 0 ? -1 : int(text.first(position).count('\n'));
		};
		QCOMPARE(at("same"), 0);
		QCOMPARE(at("same-1"), 1);
		QCOMPARE(at("three"), 2);
		QCOMPARE(at("x-3"), 2);
		QCOMPARE(at("y"), 7);
		QCOMPARE(at("z"), 8);
		QCOMPARE(at("none"), -1);
		QCOMPARE(at("x.3"), -1);
		QCOMPARE(md::outline(text).at(2).text, "Three");
		const auto page = body(text);
		QVERIFY(page.contains("<h2 id=\"three\">Three <a name=\"x-3\"></a>"));
		Window window(true);
		TextFile file;
		window.editor().replaceSource("[go](#y)\n\n" + text);
		emit window.editor().linkRequested(QUrl("#y"));
		QCOMPARE(window.editor().textCursor().blockNumber(), 9);
	}

	void hostileBlocks_data()
	{
		QTest::addColumn<QString>("source");
		int row = 0;
		for (const QString unit :
			 { "{+ ",	"[- ",	 "\\( ",  "\\[ ",	"\\\\( ", "$`a ",  "$`",
			   "{+",	"中**",	 "中_",	  "==",		"~~",	  "a.\n",  "(1) ",
			   "a. ",	"> ",	 ">",	  "> - ",	"- ",	  "i.\n\n",
			   "\\[\n", "<!--\n", "<p>\n", "<br>\n", ">>>\n",  "<div>\n\n",
			   "#. a\n", "(\n",	 "  a. x\n" })
			QTest::addRow("%d", row++) << unit.repeated(300000 / unit.size());
	}
	void hostileBlocks()
	{
		QFETCH(QString, source);
		prefer(
		  [](Preferences& p)
		  {
			  p.fancyLists = p.inlineDiff = p.multilineQuotes = true;
			  p.mathSingleBackslash = p.mathDoubleBackslash = true;
		  });
		QElapsedTimer timer;
		timer.start();
		(void)body(source);
		(void)md::htmlBlocks(source, 100000);
		(void)md::formulas(source, 1000);
		(void)md::quoteFences(source);
		QVERIFY2(timer.elapsed() < 20000,
				 qPrintable(QString::number(timer.elapsed())));
		Editor e(nullptr);
		open(e, source.first(20000));
		QVERIFY2(timer.elapsed() < 40000,
				 qPrintable(QString::number(timer.elapsed())));
	}

  private:
	Preferences usual;
};
QTEST_MAIN(BlocksTests)
#include "blocks_tests.moc"
