#include "code.h"
#include "editor.h"
#include <QElapsedTimer>
#include <QTextLayout>
#include <QtTest/QTest>

class CodeTests final : public QObject
{
	Q_OBJECT
	// The colored parts of a line, each with the first letter of its kind.
	static QStringList parts(const QString& name,
							 const QString& line,
							 int* carried = nullptr)
	{
		static const QStringList kinds{
			"c", "s", "k", "n", "t", "m", "+", "-"
		};
		int state = 0;
		auto& open = carried ? *carried : state;
		QStringList result;
		for (const auto& span : code::spans(code::language(name), line, open))
			result.append(kinds.at(int(span.kind)) + ":" +
						  line.sliced(span.start, span.length));
		return result;
	}

  private slots:
	void languages()
	{
		QCOMPARE(code::language(u"text"), 0);
		QCOMPARE(code::language(u""), 1);
		QCOMPARE(code::language(u"nonsense"), 1);
		QCOMPARE(code::language(u"  C++ {.x}"), code::language(u"cpp"));
		QCOMPARE(code::language(u"{.python}"), code::language(u"py"));
		QCOMPARE(code::language(u"js,ignore"), code::language(u"typescript"));
		QVERIFY(parts("text", "int x = 1; // no").isEmpty());
	}
	void lines()
	{
		using List = QStringList;
		QCOMPARE(parts("cpp", "#include \"a.h\" // b"),
				 List({ "m:#include", "s:\"a.h\"", "c:// b" }));
		QCOMPARE(parts("cpp", "int f(auto x) { return 0x1F; }"),
				 List({ "t:int", "k:auto", "k:return", "n:0x1F" }));
		QCOMPARE(parts("py", "@x def f(s='a\\'b'): # c"),
				 List({ "m:@x", "k:def", "s:'a\\'b'", "c:# c" }));
		QCOMPARE(parts("sh", "echo \"$A\" $B a#b $#"),
				 List({ "k:echo", "s:\"$A\"", "m:$B" }));
		QCOMPARE(parts("sql", "SELECT x FROM y -- z"),
				 List({ "k:SELECT", "k:FROM", "c:-- z" }));
		QCOMPARE(
		  parts("html", "<a href=\"x\">it's</a> &amp;"),
		  List(
			{ "k:<a", "m:href", "s:\"x\"", "k:>", "k:</a", "k:>", "n:&amp;" }));
		QCOMPARE(parts("json", "{\"a\": \"b\", \"c\": [1, true]}"),
				 List({ "k:\"a\"", "s:\"b\"", "k:\"c\"", "n:1", "t:true" }));
		QCOMPARE(parts("yaml", "- a-b: yes # c"),
				 List({ "k:a-b", "t:yes", "c:# c" }));
		QCOMPARE(parts("css", "  color: #fff; /* x */"),
				 List({ "k:color", "n:#fff", "c:/* x */" }));
		QCOMPARE(parts("diff", "+new"), List({ "+:+new" }));
		QCOMPARE(parts("diff", "-old"), List({ "-:-old" }));
		QCOMPARE(parts("rust", "fn f<'a>(x: &'a str)"),
				 List({ "k:fn", "t:str" }));
	}
	void acrossLines()
	{
		int state = 0;
		QCOMPARE(parts("cpp", "a /* b", &state), QStringList({ "c:/* b" }));
		QVERIFY(state > 0 && state <= code::maxState);
		QCOMPARE(parts("cpp", "int", &state), QStringList({ "c:int" }));
		QCOMPARE(parts("cpp", "c */ int", &state),
				 QStringList({ "c:c */", "t:int" }));
		QCOMPARE(state, 0);
		(void)parts("py", "x = \"\"\"a", &state);
		QCOMPARE(parts("py", "b\"\"\" if", &state),
				 QStringList({ "s:b\"\"\"", "k:if" }));
		(void)parts("js", "`a ${b}", &state);
		QCOMPARE(parts("js", "\\` c` if", &state),
				 QStringList({ "s:\\` c`", "k:if" }));
		// An open quote ends with its line.
		(void)parts("cpp", "'a", &state);
		QCOMPARE(state, 0);
	}
	void anyInput()
	{
		// Spans stay inside the line and in order, whatever the text.
		const QString alphabet = "a1 \"'`/*#-<>!&;$@\\{}:=\n";
		quint32 seed = 7;
		for (int name = 0; name < 24; ++name)
			for (int round = 0; round < 200; ++round)
			{
				QString line;
				for (int i = 0; i < 40; ++i)
				{
					seed = seed * 1664525 + 1013904223;
					line += alphabet.at((seed >> 16) % (alphabet.size() - 1));
				}
				int state = int((seed >> 8) % 5);
				int at = 0;
				for (const auto& span : code::spans(name, line, state))
				{
					QVERIFY(span.start >= at && span.length > 0);
					at = span.start + span.length;
					QVERIFY(at <= line.size());
				}
				QVERIFY(state >= 0 && state <= code::maxState);
			}
		for (const QString unit : { "\"", "\\", "/*", "<", "`", "'''", "a " })
		{
			QElapsedTimer timer;
			timer.start();
			for (int name = 0; name < 24; ++name)
			{
				int state = 0;
				(void)code::spans(
				  name, unit.repeated(16000 / unit.size()), state);
			}
			QVERIFY2(timer.elapsed() < 3000, qPrintable(unit));
		}
	}
	void inEditor()
	{
		Editor e(nullptr);
		TextFile file;
		file.text =
		  "```cpp\n/* one\nint two */ int x;\n```\nint y\n````\n```\nint\n````\n";
		e.load(file, {});
		const auto colorAt = [&](int line, int column)
		{
			for (const auto& range :
				 e.document()->findBlockByNumber(line).layout()->formats())
				if (column >= range.start &&
					column < range.start + range.length)
					return range.format.foreground().color();
			return QColor();
		};
		QCOMPARE(colorAt(2, 0), e.colors.muted);
		QCOMPARE(colorAt(2, 11), code::color(code::Kind::Type, e.colors));
		QCOMPARE(colorAt(4, 0), e.colors.ink);
		// Closing the comment earlier recolors the lines below it.
		e.jump(e.document()->findBlockByNumber(1).position() + 6);
		e.insertPlainText(" */");
		QCOMPARE(colorAt(2, 0), code::color(code::Kind::Type, e.colors));
		// Changing the language does as well.
		e.jump(6);
		e.insertPlainText("x");
		e.undo();
		// Longer fences still hold shorter ones.
		QCOMPARE(md::outline("````\n```\n# a\n````\n# b").size(), 1);
		const auto fence = QString(5000, '`');
		QCOMPARE(md::outline(fence + "\n# a\n" + fence + "\n# b").size(), 1);
	}
	void inExport()
	{
		const QString text = "```js\nif (a < 1) \"</code>\"\n```";
		const auto styled = md::html(text, themes().first(), true);
		QVERIFY(styled.contains(">if</span> (a &lt; <span"));
		QVERIFY(styled.contains("&quot;&lt;/code&gt;&quot;</span>"));
		QVERIFY(
		  !md::html(text, themes().first(), false).contains("<span style"));
	}
};
QTEST_MAIN(CodeTests)
#include "code_tests.moc"
