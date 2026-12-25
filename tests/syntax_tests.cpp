#include "editor.h"
#include "preferences.h"
#include <QAbstractTextDocumentLayout>
#include <QElapsedTimer>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTextLayout>
#include <QtTest/QTest>

class SyntaxTests final : public QObject
{
	Q_OBJECT
	static void open(Editor& e, const QString& text)
	{
		TextFile file;
		file.text = text;
		e.resize(700, 600);
		e.load(file, {});
		e.show();
	}
	static QTextCharFormat formatAt(const Editor& e, int line, int column)
	{
		const auto block = e.document()->findBlockByNumber(line);
		for (const auto& range : block.layout()->formats())
			if (column >= range.start && column < range.start + range.length)
				return range.format;
		return {};
	}
	static bool hidden(const Editor& e, int line, int column)
	{
		return formatAt(e, line, column).foreground().color().alpha() == 0;
	}
	static QList<md::Inline> kinds(const QString& line)
	{
		QList<md::Inline> result;
		for (const auto& token :
			 md::inlineTokens(line, 0, { { "ref", "http://r" } }))
			result.append(token.kind);
		return result;
	}

  private slots:
	void tokens()
	{
		using enum md::Inline;
		using Kinds = QList<md::Inline>;
		QCOMPARE(kinds("**b** *i* ***x*** ~~s~~ ==m== `c` <u>u</u>"),
				 Kinds({ Strong,
						 Emphasis,
						 StrongEmphasis,
						 Strike,
						 Mark,
						 Code,
						 Underline }));
		QCOMPARE(kinds("H~2~O x^2^ $a^2$ :tada: [^1]"),
				 Kinds({ Subscript, Superscript, Math, Emoji, Footnote }));
		QCOMPARE(kinds("[a][ref] [ref] [REF][] ![x][ref] [no] [no][no]"),
				 Kinds({ Link, Link, Link, Image }));
		QCOMPARE(kinds("<https://a.b> see https://c.d/e. or www.f.g"),
				 Kinds({ Address, Address, Address }));
		// Text that only looks like markup.
		for (const auto& plain : { "x^2 + y^2",
								   "~a b~",
								   "costs $5 and $10",
								   "10:30:45",
								   ":nothing:",
								   "a_b_c",
								   "2 * 3 * 4",
								   "[ ] [x]",
								   "a ` b",
								   "http://",
								   "~~~" })
			QVERIFY2(kinds(plain).isEmpty(), plain);
		QCOMPARE(kinds("\\*a\\*"), Kinds({ Escape, Escape }));
		QCOMPARE(kinds("``a ` b``"), Kinds({ Code }));
		const auto link =
		  md::inlineTokens("[a](x_(y).md \"T\")", 0, {}).first();
		QCOMPARE(link.target, "x_(y).md");
		QCOMPARE(md::inlineTokens("see https://a.b/c.", 0, {}).first().target,
				 "https://a.b/c");
	}
	void nestedTokens()
	{
		using enum md::Inline;
		using Kinds = QList<md::Inline>;
		QCOMPARE(kinds("**a *b* c** and **d `e` f**"),
				 Kinds({ Strong, Emphasis, Strong, Code }));
		QCOMPARE(kinds("*a **b** c*"), Kinds({ Emphasis, Strong }));
		QCOMPARE(kinds("[**b**](u) **see [x](v)**"),
				 Kinds({ Link, Strong, Strong, Link }));
		QCOMPARE(kinds("**a ~~b ==c== d~~**"), Kinds({ Strong, Strike, Mark }));
		QCOMPARE(kinds("<u>**b**</u>"), Kinds({ Underline, Strong }));
		QCOMPARE(kinds("[![i](p)](u)"), Kinds({ Link, Image }));
		QCOMPARE(kinds("**starts\nends** *x*"), Kinds({ Strong, Emphasis }));
		QCOMPARE(kinds("[**b** no]"), Kinds({ Strong }));
		// Examples from the CommonMark specification.
		QCOMPARE(kinds("*foo**bar*"), Kinds({ Emphasis }));
		QCOMPARE(kinds("*(*foo*)*"), Kinds({ Emphasis, Emphasis }));
		QCOMPARE(kinds("foo_bar_baz ** x** __ y"), Kinds{});
		QCOMPARE(kinds("***a** b*"), Kinds({ Emphasis, Strong }));
		// Text without spaces around the markers.
		QCOMPARE(kinds("中文**\"加粗\"**中文 **来源：**2013年"),
				 Kinds({ Strong, Strong }));
		const auto first = md::inlineTokens("**a *b* c** x", 0, {}).first();
		QCOMPARE(first.start, 0);
		QCOMPARE(first.length, 11);
	}
	void nestedFormats()
	{
		Editor e(nullptr);
		open(e, "x\n\n**a *b* c** and **d `e` f**\n\n[**g**](u)\n");
		const auto line = e.document()->findBlockByNumber(2).text();
		const auto weight = [&](int column)
		{ return formatAt(e, 2, column).fontWeight(); };
		QCOMPARE(weight(2), int(QFont::Bold));
		QCOMPARE(weight(5), int(QFont::Bold));
		QVERIFY(formatAt(e, 2, 5).fontItalic());
		QVERIFY(hidden(e, 2, 0) && hidden(e, 2, 4) && hidden(e, 2, 6));
		QVERIFY(weight(int(line.indexOf("and"))) != int(QFont::Bold));
		QVERIFY(!hidden(e, 2, int(line.indexOf("and"))));
		QCOMPARE(weight(int(line.indexOf('e'))), int(QFont::Bold));
		QVERIFY(hidden(e, 4, 1) && !hidden(e, 4, 3));
		QCOMPARE(formatAt(e, 4, 3).fontWeight(), int(QFont::Bold));
		QVERIFY(formatAt(e, 4, 3).fontUnderline());
	}
	void formatsAcrossLines()
	{
		Editor e(nullptr);
		const auto bold = [&](int line, int column)
		{ return formatAt(e, line, column).fontWeight() == QFont::Bold; };
		open(e, "x\n\n**one\ntwo\nthree** four\n\n> *a\n> b*\n\n- **c\n  d**\n");
		QVERIFY(bold(2, 3) && bold(3, 1) && bold(4, 1) && !bold(4, 9));
		QVERIFY(hidden(e, 2, 0) && hidden(e, 4, 5));
		QVERIFY(formatAt(e, 6, 3).fontItalic());
		QVERIFY(formatAt(e, 7, 2).fontItalic());
		QVERIFY(bold(9, 4) && bold(10, 2));
		// An empty line, a heading or a list ends the paragraph.
		for (const auto& cut : { "\n\n", "\n# ", "\n- ", "\n```\n" })
		{
			e.replaceSource("x\n**one" + QString(cut) + "two** z\n");
			QVERIFY2(!bold(1, 3), cut);
		}
		// Editing one line changes the others, and undo restores them.
		e.replaceSource("one\ntwo\nthree**\nend\n");
		QVERIFY(!bold(1, 1));
		e.jump(0);
		e.insertPlainText("**");
		QVERIFY(bold(0, 3) && bold(1, 1) && bold(2, 1) && !bold(3, 1));
		e.jump(int(e.source().indexOf("two")));
		e.insertPlainText("\n");
		QVERIFY(!bold(0, 3) && !bold(2, 1) && !bold(3, 1));
		e.undo();
		e.undo();
		e.jump(5);
		QVERIFY(!bold(0, 1) && !bold(1, 1));
	}
	void indentedCode()
	{
		Editor e(nullptr);
		open(e, "a\n    *lazy*\n\n    *code*\n\n    more\n\n- item\n\n    *b*\n");
		QVERIFY(formatAt(e, 1, 6).fontItalic());
		QVERIFY(!formatAt(e, 3, 6).fontItalic());
		QVERIFY(!hidden(e, 3, 4));
		QVERIFY(e.indentedCode(e.document()->findBlockByNumber(5)));
		QVERIFY(formatAt(e, 9, 5).fontItalic());
	}
	void optionalSyntax()
	{
		using enum md::Inline;
		using Kinds = QList<md::Inline>;
		const auto usual = preferences();
		const auto restore = qScopeGuard(
		  [&] { PreferenceStore::instance().set(usual, false); });
		QVERIFY(kinds("{+ a +} [- b -]").isEmpty());
		QCOMPARE(kinds("$`x^2`$"), Kinds({ Math }));
		QCOMPARE(md::inlineTokens("$`x^2`$", 0, {}).first().target, "x^2");
		auto next = usual;
		next.inlineDiff = next.mathSingleBackslash = true;
		next.mathDoubleBackslash = true;
		next.superSubScript = next.highlight = next.footnotes = false;
		PreferenceStore::instance().set(next, false);
		QCOMPARE(kinds("{+ a +} [- b -] {+ +}"), Kinds({ Inserted, Deleted }));
		const auto tokens = md::inlineTokens(R"(\(a\) \[b\] \\(c\\))", 0, {});
		QCOMPARE(tokens.size(), 3);
		QCOMPARE(tokens.at(0).target, "a");
		QVERIFY(!tokens.at(0).display && tokens.at(1).display);
		QCOMPARE(tokens.at(2).target, "c");
		QCOMPARE(kinds("==m== x^2^ H~2~O [^1]"), Kinds{});
	}
	void html()
	{
		using enum md::Inline;
		const auto tokens = md::inlineTokens(
		  R"x(<span style="color:#f00; background-color: rgb(1,2,3)">r</span> <img src="a.png" width="40"> <a href="u">l</a>)x",
		  0,
		  {});
		QCOMPARE(tokens.size(), 3);
		QCOMPARE(tokens.at(0).kind, Styled);
		QCOMPARE(md::styleColor(tokens.at(0).target, "color"), QColor(Qt::red));
		QCOMPARE(md::styleColor(tokens.at(0).target, "background-color"),
				 QColor(1, 2, 3));
		QCOMPARE(tokens.at(1).target, "a.png");
		QCOMPARE(tokens.at(1).width, 40);
		QCOMPARE(tokens.at(2).target, "u");
	}
	void imagesInText()
	{
		QTemporaryDir place;
		QImage image(40, 30, QImage::Format_RGB32);
		image.fill(Qt::green);
		QVERIFY(image.save(place.filePath("p.png")));
		Editor e(nullptr);
		TextFile file;
		file.text = "x\n\na ![alt](p.png) b\n";
		e.resize(700, 600);
		e.load(file, place.filePath("n.md"));
		e.show();
		const auto block = e.document()->findBlockByNumber(2);
		const auto images = e.pictograms(block);
		QCOMPARE(images.size(), 1);
		QCOMPARE(e.imageSize(images.first()), QSizeF(40, 30));
		QVERIFY(block.layout()->lineAt(0).ascent() >= 30);
		QCOMPARE(e.viewport()->grab().isNull(), false);
	}
	void tokenLimits()
	{
		for (const QString unit : { "`",
									"[",
									"![",
									"*a ",
									"**",
									"$a ",
									":a",
									"<u>",
									"~a",
									"^a",
									"[a][",
									"http://",
									"\\",
									"(",
									"[a](",
									"[a]((",
									"``a` ",
									"*a **b ",
									"a* ",
									"a_b* ",
									"<b>x",
									"[[a]" })
		{
			QElapsedTimer timer;
			timer.start();
			(void)md::inlineTokens(unit.repeated(16000 / unit.size()), 0, {});
			QVERIFY2(timer.elapsed() < 2000, qPrintable(unit));
		}
	}
	void frontMatter()
	{
		Editor e(nullptr);
		open(e, "---\ntitle: x\n# not a heading\n---\n# Real\n");
		QCOMPARE(e.frontLines, 4);
		QCOMPARE(md::headingDepth(e.document()->findBlockByNumber(2)), 0);
		QCOMPARE(md::headingDepth(e.document()->findBlockByNumber(4)), 1);
		// Removing the last line of the metadata ends it.
		auto c = e.textCursor();
		c.setPosition(e.document()->findBlockByNumber(3).position());
		c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
		c.insertText("text");
		QTRY_COMPARE(e.frontLines, 0);
		QCOMPARE(md::headingDepth(e.document()->findBlockByNumber(2)), 1);
		e.undo();
		QTRY_COMPARE(e.frontLines, 4);
		QCOMPARE(md::headingDepth(e.document()->findBlockByNumber(2)), 0);
	}
	void underlinedHeadings()
	{
		Editor e(nullptr);
		open(e, "Title\n===\n\nSub\n---\n\nText\nmore\n---\n\n---\n");
		const auto depth = [&](int line)
		{ return md::headingDepth(e.document()->findBlockByNumber(line)); };
		QCOMPARE(depth(0), 1);
		QCOMPARE(depth(3), 2);
		QCOMPARE(depth(6), 0);
		QCOMPARE(depth(7), 0);
		QCOMPARE(formatAt(e, 3, 0).fontWeight(), int(QFont::Bold));
		QVERIFY(hidden(e, 4, 1));
		// Typing the line below changes the line above.
		open(e, "Later\n");
		e.jump(6);
		QTest::keyClicks(&e, "===");
		QCOMPARE(formatAt(e, 0, 0).fontWeight(), int(QFont::Bold));
	}
	void markupIsHidden()
	{
		Editor e(nullptr);
		open(e,
			 "x\n[a][r] :tada: H~2~O n[^1] \\*\n> [!NOTE]\n> t\n\n[^1]: Note\n"
			 "[r]: http://e.com\n");
		const auto line = e.document()->findBlockByNumber(1).text();
		QVERIFY(hidden(e, 1, 0));
		QVERIFY(!hidden(e, 1, 1));
		QVERIFY(hidden(e, 1, 2));
		QVERIFY(hidden(e, 1, int(line.indexOf(":tada:"))));
		QVERIFY(hidden(e, 1, int(line.indexOf('~'))));
		QVERIFY(hidden(e, 1, int(line.indexOf('\\'))));
		QVERIFY(!hidden(e, 1, int(line.indexOf('\\')) + 1));
		QCOMPARE(e.pictograms(e.document()->findBlockByNumber(1)).size(), 1);
		QCOMPARE(
		  formatAt(e, 1, int(line.indexOf("~2")) + 1).verticalAlignment(),
		  QTextCharFormat::AlignSubScript);
		// The emoji takes the space that is kept for it.
		const auto block = e.document()->findBlockByNumber(1);
		const auto token = e.pictograms(block).first();
		const auto row = block.layout()->lineForTextPosition(token.start);
		const auto gap = row.cursorToX(token.start + token.length) -
						 row.cursorToX(token.start);
		QVERIFY(qAbs(gap - e.pictogramWidth(token, 16)) < 3);
		QVERIFY(hidden(e, 2, 3));
		bool title = false;
		QVERIFY(md::quoteAlert(e.document()->findBlockByNumber(2), &title));
		QVERIFY(title);
		QVERIFY(md::quoteAlert(e.document()->findBlockByNumber(3), &title));
		QVERIFY(!title);
		// Moving into the emoji shows its name.
		e.jump(block.position() + token.start + 2);
		QVERIFY(e.pictograms(block).isEmpty());
		QVERIFY(!hidden(e, 1, token.start + 2));
		QVERIFY(!e.document()->isModified());
		// A reference works as soon as its address exists.
		e.replaceSource("[a][q]\n");
		QVERIFY(!hidden(e, 0, 0));
		e.jump(7);
		e.insertPlainText("[q]: x\n");
		QTRY_VERIFY(hidden(e, 0, 0));
	}
	void folding()
	{
		Editor e(nullptr);
		const QString text =
		  "# A\none\n## B\ntwo\n## C\nthree\n# D\nfour\n```\n# E\n```\n";
		open(e, text);
		const auto shown = [&]
		{
			QString lines;
			for (auto b = e.document()->begin(); b.isValid(); b = b.next())
				lines += b.isVisible() ? '1' : '0';
			return lines;
		};
		e.jump(int(text.indexOf("two")));
		e.toggleFold();
		QCOMPARE(shown(), "111011111111");
		QCOMPARE(e.textCursor().blockNumber(), 2);
		e.jump(1);
		e.toggleFold();
		QCOMPARE(shown(), "100000111111");
		QCOMPARE(e.source(), text);
		QCOMPARE(e.toPlainText(), text);
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.document()->isUndoAvailable());
		// Source mode shows everything and keeps the folds.
		e.view(true, false, false);
		QCOMPARE(shown(), "111111111111");
		e.view(false, false, false);
		QCOMPARE(shown(), "100000111111");
		// Search and links open what they lead into, but nothing else.
		e.jump(int(text.indexOf("three")));
		QCOMPARE(shown(), "111011111111");
		e.jump(int(text.indexOf("two")));
		QCOMPARE(shown(), "111111111111");
		e.foldAll(true);
		QCOMPARE(shown(), "100000100000");
		// Hidden text shows up when its heading goes away.
		e.jump(0);
		e.insertPlainText("x");
		QCOMPARE(shown().first(3), "111");
		e.undo();
		e.foldAll(false);
		QCOMPARE(shown(), "111111111111");
		QCOMPARE(e.source(), text);
	}
	void foldWithMouse()
	{
		Editor e(nullptr);
		open(e, "# A\none\ntwo\n# B\n");
		const auto first = e.document()->firstBlock();
		const auto y =
		  e.document()->documentLayout()->blockBoundingRect(first).center().y();
		const auto click = [&]
		{
			QTest::mouseClick(e.viewport(),
							  Qt::LeftButton,
							  Qt::NoModifier,
							  QPoint(e.viewport()->width() - 8, qRound(y)));
		};
		click();
		QVERIFY(!first.next().isVisible());
		QTest::keyClick(&e, Qt::Key_Down);
		QVERIFY(e.textCursor().blockNumber() > 0);
		QVERIFY(!e.viewport()->grab().isNull());
		e.jump(0);
		if (!first.next().isVisible())
			click();
		QVERIFY(first.next().isVisible());
	}
	void images()
	{
		Editor e(nullptr);
		open(e, "[p]: <a b.png> 'T'\n");
		QCOMPARE(e.imageAddress("![x](a.png)"), "a.png");
		QCOMPARE(e.imageAddress("  ![x](a.png \"T\") "), "a.png");
		QCOMPARE(e.imageAddress("![x](<a b.png>)"), "a b.png");
		QCOMPARE(e.imageAddress("![x](a_(1).png)"), "a_(1).png");
		QCOMPARE(e.imageAddress("![x][p]"), "a b.png");
		QCOMPARE(e.imageAddress("![p][]"), "a b.png");
		QCOMPARE(e.imageAddress("![p]"), "a b.png");
		QVERIFY(e.imageAddress("![q]").isEmpty());
		QVERIFY(e.imageAddress("![x](a.png) text").isEmpty());
		const auto large = QString(1000000, 'A');
		QCOMPARE(
		  e.imageAddress("![x](data:image/png;base64," + large + ")").size(),
		  large.size() + 22);
	}
	void footnoteCommand()
	{
		Editor e(nullptr);
		e.insertPlainText("Text");
		e.insertFootnote();
		QCOMPARE(e.source(), "Text[^1]\n\n[^1]: ");
		e.jump(0);
		e.insertFootnote();
		QCOMPARE(e.source(), "[^2]Text[^1]\n\n[^1]: \n[^2]: ");
		e.undo();
		QCOMPARE(e.source(), "Text[^1]\n\n[^1]: ");
	}
};
QTEST_MAIN(SyntaxTests)
#include "syntax_tests.moc"
