#include "editor.h"
#include "formula.h"
#include <QAbstractTextDocumentLayout>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QTextLayout>
#include <random>
#include <QtTest/QTest>

class MathTests final : public QObject
{
	Q_OBJECT
	static std::shared_ptr<const math::Formula> draw(const QString& tex,
													 bool display = true)
	{
		return math::typeset(tex, display);
	}

  private slots:
	void fonts()
	{
		// Every glyph must come from the bundled fonts, not from the system.
		for (const auto& name : { "x",
								  "1",
								  "\\alpha",
								  "\\sum",
								  "\\mathbb{R}",
								  "\\mathcal{L}",
								  "\\mathfrak{g}",
								  "\\mathbf{B}",
								  "\\sqrt{x}",
								  "\\{" })
		{
			const auto formula = draw(name);
			QVERIFY2(formula->error.isEmpty(), name);
			QVERIFY2(formula->width > 100, name);
			QVERIFY2(!formula->layers.isEmpty(), name);
		}
		QVERIFY(qAbs(draw("x")->width - 572) < 40);
	}
	void supported()
	{
		for (
		  const auto& tex :
		  { "x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}",
			"\\sum_{i=1}^{n} i^2 = \\frac{n(n+1)}{6}",
			"\\int_0^\\infty e^{-x^2}\\,dx",
			"\\lim_{x \\to 0} \\frac{\\sin x}{x}",
			"\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}",
			"\\begin{cases} x & \\text{if ä} \\\\ y \\end{cases}",
			"\\begin{align*} a &= b \\\\ c &= d \\\\ \\end{align*}",
			"\\left( \\frac{1}{x} \\right)^2 \\left\\{ a \\middle| b \\right.",
			"\\hat{x} \\vec v \\overline{AB} \\widehat{abc}",
			"\\underbrace{a+b}_{n} \\overset{!}{=} \\binom{n}{k}",
			"\\sqrt[3]{x} f'' x'^2 \\operatorname{rank} A \\pmod 7",
			"a \\neq b \\not\\subset c \\boxed{E} \\bigl( x \\bigr)",
			"A \\xrightarrow[b]{f} B % comment",
			"a \\\\ b" })
			QVERIFY2(draw(tex)->error.isEmpty(),
					 qPrintable(QString(tex) + ": " + draw(tex)->error));
	}
	void layout()
	{
		// Bars and fractions grow with their content.
		QVERIFY(draw("\\frac{a}{b}")->ascent > draw("a")->ascent + 300);
		QVERIFY(draw("\\frac{a}{b}")->descent > 500);
		QVERIFY(draw("\\left(\\frac{a}{b}\\right)")->width >
				draw("\\frac{a}{b}")->width + 600);
		QVERIFY(draw("x^2")->ascent > draw("x")->ascent);
		QVERIFY(draw("x_2")->descent > draw("x")->descent);
		QVERIFY(draw("\\sum_a^b")->ascent > draw("\\sum_a^b", false)->ascent);
		// A sign takes space around it only between operands.
		QVERIFY(draw("a+b")->width > draw("{a}{+}{b}")->width + 300);
		QCOMPARE(draw("-b")->width, draw("{-}b")->width);
		// The outline has no holes where parts overlap.
		const auto root = draw("\\sqrt{xxxx}");
		QImage image(200, 100, QImage::Format_Grayscale8);
		image.fill(Qt::white);
		QPainter painter(&image);
		math::draw(painter, *root, { 5, 60 }, 0.05, Qt::black);
		painter.end();
		int row = -1;
		for (int y = 0; y < 100 && row < 0; ++y)
			if (image.pixelColor(60, y).value() < 128)
				row = y;
		QVERIFY(row > 0);
		for (int x = 50; x < 5 + int(root->width * 0.05) - 4; ++x)
			QVERIFY2(image.pixelColor(x, row).value() < 160,
					 qPrintable(QString::number(x)));
	}
	void errors()
	{
		for (const auto& tex : { "",
								 "\\frac{a}",
								 "\\unknown",
								 "{a",
								 "a}",
								 "x^a^b",
								 "\\left( a",
								 "\\begin{matrix} a",
								 "\\begin{bad}a\\end{bad}",
								 "a & b",
								 "\\",
								 "^",
								 "\\sqrt[3",
								 "\\text{a",
								 "\\end{matrix}",
								 "\\left\\alpha a",
								 "#",
								 "x_",
								 "\\right)",
								 "\\begin",
								 "\\big" })
		{
			const auto formula = draw(tex);
			// Some of these are only odd. None may crash or stay half drawn.
			if (!formula->error.isEmpty())
				QVERIFY2(formula->layers.isEmpty(), tex);
		}
		QVERIFY(!draw("\\unknown")->error.isEmpty());
		QVERIFY(!draw("\\frac{a}")->error.isEmpty());
		QVERIFY(!draw("a}")->error.isEmpty());
	}
	void hostileInput()
	{
		for (const QString unit : { "{",
									"\\sqrt{",
									"\\frac{",
									"\\left(",
									"x^{",
									"\\begin{matrix}",
									"\\frac12",
									"&",
									"\\\\",
									"x^",
									"\\hat",
									"\\underbrace{",
									"\\overline{\\sqrt{",
									"\\sqrt[\\sqrt",
									"'",
									"\\not",
									"\\text{",
									"\\sum_",
									"\\left<",
									"a\\\\",
									"\\boxed{" })
		{
			QElapsedTimer timer;
			timer.start();
			(void)draw(unit.repeated(8000 / unit.size()));
			(void)draw(unit.repeated(40) + "x" + QString(40, '}'));
			QVERIFY2(timer.elapsed() < 5000, qPrintable(unit));
		}
	}
	void commands_data()
	{
		QTest::addColumn<QString>("tex");
		int row = 0;
		for (const auto* tex : {
			   "\\begin{align} a&=b \\tag{1} \\\\ c&=d \\nonumber\\end{align}",
			   "\\begin{gather*} a \\\\ b \\end{gather*}",
			   "\\begin{equation}\\begin{split}a&=b\\\\&=c\\end{split}"
			   "\\end{equation}",
			   "\\begin{multline} a \\\\ b \\\\ c \\end{multline}",
			   "\\begin{alignat}{2}a&b&c&d\\end{alignat}",
			   "\\begin{array}{|c:r||l|}\\hline a&b&c\\\\[1em]\\hdashline "
			   "d&e&f\\\\\\hline\\end{array}",
			   "\\begin{pmatrix*}[r]1\\\\-1\\end{pmatrix*}",
			   "\\begin{smallmatrix}a&b\\end{smallmatrix}",
			   "\\begin{dcases}a\\end{dcases}\\begin{drcases}a\\end{drcases}",
			   "\\begin{CD}A@>a>b>B\\\\@VcVV@|\\\\C@=D\\end{CD}",
			   "\\sum_{\\substack{a\\\\b}}\\begin{subarray}{l}a\\end{subarray}",
			   "\\cancel{x}\\bcancel{x}\\xcancel{x}\\text{\\sout{x}}\\not=",
			   "\\overbrace{a}^b\\underbracket{a}_b\\overgroup{a}\\utilde{a}",
			   "\\xLeftrightarrow[a]{b}\\xmapsto{}\\xrightleftharpoons{a}",
			   "\\hphantom{a}\\vphantom{a}\\smash[b]{y}\\mathllap{a}\\rlap{a}",
			   "\\rule[1ex]{1em}{2pt}\\raisebox{-.5em}{$x$}\\kern-1mu\\hskip1cm"
			   "\\hspace*{1in}",
			   "\\text{\\'e\\\"{\\i}\\v s \\textbf{b\\textit{i}} $x_{\\text{$y$}}$}",
			   "\\operatorname*{a\\,b}_x\\int\\limits_0\\sum\\nolimits_0",
			   "\\boldsymbol{\\alpha x+\\mathcal L}\\pmb x\\mathsfit{A}",
			   "\\genfrac(]{2pt}{1}ab{a\\over b}{a\\choose b}{a\\above1pt b}",
			   "\\Bigg\\langle\\big{(}\\left\\llbracket a\\right\\rmoustache",
			   "\\Set{x|x}\\braket{a|b}\\Braket{a|b}\\bra a\\ket b",
			   "{\\Large a\\tiny b}{\\bf a}\\char\"3b1\\verb|a_%|\\KaTeX",
			   "\\mathchoice{a}{b}{c}{d}\\prescript{a}{b}{C}\\href{a%_#}{b}",
			   "A²⁺³x₁≠y∉ℝ𝐀é∑∫⊶",
			   "a''^b\\dots+\\dots b\\ngeqslant\\varsubsetneqq" })
			QTest::addRow("%d", ++row) << QString::fromUtf8(tex);
	}
	void commands()
	{
		QFETCH(QString, tex);
		const auto formula = draw(tex);
		QVERIFY2(formula->error.isEmpty(), qPrintable(formula->error));
		QVERIFY(!formula->layers.isEmpty());
	}
	void macros()
	{
		const auto same = [](const char* tex, const char* plain)
		{
			const auto a = draw(tex), b = draw(plain);
			QVERIFY2(a->error.isEmpty(), qPrintable(a->error + ": " + tex));
			QCOMPARE(a->width, b->width);
			QCOMPARE(a->ascent, b->ascent);
			QCOMPARE(a->layers.first().path, b->layers.first().path);
		};
		same("\\newcommand{\\p}[2]{#2_{#1}}\\p ab", "b_{a}");
		same("\\newcommand\\p[2][n]{#1#2}\\p x\\p[m]x", "nxmx");
		same("\\newcommand{\\R}{\\mathbb{R}}\\R", "\\mathbb{R}");
		same("\\providecommand\\alpha{x}\\alpha", "\\alpha");
		same("\\let\\old\\vec\\renewcommand\\vec[1]{\\old{#1}}\\vec x",
			 "\\vec x");
		same("\\def\\p#1,#2;{#2#1}\\p a,bc;", "bca");
		same("\\def\\a{x}\\edef\\b{\\a}\\def\\a{y}\\b\\a", "xy");
		same("\\def\\a{x}{\\def\\a{y}\\a}\\a", "{y}x");
		same("{\\gdef\\a{x}}\\a", "{}x");
		// Nothing stays defined for the next formula.
		QVERIFY(!draw("\\p ab")->error.isEmpty());
		for (const auto& tex : { "\\renewcommand\\nothere{x}x",
								 "\\newcommand\\frac{x}x",
								 "\\newcommand\\a{x}\\newcommand\\a{x}x",
								 "\\def\\a#2{x}\\a x",
								 "\\def\\a{#1}\\a",
								 "\\def\\a#1.{x}\\a b" })
			QVERIFY2(!draw(tex)->error.isEmpty(), tex);
	}
	void colors()
	{
		const auto formula =
		  draw("a\\textcolor{red}{b}\\color{#0000FF}c\\colorbox{aqua}{d}");
		QCOMPARE(formula->layers.size(), 5);
		QVERIFY(!formula->layers.at(0).color.isValid());
		QCOMPARE(formula->layers.at(1).color, QColor(Qt::red));
		QCOMPARE(formula->layers.at(2).color, QColor(Qt::blue));
		QCOMPARE(formula->layers.at(3).color, QColor(Qt::cyan));
		QCOMPARE(draw("{\\color{red}a}b")->layers.size(), 2);
		QVERIFY(!draw("\\color{nocolor}x")->error.isEmpty());
		const auto markup = math::svg(*formula, "x");
		QCOMPARE(markup.count("<path "), 5);
		QVERIFY(markup.contains("fill=\"currentColor\""));
		QVERIFY(markup.contains("fill=\"#ff0000\""));
		QCOMPARE(math::svg(*draw("a+b"), "%1 %2").count("%1 %2"), 1);
		// Color changes no space.
		QCOMPARE(draw("a\\textcolor{red}{=}b")->width, draw("a=b")->width);
		QImage image(60, 40, QImage::Format_RGB32);
		image.fill(Qt::white);
		QPainter painter(&image);
		math::draw(painter, *draw("\\textcolor{red}{\\rule{1em}{1em}}\\rule{1em}{1em}"),
				   { 0, 30 }, 0.02, Qt::green);
		painter.end();
		QCOMPARE(image.pixelColor(10, 20), QColor(Qt::red));
		QCOMPARE(image.pixelColor(30, 20), QColor(Qt::green));
	}
	void tags()
	{
		QVERIFY(draw("\\tag{1}x")->width > draw("x")->width + 2500);
		QVERIFY(draw("\\tag{1}x")->width > draw("\\tag*{1}x")->width + 700);
		QVERIFY(!draw("\\tag{1}x", false)->error.isEmpty());
		QVERIFY(!draw("\\tag{1}\\tag{2}x")->error.isEmpty());
	}
	void chemistry_data()
	{
		QTest::addColumn<QString>("tex");
		QTest::addColumn<QString>("plain");
		QTest::newRow("water") << "\\ce{H2O}"
							   << "\\mathrm{H}{\\vphantom X}_2\\mathrm{O}";
		QTest::newRow("charge") << "\\ce{H+}"
								<< "\\mathrm{H}{\\vphantom X}^{+}";
		QTest::newRow("bond") << "\\ce{A-B}" << "\\mathrm A{-}\\mathrm B";
		QTest::newRow("arrow") << "\\ce{A ->[x] B}"
							   << "\\mathrm A\\xrightarrow[{}]{\\mathrm x}"
								  "\\mathrm B";
		QTest::newRow("isotope") << "\\ce{^{14}_6C}"
								 << "\\prescript{14}{6}{}\\mathrm C";
		QTest::newRow("unit") << "\\pu{1.2e3 kJ/mol}"
							  << "1.2\\cdot10^3\\,\\mathrm{kJ}/\\mathrm{mol}";
		QTest::newRow("power") << "\\pu{2 m2}" << "2\\,\\mathrm m^2";
	}
	void chemistry()
	{
		QFETCH(QString, tex);
		QFETCH(QString, plain);
		QVERIFY2(draw(tex)->error.isEmpty(), qPrintable(draw(tex)->error));
		QCOMPARE(draw(tex)->width, draw(plain)->width);
		QCOMPARE(draw(tex)->ascent, draw(plain)->ascent);
		// These once did not end.
		(void)draw(QString::fromUtf8("\\ce{٣ ² 𝐀 ^ _ \\}"));
		QVERIFY(!draw("\\ce{\\bond{?}}")->error.isEmpty());
	}
	void hostileMacros()
	{
		for (const auto* tex :
			 { "\\def\\a{\\a}\\a",
			   "\\def\\a{x\\a\\a}\\a",
			   "\\def\\a#1{\\a{#1#1}}\\a x",
			   "\\edef\\a{\\a\\a}\\a",
			   "\\def\\a{\\frac\\a\\a}\\a",
			   "\\def\\a{\\expandafter\\a\\a}\\a",
			   "\\def\\a{x&\\a}\\begin{matrix}\\a\\end{matrix}",
			   "\\def\\x#1{\\x\\o{a}\\Lsh\\x{#1#1}}\\x\\x\\o{a}" })
		{
			QElapsedTimer timer;
			timer.start();
			QVERIFY2(!draw(tex)->error.isEmpty(), tex);
			QVERIFY2(timer.elapsed() < 5000, tex);
		}
		QElapsedTimer timer;
		timer.start();
		(void)draw(QStringLiteral("\\pmb{").repeated(50) + "x" + QString(50, '}'));
		QVERIFY(timer.elapsed() < 5000);
	}
	void randomInput()
	{
		const QStringList parts{
			"{", "}", "{", "}", "[", "]", "&", "\\\\", "^", "_", "'", "$", "#1",
			"#", "%", " ", "x", "1", "|", "(", "é", "²", "𝐀", "@", ">", "1em",
			"\\frac", "\\over", "\\sqrt", "\\left", "\\right", "\\middle",
			"\\begin{array}{c|c}", "\\end{array}", "\\begin{align}",
			"\\end{align}", "\\begin{CD}", "\\end{CD}", "\\hline", "\\def",
			"\\edef", "\\let", "\\a", "\\b", "\\newcommand", "\\text", "\\ce",
			"\\pu", "->", "\\color{red}", "\\colorbox{red}", "\\tag", "\\kern",
			"\\rule", "\\Large", "\\sum", "\\limits", "\\hat", "\\widehat",
			"\\overbrace", "\\xrightarrow", "\\cancel", "\\not", "\\big",
			"\\genfrac", "\\char", "\\verb", "\\substack", "\\Set", "\\pmb",
			"\\expandafter", "\\noexpand", "\\'", "\\operatorname", "\\"
		};
		std::mt19937 random(20261224);
		QElapsedTimer total;
		total.start();
		for (int i = 0; i < 20000 && total.elapsed() < 3000; ++i)
		{
			QString tex;
			for (auto n = random() % 40 + 1; n > 0; --n)
				tex += parts.at(qsizetype(random() % size_t(parts.size())));
			QElapsedTimer timer;
			timer.start();
			const auto formula = draw(tex, i % 2);
			QVERIFY2(timer.elapsed() < 3000, qPrintable(tex));
			QVERIFY2(qIsFinite(formula->width) && formula->width >= 0,
					 qPrintable(tex));
			QVERIFY(formula->error.isEmpty() || formula->layers.isEmpty());
		}
	}
	void inEditor()
	{
		Editor e(nullptr);
		e.resize(700, 500);
		TextFile file;
		file.text = "Text $x^2$ and $\\nope$ end\n\n$$\n\\frac{a}{b}\n+ "
					"c\n$$\n\n$$\n\\nope\n$$\nlast\n";
		e.load(file, {});
		e.show();
		const auto line = [&](int i)
		{ return e.document()->findBlockByNumber(i); };
		QCOMPARE(e.pictograms(line(0)).size(), 1);
		// Lines of a drawn formula fold into its first line.
		QVERIFY(e.diagramHeight(line(2)) > 40);
		QVERIFY(!line(3).isVisible());
		QVERIFY(!line(5).isVisible());
		// One that cannot be drawn keeps the plain symbols.
		QVERIFY(line(8).isVisible());
		QCOMPARE(e.diagramHeight(line(7)), 0);
		e.jump(line(3).position() + 1);
		QVERIFY(line(3).isVisible() && line(4).isVisible());
		QVERIFY(e.editedFormula(line(4)));
		QVERIFY(e.diagramHeight(line(5)) > 40);
		QVERIFY(!e.viewport()->grab().isNull());
		e.insertPlainText("x");
		QTRY_VERIFY(e.source().contains("\\xfrac") ||
					e.source().contains("x\\frac"));
		e.undo();
		e.jump(0);
		QTRY_VERIFY(!line(3).isVisible());
		QCOMPARE(e.source(), file.text);
		QVERIFY(!e.document()->isModified());
		e.view(true, false, false);
		QVERIFY(line(3).isVisible());
	}
	void clickOpensFormula()
	{
		Editor e(nullptr);
		e.resize(700, 500);
		TextFile file;
		file.text = "Text\n\n$$\n\\frac{a}{b}\n$$\n";
		e.load(file, {});
		e.show();
		const auto first = e.document()->findBlockByNumber(2);
		const auto rect =
		  e.document()->documentLayout()->blockBoundingRect(first);
		QTest::mouseClick(e.viewport(),
						  Qt::LeftButton,
						  Qt::NoModifier,
						  QPoint(350, qRound(rect.center().y())));
		QCOMPARE(e.textCursor().blockNumber(), 3);
	}
	void inExport()
	{
		Editor e(nullptr);
		e.setPlainText("$a^2$ and $\\nope$\n\n$$\n\\frac{\"a\"}{<b}\n$$\n");
		const auto page = e.html(true);
		QCOMPARE(page.count("<svg "), 2);
		QVERIFY(page.contains("aria-label=\"\\frac{&quot;a&quot;}{&lt;b}\""));
		QVERIFY(page.contains("\\nope"));
		PrintDocument doc(nullptr);
		e.preparePrint(doc);
		QCOMPARE(doc.toHtml().count("math:"), 2);
		PrintDocument plain(nullptr);
		e.preparePrint(plain, false);
		QVERIFY(plain.toPlainText().contains("a²"));
	}
};
QTEST_MAIN(MathTests)
#include "math_tests.moc"
