#include "editor.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QTextList>
#include <QtTest/QTest>

class ExportTests final : public QObject
{
	Q_OBJECT
	static QString body(const QString& source)
	{
		const auto page = md::html(source, themes().first(), false);
		const auto start = page.indexOf("<body>\n") + 7;
		return page.sliced(start, page.size() - start - 14);
	}

  private slots:
	void paragraphs()
	{
		QCOMPARE(body("One\ntwo\nthree\n\nfour"),
				 "<p>One\ntwo\nthree</p>\n<p>four</p>\n");
		QCOMPARE(body("One  \ntwo\\\nthree"),
				 "<p>One<br>\ntwo<br>\nthree</p>\n");
		QCOMPARE(body("Title\n===\n\nSub\n---"),
				 "<h1 id=\"title\">Title</h1>\n<h2 id=\"sub\">Sub</h2>\n");
		QCOMPARE(body("# Same #\n# Same\n# Same"),
				 "<h1 id=\"same\">Same</h1>\n<h1 id=\"same-1\">Same</h1>\n"
				 "<h1 id=\"same-2\">Same</h1>\n");
	}
	void lists()
	{
		QCOMPARE(body("7. a\n8. b\n   - c\n     - d\n"),
				 "<ol start=\"7\">\n<li>a</li>\n<li>b<ul>\n<li>c<ul>\n"
				 "<li>d</li>\n</ul>\n</li>\n</ul>\n</li>\n</ol>\n");
		const auto tasks = body("- [ ] open\n- [x] done\n\n  more");
		QVERIFY(tasks.contains("<p>☐ open</p>"));
		QVERIFY(tasks.contains("<p>☑ done</p>\n<p>more</p>"));
		QVERIFY(body("- [ ] a").contains(">☐ a</li>"));
	}
	void quotes()
	{
		QCOMPARE(body("> a\n> b\n>\n> > c"),
				 "<blockquote>\n<p>a\nb</p>\n<blockquote>\n<p>c</p>\n"
				 "</blockquote>\n</blockquote>\n");
		const auto alert = body("> [!TIP]\n> Try *this*");
		QVERIFY(alert.contains("class=\"alert tip\""));
		QVERIFY(alert.contains("<strong>Tip</strong>"));
		QVERIFY(alert.contains("<em>this</em>"));
	}
	void tables()
	{
		const auto table =
		  body("Text\n| a | b |\n|:-:|--:|\n| x \\| y | **z** |");
		QVERIFY(table.startsWith("<p>Text</p>\n<table>"));
		QVERIFY(table.contains("<th align=\"center\">a</th>"));
		QVERIFY(table.contains("<td align=\"center\">x | y</td>"));
		QVERIFY(table.contains("<td align=\"right\"><strong>z</strong></td>"));
	}
	void extensions()
	{
		QCOMPARE(body("H~2~O x^2^ ~~no~~ ==yes=="),
				 "<p>H<sub>2</sub>O x<sup>2</sup> <del>no</del> "
				 "<mark>yes</mark></p>\n");
		QCOMPARE(body("x^2 + y^2 and ~a b~ and `:tada:`"),
				 "<p>x^2 + y^2 and ~a b~ and <code>:tada:</code></p>\n");
		QCOMPARE(body(":tada: at 10:30:45 a:b: :unknown_code:"),
				 "<p>🎉 at 10:30:45 a:b: :unknown_code:</p>\n");
		QVERIFY(body("It costs $5 and $10").contains("$5 and $10"));
		QVERIFY(body("so $a^2$ is").contains(">a²</span>"));
		QCOMPARE(body("[a][r] ![p][r]\n\n[r]: x.png 'T'"),
				 "<p><a href=\"x.png\" title=\"T\">a</a> <img alt=\"p\" "
				 "src=\"x.png\" title=\"T\"></p>\n");
		QCOMPARE(body("<https://a.b> www.c.d e@f.gg"),
				 "<p><a href=\"https://a.b\">https://a.b</a> "
				 "<a href=\"http://www.c.d\">www.c.d</a> "
				 "<a href=\"mailto:e@f.gg\">e@f.gg</a></p>\n");
	}
	void footnotes()
	{
		const auto page =
		  body("A[^x] B[^x]\n\n[^x]: One\n\n    Two *[l]*\n\n    - three\n\n"
			   "[l]: http://e.com\n\nEnd");
		QCOMPARE(page.count("href=\"#fn-1\""), 2);
		QCOMPARE(page.count("↩"), 2);
		QVERIFY(page.contains("<li id=\"fn-1\"><p>One</p>"));
		QVERIFY(page.contains("<em><a href=\"http://e.com\">l</a></em>"));
		QVERIFY(page.contains("<li>three</li>"));
		QVERIFY(page.indexOf("<p>End</p>") < page.indexOf("<hr>"));
		QVERIFY(!page.contains("<pre>"));
	}
	void frontMatter()
	{
		QCOMPARE(md::frontMatter("---\ntitle: a\n---\nText"), 3);
		QCOMPARE(md::frontMatter("---\ntitle: a\n...\nText"), 3);
		QCOMPARE(md::frontMatter("+++\ntitle = 1\n+++"), 3);
		QCOMPARE(md::frontMatter(";;;\n\"a\": 1\n;;;\n"), 3);
		QCOMPARE(md::frontMatter("{\n\"a\": {\n}\n}\nText"), 0);
		QCOMPARE(md::frontMatter("{\n \"a\": {\n }\n}\nText"), 4);
		QCOMPARE(md::frontMatter("---\n\ntitle: a\n---\n"), 0);
		QCOMPARE(md::frontMatter("---\nplain text\n---\n"), 0);
		QCOMPARE(md::frontMatter("---\ntitle: a\n"), 0);
		QCOMPARE(md::frontMatter("Text\n---\na: b\n---"), 0);
		QCOMPARE(body("---\ntitle: a\n---\nText"), "<p>Text</p>\n");
		QCOMPARE(md::outline("---\n# c\na: b\n---\n# Real").size(), 1);
	}
	void rawHtml()
	{
		QCOMPARE(body("a <u>b</u> <kbd>c</kbd> <!-- hidden -->d"),
				 "<p>a <u>b</u> <kbd>c</kbd> d</p>\n");
		// Tags left open must not swallow the rest of the page.
		QCOMPARE(body("<b>open\n\nnext </i>"),
				 "<p><b>open</b></p>\n<p>next </p>\n");
		QCOMPARE(body("<details>\n\n**in**\n\n</details>\n\nout"),
				 "<details>\n<p><strong>in</strong></p>\n</details>\n"
				 "<p>out</p>\n");
		for (const QString attack :
			 { "<script>alert(1)</script>",
			   "<img src=x onerror=alert(1)>",
			   "<a href=\"javascript:alert(1)\">x</a>",
			   "<a href=\"java&#115;cript:alert(1)\">x</a>",
			   "<a href='java\tscript:alert(1)'>x</a>",
			   "[x](java&#x73;cript:alert(1))",
			   "[x](<java\tscript:alert(1)>)",
			   "[x](vbscript&colon;x) [y](data:text/html,x)",
			   "![x](data:image/svg+xml;base64,AAAA)",
			   "![x](//host/share.png) ![y](\\\\\\\\host\\\\a.png)",
			   "<iframe src=\"http://e.com\"></iframe>",
			   "<style>body{}</style>",
			   "<svg/onload=alert(1)>",
			   "<div style=\"position:fixed\" onclick=\"x\">y</div>",
			   "[a]: javascript:x\n\n[a]",
			   "| <script>x</script> |\n|-|",
			   "```\"><script>\nx\n```",
			   "$<script>$",
			   "$$\n<script>\n$$" })
		{
			const auto page = body(attack);
			static const QRegularExpression live(
			  "<(?:script|iframe|style|svg)|<[^>]*(?:\\son\\w+=|style=\"pos|"
			  "(?:href|src)=\"[^\"]*(?:script:|script&|data:|//))");
			QVERIFY2(!live.match(page).hasMatch(), qPrintable(page));
		}
		QCOMPARE(body("![p](https://e.com/a.png)"),
				 "<p><a href=\"https://e.com/a.png\">p</a></p>\n");
		QCOMPARE(body("![x](a.png\"onload=x)").count("onload"), 1);
	}
	void hostileInput_data()
	{
		QTest::addColumn<QString>("source");
		constexpr int megabyte = 1024 * 1024;
		QTest::newRow("quotes") << QString(100000, '>');
		QTest::newRow("quote lines")
		  << (QString(200, '>') + " x\n").repeated(2000);
		QTest::newRow("brackets") << QString(200000, '[');
		QTest::newRow("emphasis") << QString("**a_").repeated(100000);
		QTest::newRow("open tags") << QString("<div ").repeated(100000);
		QTest::newRow("tags") << QString("<b>").repeated(100000);
		QTest::newRow("quotes in tags") << QString("<a b=\"").repeated(100000);
		QTest::newRow("open fence")
		  << "```\n" + QString("x\n").repeated(200000);
		QTest::newRow("table")
		  << "|a|b|\n|-|-|\n" + QString("|x|y|\n").repeated(100000);
		QTest::newRow("math") << QString("$a ").repeated(100000);
		QTest::newRow("emoji") << QString(":a").repeated(200000);
		QTest::newRow("footnotes")
		  << "[^1]: x\n\n" + QString("    y\n\n").repeated(50000) + "z[^1]";
		QTest::newRow("references")
		  << "[a]: b\n\n" + QString("[a]").repeated(50000);
		QTest::newRow("placeholders")
		  << QString("\uFDD0M0\uFDD0 \uFDD0F0\uFDD0\n\n\uFDD0T\uFDD0\n\n")
			   .repeated(1000);
		QTest::newRow("limit")
		  << QString("The **quick** `fox` [jumps](http://e.com).\n\n")
			   .repeated(8 * megabyte / 45);
	}
	void hostileInput()
	{
		QFETCH(QString, source);
		QElapsedTimer timer;
		timer.start();
		const auto page = body(source);
		QVERIFY(!page.isNull());
		// Generous, because sanitizer builds are slow. Quadratic work fails.
		QVERIFY2(timer.elapsed() < 20000,
				 qPrintable(QString::number(timer.elapsed()) + " ms"));
		static const QRegularExpression open("<(?:blockquote|ul|div|b)[ >]");
		static const QRegularExpression close("</(?:blockquote|ul|div|b)>");
		QCOMPARE(page.count(open), page.count(close));
	}
	void printedStructure()
	{
		Editor e(nullptr);
		e.setPlainText("Wrapped\nline\n\n5. five\n6. six\n   - inner\n\n"
					   "> quoted\n> text\n");
		PrintDocument doc(nullptr);
		e.preparePrint(doc);
		QCOMPARE(doc.begin().text(), "Wrapped line");
		const auto five = doc.begin().next();
		QVERIFY(five.textList());
		QCOMPARE(five.textList()->format().style(),
				 QTextListFormat::ListDecimal);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
		QCOMPARE(five.textList()->format().start(), 5);
#endif
		const auto inner = five.next().next();
		QCOMPARE(inner.text(), "inner");
		QVERIFY(inner.textList());
		QVERIFY(inner.textList() != five.textList());
		QVERIFY(inner.textList()->format().indent() >
				five.textList()->format().indent());
		QCOMPARE(inner.next().text(), "quoted text");
		QVERIFY(inner.next().blockFormat().leftMargin() > 0);
	}
};
QTEST_MAIN(ExportTests)
#include "export_tests.moc"
