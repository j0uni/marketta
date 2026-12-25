#include "editor.h"
#include "exportdialog.h"
#include "themes.h"
#include "window.h"
#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QDate>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QMessageBox>
#include <QPdfWriter>
#include <QSemaphore>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <cmath>
#include <memory>
#include <thread>

class ExportingTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;

	static ExportJob job(const std::function<void(ExportOptions&)>& change)
	{
		ExportJob result;
		change(result.options);
		result.css = exportThemeCss(result.options.theme, {}).value_or("");
		result.title = "Note";
		return result;
	}
	static QString page(const QString& source,
						const std::function<void(ExportOptions&)>& change,
						bool styled = true)
	{
		Editor e(nullptr);
		TextFile file;
		file.text = source;
		e.load(file, {});
		return e.html(styled, job(change));
	}
	static QString body(const QString& html)
	{
		return html.sliced(html.indexOf("<body"));
	}
	static QByteArray pdf(const Editor& e, const ExportJob& job)
	{
		QByteArray bytes;
		QBuffer buffer(&bytes);
		if (!buffer.open(QIODevice::WriteOnly))
			return {};
		QPdfWriter writer(&buffer);
		writer.setResolution(96);
		if (!job.options.page().apply(writer) || !printNote(e, writer, job))
			return {};
		return bytes;
	}

  private slots:
	void initTestCase()
	{
		QVERIFY(profile.isValid());
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Exporting");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
	}
	void storage()
	{
		ExportOptions o;
		QCOMPARE(ExportOptions::load(), o);
		o.paper = "letter";
		o.landscape = true;
		o.left = 20;
		o.fontFamily = "Georgia";
		o.fontSize = 14;
		o.lineHeight = 1.7;
		o.headerCells = 3;
		o.header = QStringList{ "a, b", {}, "{page}" };
		o.contentsTitle = QString{};
		o.theme = "book";
		o.save();
		QCOMPARE(ExportOptions::load(), o);
		QSettings settings;
		settings.setValue("export/paper", "nonsense");
		settings.setValue("export/headerCells", 7);
		settings.setValue("export/header", QStringList{ "x" });
		settings.setValue("export/fontSize", 4000);
		settings.setValue("export/lineHeight", "nan");
		settings.setValue("export/left", 500);
		const auto repaired = ExportOptions::load();
		QVERIFY(repaired.paper.isEmpty());
		QCOMPARE(repaired.headerCells, 0);
		QCOMPARE(repaired.header.size(), 3);
		QCOMPARE(repaired.fontSize, 0);
		QCOMPARE(repaired.lineHeight, 0.0);
		QVERIFY(repaired.problem().isEmpty());
		settings.clear();
	}
	void paper()
	{
		QBuffer buffer;
		QVERIFY(buffer.open(QIODevice::WriteOnly));
		QPdfWriter writer(&buffer);
		ExportOptions o;
		QVERIFY(o.page().apply(writer));
		QCOMPARE(writer.pageLayout().pageSize().id(), QPageSize::A4);
		QCOMPARE(writer.pageLayout().margins(QPageLayout::Point),
				 QMarginsF(36, 45, 36, 45));
		o.paper = "letter";
		o.landscape = true;
		QVERIFY(o.page().apply(writer));
		QCOMPARE(writer.pageLayout().fullRectPoints().size(), QSize(792, 612));
		o.paper = "custom";
		o.width = 100;
		o.height = 50;
		QVERIFY(o.problem().isEmpty());
		QVERIFY(o.page().apply(writer));
		const auto custom = writer.pageLayout().fullRectPoints().size();
		QVERIFY(custom.width() > custom.height());
		o.headerCells = o.footerCells = 1;
		o.top = o.bottom = 12;
		QVERIFY(!o.problem().isEmpty());
		o.headerCells = o.footerCells = 0;
		o.top = 40;
		QVERIFY(!o.problem().isEmpty());
	}
	void unchangedWithoutOptions()
	{
		const QString text = "# A\n\n[TOC]\n\n## B\n\n$x$ `c`";
		Editor e(nullptr);
		e.setPlainText(text);
		QCOMPARE(e.html(true),
				 e.html(true, ExportJob{ exportOptions(), {}, {} }));
		QVERIFY(!e.html(true).contains("<title>"));
		QVERIFY(e.html(true).contains("line-height") ||
				e.html(true).contains("16px/1.6"));
	}
	void titles()
	{
		const auto html = page("text", [](ExportOptions&) {}, false);
		QVERIFY(html.contains("<title>Note</title>"));
		QVERIFY(!html.contains("<style>"));
		ExportJob evil;
		evil.title = "</title><script>x</script>";
		QVERIFY(!Editor(nullptr).html(true, evil).contains("<script>"));
	}
	void headingNumbers()
	{
		const auto on = [](ExportOptions& o) { o.headingNumbers = true; };
		// A single first heading is the title.
		const auto html =
		  body(page("# Title\n## A\n### B\n### C\n## D\n##### E\n### F\n", on));
		for (const QString part : { "id=\"title\">Title<",
									"id=\"a\">1 A<",
									"id=\"b\">1.1 B<",
									"id=\"c\">1.2 C<",
									"id=\"d\">2 D<",
									"id=\"e\">2.1 E<",
									"id=\"f\">2.2 F<" })
			QVERIFY2(html.contains(part), qPrintable(part + '\n' + html));
		const auto several = body(page("# A\n## B\n# *C*\n", on));
		QVERIFY(several.contains(">1 A<"));
		QVERIFY(several.contains(">1.1 B<"));
		QVERIFY(several.contains(">2 <em>C</em><"));
		// Code and the text of the note stay as they are.
		QVERIFY(
		  body(page("```\n# x\n```\n\n[^1]\n\n[^1]: # y", on)).contains("# x"));
		QVERIFY(body(page("# A\n\n[TOC]\n\n# B", on)).contains(">2 B</a>"));
	}
	void frontMatter()
	{
		const auto on = [](ExportOptions& o) { o.frontMatter = true; };
		const QString note = "---\ntitle: <b>\n# x: ````\n---\n# Head\n";
		const auto html = body(page(note, on));
		QVERIFY(html.indexOf("title") < html.indexOf("Head"));
		QVERIFY(html.contains("language-yaml"));
		QVERIFY(!html.contains("<b>"));
		QVERIFY(!html.contains("---"));
		QCOMPARE(html.count("<h1"), 1);
		QVERIFY(!body(page(note, [](ExportOptions&) {})).contains("yaml"));
		QVERIFY(!body(page("Text\n\n---\na: b\n---", on)).contains("<pre>"));
		QVERIFY(body(page("{\n\"a\": 1\n}\nText", on)).contains("}"));
	}
	void contents()
	{
		const auto on = [](ExportOptions& o)
		{
			o.contents = true;
			o.contentsDepth = 2;
			o.contentsTitle = "In <this> note";
		};
		auto html =
		  body(page("# T\n\nIntro\n\n## A\n\n### Deep\n\n## A\n", on));
		QCOMPARE(html.count("class=\"toc\""), 1);
		QVERIFY(html.contains("In &lt;this&gt; note"));
		QVERIFY(html.contains("href=\"#a\""));
		QVERIFY(html.contains("href=\"#a-1\""));
		QVERIFY(!html.contains("href=\"#deep\""));
		QVERIFY(!html.contains("href=\"#t\""));
		QVERIFY(html.indexOf("</h1>") < html.indexOf("toc"));
		QVERIFY(html.indexOf("toc") < html.indexOf("Intro"));
		// Without a title it comes first, and the place in the note wins.
		html = body(page("Intro\n\n# A\n\n# B", on));
		QVERIFY(html.indexOf("toc") < html.indexOf("Intro"));
		html = body(page("Intro\n\n[TOC]\n\n# A\n\n# B", on));
		QCOMPARE(html.count("class=\"toc\""), 1);
		QVERIFY(html.indexOf("toc") > html.indexOf("Intro"));
		QVERIFY(!body(page("Only text", on)).contains("toc"));
	}
	void overrides()
	{
		const auto html = page("text",
							   [](ExportOptions& o)
							   {
								   o.fontFamily = "A'}</style><b>";
								   o.fontSize = 20;
								   o.lineHeight = 2;
								   o.theme = "readme";
							   });
		QVERIFY(html.contains("font-size:20px;line-height:2;"));
		QCOMPARE(html.count("</style>"), 1);
		QVERIFY(!html.contains("<b>"));
		QVERIFY(html.lastIndexOf("font-size:20px") >
				html.indexOf("font-size:0.86em"));

		Editor e(nullptr);
		e.setPlainText("# Head `c`\n\ntext\n\n```\na\nb\n```");
		for (const QString theme : { "", "scholar", "readme", "book" })
		{
			PrintDocument doc(nullptr);
			e.preparePrint(doc,
						   true,
						   job(
							 [&](ExportOptions& o)
							 {
								 o.theme = theme;
								 o.fontFamily = "Georgia";
								 o.fontSize = 20;
								 o.lineHeight = 2;
							 }));
			const auto text = doc.begin().next();
			const auto font = text.begin().fragment().charFormat().font();
			QCOMPARE(text.text(), "text");
			QCOMPARE(font.pixelSize(), 20);
			QCOMPARE(font.families().value(0), "Georgia");
			// Lines are as far apart as in a browser. On Windows, the height of
			// a font on the screen is a whole number of pixels.
			const double natural = QFontMetricsF(font).height();
			QVERIFY(std::abs(text.blockFormat().lineHeight() / 100 * natural -
							 40) < 2);
			const auto head = doc.begin().begin().fragment().charFormat();
			QVERIFY2(QFontInfo(head.font()).pixelSize() >= 36,
					 qPrintable(theme));
		}
	}
	void printStyle()
	{
		const auto css = printCss(
		  "/* } */ @import 'x.css'; :root{--a:1} body{font:10px/1.5 Georgia}"
		  "@media screen{p{color:red}} @media print{p{color:blue}}"
		  "@font-face{font-family:X} .markdown-body{font-size:20px}"
		  "h1,h2::before{font-size:2em;color:var(--a)} h3{font-size:50%}");
		QVERIFY(!css.contains("red"));
		QVERIFY(css.contains("p{color:blue;}"));
		QVERIFY(css.contains("h1{font-size:40px;}"));
		QVERIFY(css.contains("h3{font-size:10px;}"));
		QCOMPARE(css.count("body{"), 1);
		QVERIFY(css.contains("font-size:20px}"));
		QVERIFY(css.contains("font-family:Georgia"));
		QVERIFY(!css.contains('@') && !css.contains("--"));
		for (const QString broken : { "", "{", "}", "a{", "a{b", "}}{{:;" })
			QVERIFY(printCss(broken).startsWith("body{"));
		QVERIFY(!printCss(QString("@media print{").repeated(5000)).isNull());
	}
	void themeFiles()
	{
		QTemporaryDir dir;
		const auto folder = dir.path();
		QVERIFY(!writeBytes(folder + "/liber.css",
							"/** My Liber **/\n.markdown-body{color:#123456}"));
		QVERIFY(!writeBytes(folder + "/plain.css", "p{color:red}"));
		QVERIFY(!writeBytes(folder + "/huge.css", QByteArray(300000, ' ')));
		QVERIFY(!writeBytes(folder + "/note.txt", "x"));
		const auto all = exportThemes(folder);
		QCOMPARE(all.size(), 5);
		QCOMPARE(all.at(3).name, "My Liber");
		QCOMPARE(all.at(4).name, "plain");
		QCOMPARE(exportThemeCss(all.at(4).id, folder), "p{color:red}");
		for (const QString bad : { "file:gone.css",
								   "file:../plain.css",
								   "file:/etc/hosts",
								   "file:",
								   "x" })
			QVERIFY(!exportThemeCss(bad, folder));
		QVERIFY(exportThemes(folder + "/none").size() == 3);
		// The custom style sheet comes after the theme.
		ExportJob job;
		job.css = "p{color:red}";
		QVERIFY(job.markup("p{color:blue}").css.endsWith("p{color:blue}"));
	}
	void exportThemeIsLight()
	{
		Editor e(nullptr);
		e.apply(themes().at(themeNamed("Dracula")), 1);
		e.setPlainText("```cpp\nint a;\n```");
		QVERIFY(e.html(true).contains("#282a36"));
		QVERIFY(!e.html(true, job([](ExportOptions& o) { o.theme = "book"; }))
				   .contains("#282a36"));
	}
	void placeholders()
	{
		QCOMPARE(filledCell("{page}/{pages}", 2, 9, "T"), "2/9");
		QCOMPARE(filledCell("{title} {x}", 1, 1, "{page}\nb"), "{page} b {x}");
		QVERIFY(filledCell("{date}", 1, 1, "")
				  .contains(QString::number(QDate::currentDate().year())));
	}
	void headerKeepsClear()
	{
		QString text;
		for (int i = 0; i < 400; ++i)
			text += "Line " + QString::number(i) + "\n\n";
		Editor e(nullptr);
		e.setPlainText(text);
		QImage image(794, 1123, QImage::Format_RGB32);
		const auto plain = job([](ExportOptions& o) { o.top = 0; });
		const auto both = job(
		  [](ExportOptions& o)
		  {
			  o.top = o.bottom = 0;
			  o.headerCells = 3;
			  o.footerCells = 1;
		  });
		QVERIFY(!pdf(e, plain).isEmpty());
		const auto bytes = pdf(e, both);
		QVERIFY(bytes.startsWith("%PDF"));
		QCOMPARE(both.options.headerSpace(), 30.0);
		// The body is shorter, so the note takes more pages.
		static const QRegularExpression count(R"(/Count (\d+))");
		const auto pages = [&](const QByteArray& file)
		{ return count.match(QString::fromLatin1(file)).captured(1).toInt(); };
		QVERIFY(pages(bytes) >= pages(pdf(e, plain)));
		QVERIFY(pages(bytes) > 3);
	}
	void headingStaysWithText()
	{
		// Whatever the length of the text before it, a heading is never the
		// last line of a page.
		Editor e(nullptr);
		for (int before = 30; before < 50; ++before)
		{
			e.setPlainText(QString("line  \n").repeated(before) +
						   "\n## Head\n### Below\n\nText\n");
			QBuffer buffer;
			QVERIFY(buffer.open(QIODevice::WriteOnly));
			QPdfWriter writer(&buffer);
			writer.setResolution(96);
			QVERIFY(PdfSettings{}.apply(writer));
			PrintDocument doc(nullptr, &writer);
			e.preparePrint(doc);
			const auto layout = doc.documentLayout();
			const auto text = doc.lastBlock();
			const auto head = text.previous().previous();
			QCOMPARE(head.text(), "Head");
			const auto sheet = [&](const QTextBlock& block)
			{
				return std::floor((layout->blockBoundingRect(block).top() + 2) /
								  doc.pageSize().height());
			};
			QCOMPARE(sheet(head), sheet(text));
		}
	}
	void replacesPdf()
	{
		QTemporaryDir dir;
		const auto note = dir.filePath("note.md");
		const auto target = dir.filePath("note.pdf");
		QVERIFY(!writeBytes(note, "# Title\n\ntext\n"));
		QVERIFY(!writeBytes(target, "old"));
		Window window(true);
		window.show();
		window.openPath(note);
		const bool plain =
		  QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
		QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
		// Something reads the old file for a moment while the new one is saved.
		QSemaphore open;
		std::thread reader;
		QStringList problems;
		// Each look plans the next one, because a dialog can open another.
		auto looks = std::make_unique<QObject>();
		std::function<void()> answer = [&]
		{
			QTimer::singleShot(50, looks.get(), answer);
			const auto shown = QApplication::activeModalWidget();
			if (const auto box = qobject_cast<QMessageBox*>(shown))
			{
				const auto yes = box->button(QMessageBox::Yes);
				if (!yes || reader.joinable())
				{
					problems.append(box->text());
					box->reject();
					return;
				}
				reader = std::thread(
				  [&]
				  {
					  QFile file(target);
					  const bool opened =
						file.open(QIODevice::ReadOnly);
					  open.release();
					  if (opened)
						  QThread::msleep(250);
				  });
				open.acquire();
				yes->click();
			}
			else if (const auto files =
					   qobject_cast<QFileDialog*>(shown))
				files->findChild<QDialogButtonBox*>()
				  ->button(QDialogButtonBox::Save)
				  ->click();
		};
		QTimer::singleShot(50, looks.get(), answer);
		for (const auto action : window.findChildren<QAction*>())
			if (action->property("command") == "File › Export › PDF")
				action->trigger();
		QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, plain);
		looks.reset();
		QVERIFY(reader.joinable());
		reader.join();
		QCOMPARE(problems, QStringList{});
		QFile file(target);
		QVERIFY(file.open(QIODevice::ReadOnly));
		const auto bytes = file.readAll();
		QVERIFY(bytes.startsWith("%PDF-"));
		QVERIFY(bytes.trimmed().endsWith("%%EOF"));
	}
	void everythingIsPrinted()
	{
		// Page breaks before headings once lost the text after them.
		QString text = "# Title\n\n";
		for (int i = 0; i < 40; ++i)
			text += "## Part " + QString::number(i) + "\n\n" +
					QString("word ").repeated(20 + 37 * (i % 7)) +
					"\n\n- a\n- b\n\n| a |\n|---|\n| b |\n\n";
		Editor e(nullptr);
		e.setPlainText(text);
		// Whether one falls on the end of a page depends on the font.
		int breaks = 0;
		for (const QString theme : { "", "scholar", "readme", "book" })
		{
			QBuffer buffer;
			QVERIFY(buffer.open(QIODevice::WriteOnly));
			QPdfWriter writer(&buffer);
			writer.setResolution(96);
			QVERIFY(PdfSettings{}.apply(writer));
			PrintDocument doc(nullptr, &writer);
			e.preparePrint(
			  doc, true, job([&](ExportOptions& o) { o.theme = theme; }));
			const auto layout = doc.documentLayout();
			double bottom = -1;
			for (auto block = doc.begin(); block.isValid();
				 block = block.next())
			{
				breaks += block.blockFormat().pageBreakPolicy() ==
						  QTextFormat::PageBreak_AlwaysBefore;
				if (block.text().isEmpty())
					continue;
				const auto box = layout->blockBoundingRect(block);
				QVERIFY2(box.top() >= bottom - 1 && box.height() > 5,
						 qPrintable(theme + ' ' + block.text().left(20)));
				bottom = box.bottom();
			}
			QVERIFY(bottom <= doc.pageCount() * doc.pageSize().height());
		}
		QVERIFY(breaks > 0);
	}
	void dialog()
	{
		ExportOptions o;
		o.paper = "a5";
		o.landscape = true;
		o.fontSize = 13;
		o.lineHeight = 1.45;
		// Any font that this computer has.
		o.fontFamily = QFontInfo(QFont("Georgia")).family();
		o.headerCells = 3;
		o.header = QStringList{ "l", "c", "r" };
		o.contents = true;
		o.contentsDepth = 5;
		o.theme = "scholar";
		ExportDialog window(nullptr, o, "My title", "note", {});
		QCOMPARE(window.options(), o);
		QCOMPARE(window.title(), "My title");
		QCOMPARE(ExportDialog(nullptr, {}, {}, "note", {}).options(),
				 ExportOptions{});
		// A theme whose file is gone stays chosen until the user changes it.
		o.theme = "file:gone.css";
		QCOMPARE(ExportDialog(nullptr, o, {}, {}, {}).options().theme, o.theme);
		o.paper = "custom";
		o.width = o.height = 50;
		o.left = o.right = 25;
		ExportDialog narrow(nullptr, o, {}, {}, {});
		const auto buttons = narrow.findChild<QDialogButtonBox*>();
		QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
		buttons->button(QDialogButtonBox::RestoreDefaults)->click();
		QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
		QCOMPARE(narrow.options(), ExportOptions{});
	}
	void commands()
	{
		Window window(true);
		QStringList names;
		for (const auto action : window.commands())
			names.append(action->property("command").toString());
		QVERIFY(names.contains("File › Export › Export Options"));
		QVERIFY(names.contains("File › Export › Open Export Themes Folder"));
		QVERIFY(names.contains("File › Export › Custom Style Sheet"));
	}
};
QTEST_MAIN(ExportingTests)
#include "exporting_tests.moc"
