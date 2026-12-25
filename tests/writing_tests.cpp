#include "window.h"
#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QClipboard>
#include <QInputDialog>
#include <QMimeData>
#include <QPdfWriter>
#include <QScrollBar>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <limits>
#include <memory>

class WritingTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;
	static QAction* command(Window& window, const QString& text)
	{
		for (auto item : window.findChildren<QAction*>())
			if (item->text() == text)
				return item;
		return nullptr;
	}

  private slots:
	void initTestCase()
	{
		QVERIFY(profile.isValid());
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Editor");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
		QVERIFY(QSettings().fileName().startsWith(profile.path()));
#ifdef Q_OS_MACOS
		QApplication::setFont(QFont("Helvetica Neue", 13));
#endif
	}
	void windows()
	{
		auto window = std::make_unique<Window>(true);
		window->newWindow();
		const auto children = window->findChildren<Window*>();
		QCOMPARE(children.size(), 1);
		QCOMPARE(children.first()->size(), QSize(640, 600));
		QVERIFY(children.first()->editor().toPlainText().isEmpty());
		QVERIFY(window->close());
	}
	void startupAndSettings()
	{
		Window fresh;
		fresh.show();
		QCOMPARE(fresh.size(), QSize(640, 600));
		QVERIFY(fresh.editor().toPlainText().isEmpty());
		QCOMPARE(fresh.editor().colors.name,
				 QGuiApplication::styleHints()->colorScheme() ==
					 Qt::ColorScheme::Dark
				   ? "Night"
				   : "Paper");
		auto side = fresh.findChild<QWidget*>("side");
		auto counter = fresh.findChild<QToolButton*>("words");
		QVERIFY(side && counter && side->isHidden() && counter->isHidden());
		auto outline = command(fresh, "Outline");
		auto always = command(fresh, "Always Show Word Count");
		auto speed = command(fresh, "Reading Speed…");
		QVERIFY(outline && always && speed);
		fresh.togglePanel();
		QVERIFY(!side->isHidden());
		auto panes = side->findChild<QStackedWidget*>();
		QVERIFY(panes);
		QCOMPARE(panes->currentIndex(), 1);
		outline->trigger();
		QCOMPARE(panes->currentIndex(), 0);
		QVERIFY(!side->isHidden());
		fresh.setSource(true);
		QVERIFY(side->isHidden());
		fresh.setSource(false);
		QVERIFY(!side->isHidden());
		outline->trigger();
		QVERIFY(side->isHidden());
		fresh.showFullScreen();
		QVERIFY(!counter->isHidden());
		fresh.showNormal();
		QVERIFY(counter->isHidden());
		always->trigger();
		QVERIFY(!counter->isHidden());
		QTimer::singleShot(0,
						   &fresh,
						   []
						   {
							   if (auto dialog = qobject_cast<QInputDialog*>(
									 QApplication::activeModalWidget()))
							   {
								   dialog->setIntValue(120);
								   dialog->accept();
							   }
						   });
		speed->trigger();
		QCOMPARE(QSettings().value("wordsPerMinute").toInt(), 120);
		QVERIFY(fresh.close());
		QSettings().setValue("zoom", 15);
		Window restored;
		QCOMPARE(restored.editor().zoom, 5.0);
		QVERIFY(!restored.findChild<QToolButton*>("words")->isHidden());
		auto plus = command(restored, "Zoom In");
		QVERIFY(plus);
		plus->trigger();
		QCOMPARE(restored.editor().zoom, 6.0);
		QCOMPARE(QSettings().value("zoomFactor").toDouble(), 6.0);
		QVERIFY(restored.close());
		Window again;
		QCOMPARE(again.editor().zoom, 6.0);
	}
	void zoom()
	{
		const QList<double> levels{ 0.25, 0.33, 0.5,  0.67, 0.8,  0.9,
									1,	  1.1,	1.25, 1.5,	1.75, 2,
									2.5,  3,	4,	  5,	6,	  7 };
		for (int i = 1; i < levels.size(); ++i)
		{
			QCOMPARE(nextZoom(levels.at(i - 1), 1), levels.at(i));
			QCOMPARE(nextZoom(levels.at(i), -1), levels.at(i - 1));
		}
		QCOMPARE(nextZoom(0.25, -1), 0.25);
		QCOMPARE(nextZoom(0, 1), 1.1);
		QCOMPARE(nextZoom(0, -1), 0.9);
		QCOMPARE(restoredZoom(0, 14), 4.0);
		QCOMPARE(restoredZoom(0, -1), 1.0);
		QCOMPARE(restoredZoom(1.37, 6), 1.0);
		QCOMPARE(restoredZoom(std::numeric_limits<double>::infinity(), 6), 1.0);
		Window window(true);
		auto plus = command(window, "Zoom In");
		auto minus = command(window, "Zoom Out");
		auto reset = command(window, "Actual Size");
		QVERIFY(plus && minus && reset);
		for (int i = 0; i < 10; ++i)
			plus->trigger();
		QCOMPARE(window.editor().zoom, 6.0);
		window.newDocument();
		QCOMPARE(window.editor().zoom, 6.0);
		minus->trigger();
		QCOMPARE(window.editor().zoom, 5.0);
		reset->trigger();
		QCOMPARE(window.editor().zoom, 1.0);
	}
	void statistics()
	{
		QCOMPARE(md::count({}).lines, 1);
		QCOMPARE(md::count("**A**\n🙂").characters, 8);
		QCOMPARE(md::count("**A**\n🙂", true, true).characters, 11);
		QCOMPARE(md::count("line\n").lines, 2);
		QCOMPARE(md::count("a/b c-d い中文").words, 5);
		QCOMPARE(Counts{ 190 }.minutes(), 0);
		QCOMPARE(Counts{ 191 }.minutes(), 1);
		QCOMPARE(Counts{ 573 }.minutes(), 2);
		QCOMPARE(Counts{ 180 }.minutes(120), 2);
		QCOMPARE(Counts{ 382 }.minutes(0), 1);
		Window window(true);
		window.newDocument();
		window.show();
		auto& e = window.editor();
		auto counter = window.findChild<QToolButton*>("words");
		QVERIFY(counter);
		e.setPlainText("One two\nthree");
		auto c = e.textCursor();
		c.setPosition(0);
		c.setPosition(3, QTextCursor::KeepAnchor);
		e.setTextCursor(c);
		window.updateInfo();
		QCOMPARE(counter->text(), "• 1 word");
		counter->click();
		auto popup = window.findChild<QMenu*>("statistics");
		QVERIFY(popup);
		const auto entries = popup->actions();
		QCOMPARE(entries.size(), 10);
		QCOMPARE(entries.at(8)->text(), "1 paragraph");
		QCOMPARE(entries.at(9)->text(), "11 characters without spaces");
		QCOMPARE(entries.at(0)->text(), "0 minutes");
		QCOMPARE(entries.at(1)->text(), "2 lines");
		QCOMPARE(entries.at(2)->text(), "3 words");
		QCOMPARE(entries.at(3)->text(), "13 characters");
		QCOMPARE(entries.at(5)->text(), "1 word");
		entries.at(3)->trigger();
		QCOMPARE(counter->text(), "• 3 characters");
		entries.at(1)->trigger();
		QCOMPARE(counter->text(), "2 lines");
		popup->close();
	}
	void exampleDocument()
	{
		Window window(true);
		window.show();
		window.newDocument();
		auto& draft = window.editor();
		draft.insertPlainText("Unsaved work");
		auto action = command(window, "Example Document");
		auto tabs = window.findChild<QTabWidget*>();
		QVERIFY(action && tabs);
		action->trigger();
		auto& example = window.editor();
		QCOMPARE(tabs->count(), 2);
		QVERIFY(&example != &draft);
		QVERIFY(example.path.isEmpty());
		QCOMPARE(example.name(), "The Coastal Trail.md");
		QVERIFY(!example.document()->isModified());
		const auto text = example.toPlainText();
		QCOMPARE(text, md::example());
		const auto first = text.indexOf("- [ ] ");
		QVERIFY(first >= 0);
		example.jump(int(first));
		QTest::mouseClick(example.viewport(),
						  Qt::LeftButton,
						  Qt::NoModifier,
						  QPoint(9, example.cursorRect().center().y()));
		QVERIFY(example.document()->isModified());
		tabs->setCurrentWidget(&draft);
		action->trigger();
		QCOMPARE(tabs->count(), 2);
		QCOMPARE(&window.editor(), &example);
		QCOMPARE(example.toPlainText().mid(first, 6), "- [x] ");
		example.undo();
		QCOMPARE(example.toPlainText(), text);
		QVERIFY(!example.document()->isModified());
		window.closeTab(tabs->currentIndex());
		QCOMPARE(&window.editor(), &draft);
		QCOMPARE(draft.toPlainText(), "Unsaved work");
		QVERIFY(draft.document()->isModified());
		action->trigger();
		QCOMPARE(window.editor().toPlainText(), text);
	}
	void structure()
	{
		const auto text =
		  QStringLiteral("# Day one\n```\n## skipped\n```\n## Day two");
		const auto items = md::outline(text);
		QCOMPARE(items.size(), 2);
		QCOMPARE(items.last().position, text.indexOf("## Day two"));
		QCOMPARE(items.last().depth, 2);
		QCOMPARE(md::count("# One two-three 中文").words, 4);
		QCOMPARE(md::count(QString("foo ").repeated(382)).minutes(), 1);
		QCOMPARE(md::count("!!! \t...").words, 0);
		QVERIFY(md::cells({}).isEmpty());
		QVERIFY(md::cells("| one | two |") == QStringList({ "one", "two" }));
		auto html = md::html(
		  "# Text\n[go](javascript:bad)\na <script>\n**one**\n[TOC]\n| a | b |\n| --- | --- |",
		  themes().first(),
		  true);
		QVERIFY(html.contains("&lt;script&gt;"));
		QVERIFY(!html.contains("javascript:"));
		QVERIFY(html.contains("<strong>one</strong>"));
		QVERIFY(html.contains("<table>"));
		QVERIFY(html.contains("href=\"#text\""));
	}
	void repeatedContents()
	{
		const auto& theme = themes().first();
		const auto twice =
		  md::html("# Introduction\n[TOC]\n[TOC]", theme, false);
		QCOMPARE(twice.count("href=\"#introduction\""), 2);
		const auto note =
		  "# " + QString(4096, 'a') + "\n" + QString("[TOC]\n").repeated(1000);
		const auto markup = md::html(note, theme, false);
		QVERIFY(markup.contains("<a href="));
		QVERIFY(markup.contains("<p>[TOC]</p>"));
		QCOMPARE(markup.count("<a href=") + markup.count("<p>[TOC]</p>"), 1000);
	}
	void storage()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto path = dir.filePath("note.md");
		const auto bytes = QByteArray::fromHex("efbbbf") +
						   QString("Hyvää päivää\r\n\r\nété").toUtf8();
		QVERIFY(!writeBytes(path, bytes));
		auto note = readNote(path);
		QVERIFY(std::holds_alternative<TextFile>(note));
		QCOMPARE(std::get<TextFile>(note).encoded(), bytes);
		QVERIFY(!writeBytes(path, QByteArray::fromHex("c300")));
		QVERIFY(std::holds_alternative<Failure>(readNote(path)));
		QVERIFY(
		  std::holds_alternative<Failure>(readNote(dir.filePath("missing"))));
		QVERIFY(writeBytes(dir.path(), bytes).has_value());
	}
	void documentLimits()
	{
		QTemporaryDir dir;
		QVERIFY(dir.isValid());
		const auto path = dir.filePath("limits.md");
		constexpr int maxBytes = 8 * 1024 * 1024;
		constexpr int maxBreaks = 250000;
		QVERIFY(!writeBytes(path, QByteArray(maxBytes, 'a')));
		QVERIFY(std::holds_alternative<TextFile>(readNote(path)));
		QVERIFY(!writeBytes(path, QByteArray(maxBytes + 1, 'a')));
		QVERIFY(std::holds_alternative<Failure>(readNote(path)));
		const auto windows = QByteArray("\r\n").repeated(maxBreaks);
		QVERIFY(!writeBytes(path, windows));
		const auto note = readNote(path);
		QVERIFY(std::holds_alternative<TextFile>(note));
		QCOMPARE(std::get<TextFile>(note).encoded(), windows);
		for (const auto& ending : { "\n", "\r", "\r\n", "\u2028", "\u2029" })
		{
			QVERIFY(!writeBytes(path, windows + ending));
			QVERIFY(std::holds_alternative<Failure>(readNote(path)));
		}
	}
	void lineEndings()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("ending.md");
		QVERIFY(!writeBytes(path, "One"));
		Window window(true);
		window.openPath(path);
		auto ending = command(window, "Insert Final New Line on Save");
		auto crlf = command(window, "Windows Line Endings");
		auto lock = command(window, "Read Only");
		QVERIFY(ending && crlf && lock);
		QVERIFY(!ending->isChecked() && !crlf->isChecked());
		lock->trigger();
		QVERIFY(!ending->isEnabled() && !crlf->isEnabled());
		lock->trigger();
		ending->trigger();
		crlf->trigger();
		QVERIFY(window.editor().document()->isModified());
		window.save();
		QCOMPARE(window.editor().toPlainText(), "One");
		auto file = readNote(path);
		QVERIFY(std::holds_alternative<TextFile>(file));
		QCOMPARE(std::get<TextFile>(file).original, "One\r\n");
		QVERIFY(std::get<TextFile>(file).finalNewline);
		window.editor().jump(3);
		window.editor().insertPlainText("\n");
		window.save();
		QCOMPARE(window.editor().saved.original, "One\r\n");
		crlf->trigger();
		window.save();
		QCOMPARE(window.editor().saved.original, "One\n");
		window.newDocument();
		QVERIFY(!ending->isChecked());
		window.openPath(path);
		QVERIFY(ending->isChecked());
	}
	void indentationAndCopy()
	{
		Editor e(nullptr);
		e.setPlainText("```cpp\nvalue\n```");
		e.jump(7);
		QTest::keyClick(&e, Qt::Key_Tab);
		QCOMPARE(e.toPlainText(), "```cpp\n  value\n```");
		e.indent(true);
		QCOMPARE(e.toPlainText(), "```cpp\nvalue\n```");
		e.setPlainText("**bold**");
		e.selectAll();
		e.copyRich();
		const auto mime = QApplication::clipboard()->mimeData();
		QVERIFY(mime && mime->hasHtml());
		QCOMPARE(mime->text(), "**bold**");
		QVERIFY(mime->html().contains("<strong>bold</strong>"));
	}
	void pdfLayout()
	{
		QByteArray bytes;
		QBuffer buffer(&bytes);
		QVERIFY(buffer.open(QIODevice::WriteOnly));
		QPdfWriter pdf(&buffer);
		pdf.setResolution(96);
		PdfSettings layout;
		QVERIFY(layout.apply(pdf));
		QCOMPARE(pdf.pageLayout().margins(QPageLayout::Point),
				 QMarginsF(36, 45, 36, 45));
		Editor e(nullptr);
		e.setPlainText("Test page");
		PrintDocument doc(nullptr, &pdf);
		e.preparePrint(doc);
		QCOMPARE(doc.pageSize(),
				 QSizeF(pdf.pageLayout().paintRectPixels(96).size()));
		QCOMPARE(doc.documentMargin(), 0.0);
		layout.paperMm = QSizeF(105, 148.5);
		layout.marginsMm = QMarginsF(7, 14, 21, 28);
		QCOMPARE(layout.marginsPt().right(), 59.5);
		QCOMPARE(layout.pageSize().sizePoints(), QSize(298, 421));
		QVERIFY(layout.apply(pdf));
		PrintDocument small(nullptr, &pdf);
		QVERIFY(small.imageBounds().width() < doc.imageBounds().width());
		e.preparePrint(small);
		small.print(&pdf);
	}
	void editAndUndo()
	{
		auto window = std::make_unique<Window>(true);
		window->show();
		window->newDocument();
		auto& e = window->editor();
		QVERIFY(e.toPlainText().isEmpty());
		QTest::keyClicks(&e, "Hello");
		e.selectAll();
		e.wrap("**", "**");
		QCOMPARE(e.toPlainText(), "**Hello**");
		QCOMPARE(e.textCursor().selectedText(), "Hello");
		window->setSource(true);
		QVERIFY(e.raw);
		window->setSource(false);
		QVERIFY(!e.raw);
		e.undo();
		QCOMPARE(e.toPlainText(), "Hello");
		e.redo();
		QCOMPARE(e.toPlainText(), "**Hello**");
		e.selectAll();
		e.wrap("**", "**");
		QCOMPARE(e.toPlainText(), "Hello");
		e.prefix("## ");
		QCOMPARE(e.toPlainText(), "## Hello");
		e.jump(999);
		QTest::keyClick(&e, Qt::Key_Return);
		QTest::keyClicks(&e, "- [ ] Go");
		e.toggleTask();
		QCOMPARE(e.toPlainText(), "## Hello\n- [x] Go");
		QTest::keyClick(&e, Qt::Key_Return);
		QVERIFY(e.toPlainText().endsWith("\n- [ ] "));
		QTest::keyClick(&e, Qt::Key_Return);
		QVERIFY(e.toPlainText().endsWith("\n"));
	}
	void table()
	{
		auto window = std::make_unique<Window>(true);
		window->newDocument();
		auto& e = window->editor();
		e.insertPlainText("| A | B |");
		QTest::keyClick(&e, Qt::Key_Return);
		QCOMPARE(e.toPlainText(), "| A | B |\n| --- | --- |\n|  |  |");
		e.editTable(TableOp::AddRow);
		QCOMPARE(e.document()->blockCount(), 4);
		e.editTable(TableOp::AddColumn);
		QCOMPARE(md::cells(e.document()->firstBlock().text()).size(), 3);
		e.editTable(TableOp::RemoveRow);
		QCOMPARE(e.document()->blockCount(), 3);
		e.editTable(TableOp::RemoveRow);
		QCOMPARE(e.document()->blockCount(), 3);
		e.editTable(TableOp::Center);
		QVERIFY(e.toPlainText().contains(":---:"));
		e.editTable(TableOp::RemoveColumn);
		QCOMPARE(md::cells(e.document()->firstBlock().text()).size(), 2);
	}
	void editTableCells()
	{
		Editor e(nullptr);
		e.resize(850, 400);
		const QString table =
		  "| Column 1 | Column 2 | Column 3 |\n| --- | --- | --- |\n"
		  "| first |  |  |\n| second |  |  |\n| last | middle | end |\n";
		e.setPlainText(table);
		e.show();
		QVERIFY(QTest::qWaitForWindowExposed(&e));
		const auto row = e.document()->findBlockByNumber(3);
		const auto bounds = [&]
		{ return e.document()->documentLayout()->blockBoundingRect(row); };
		const auto initial = bounds();
		const auto click = [&](int column)
		{
			QTest::mouseClick(
			  e.viewport(),
			  Qt::LeftButton,
			  Qt::NoModifier,
			  QPoint(
				qRound(initial.left() + initial.width() * (column + 0.5) / 3),
				qRound(initial.center().y())));
		};
		click(1);
		QCOMPARE(e.textCursor().block(), row);
		QCOMPARE(bounds(), initial);
		QTest::keyClicks(&e, "sdf");
		QCOMPARE(row.text(), "| second | sdf |  |");
		QCOMPARE(bounds(), initial);
		QVERIFY(!e.viewport()->grab().isNull());
		QTest::keyClick(&e, Qt::Key_Tab);
		QTest::keyClicks(&e, "other");
		QTest::keyClick(&e, Qt::Key_Backtab, Qt::ShiftModifier);
		QCOMPARE(e.textCursor().positionInBlock(), row.text().indexOf("sdf"));
		QTest::keyClick(&e, Qt::Key_Backspace);
		QCOMPARE(row.text(), "| second | sdf | other |");
		click(0);
		QTest::keyClicks(&e, "!");
		QCOMPARE(row.text(), "| second! | sdf | other |");
		e.view(true, false, false);
		QCOMPARE(row.text(), "| second! | sdf | other |");
		e.undo();
		QCOMPARE(row.text(), "| second | sdf | other |");
		e.view(false, false, false);
		QCOMPARE(bounds(), initial);
	}
	void navigateTableCells()
	{
		Editor e(nullptr);
		const QString text = "|A|B|\n|---|---|\n|x|y|\nAfter";
		e.setPlainText(text);
		e.jump(3);
		QTest::keyClick(&e, Qt::Key_Tab);
		QCOMPARE(e.textCursor().blockNumber(), 2);
		QCOMPARE(e.textCursor().positionInBlock(), 1);
		QTest::keyClick(&e, Qt::Key_Tab, Qt::ShiftModifier);
		QCOMPARE(e.textCursor().blockNumber(), 0);
		QCOMPARE(e.textCursor().positionInBlock(), 3);
		QTest::keyClick(&e, Qt::Key_Down);
		QCOMPARE(e.textCursor().blockNumber(), 2);
		QCOMPARE(e.textCursor().positionInBlock(), 3);
		QTest::keyClick(&e, Qt::Key_Right);
		QTest::keyClick(&e, Qt::Key_Delete);
		QCOMPARE(e.toPlainText(), text);
		QTest::keyClick(&e, Qt::Key_Tab);
		QCOMPARE(e.textCursor().blockNumber(), 3);
		QCOMPARE(e.textCursor().block().text(), "|  |  |");
		e.undo();
		QCOMPARE(e.toPlainText(), text);
	}
	void tablePasteAndSource()
	{
		Editor e(nullptr);
		const QString table = "| A | B |\n| --- | --- |\n|  |  |";
		e.setPlainText(table);
		e.jump(e.document()->lastBlock().position() + 2);
		QApplication::clipboard()->setText("left|right\nnext");
		e.pasteRich();
		QCOMPARE(e.document()->lastBlock().text(), "| left\\|right next |  |");
		QCOMPARE(md::cells(e.document()->lastBlock().text()).size(), 2);
		QVERIFY(e.html(false).contains("<td>left|right next</td>"));
		QTest::keyClick(&e, Qt::Key_Tab);
		QTest::keyClicks(&e, "ok");
		QCOMPARE(e.document()->lastBlock().text(),
				 "| left\\|right next | ok |");
		e.setReadOnly(true);
		e.pasteText("ignored");
		QTest::keyClicks(&e, "ignored");
		QCOMPARE(e.document()->lastBlock().text(),
				 "| left\\|right next | ok |");
		e.setReadOnly(false);
		e.view(true, false, false);
		QVERIFY(!e.gridRow(e.document()->lastBlock()));
		e.selectAll();
		e.pasteText(table);
		QCOMPARE(e.toPlainText(), table);
		e.jump(e.document()->findBlockByNumber(1).position() + 8);
		e.view(false, false, false);
		QCOMPARE(e.textCursor().blockNumber(), 0);
		QTest::keyClicks(&e, "eta");
		QCOMPARE(e.document()->firstBlock().text(), "| A | Beta |");
		QCOMPARE(e.document()->findBlockByNumber(1).text(), "| --- | --- |");
		e.setPlainText("```markdown\n" + table + "\n```");
		e.jump(e.document()->findBlockByNumber(3).position() + 2);
		QVERIFY(!e.gridRow(e.textCursor().block()));
		QTest::keyClick(&e, Qt::Key_Tab);
		QCOMPARE(e.textCursor().block().text(), "|    |  |");
	}
	void wideTable()
	{
		const auto full = md::row(QStringList(64, "cell"));
		QCOMPARE(md::cells(full).size(), 64);
		const auto wide = full + " overflow |";
		QVERIFY(md::cells(wide).isEmpty());
		const auto markup = md::html(wide, themes().first(), false);
		QVERIFY(!markup.contains("<table>"));
		QVERIFY(markup.contains(wide));
		Editor e(nullptr);
		e.setPlainText(wide);
		e.editTable(TableOp::AddColumn);
		QCOMPARE(e.toPlainText(), wide);
		QVERIFY(!e.document()->isModified());
		const auto atLimit = full + "\n" + md::row(QStringList(64, "---"));
		e.setPlainText(atLimit);
		e.editTable(TableOp::AddColumn);
		e.editTable(TableOp::AddColumnBefore);
		QCOMPARE(e.toPlainText(), atLimit);
		QVERIFY(!e.document()->isModified());
	}
	void pageWidth()
	{
		// A document opened in a wide window must be laid out for the page.
		for (const int width : { 1900, 1160, 640 })
		{
			Window window(true);
			window.resize(width, 700);
			window.show();
			window.openPath(QFINDTESTDATA("fixtures/scenarios.md"));
			auto& e = window.editor();
			QVERIFY(e.toPlainText().startsWith("# Rendering scenarios"));
			const auto fits = [&]
			{
				return qAbs(e.document()->size().width() -
							e.viewport()->width()) <= 1;
			};
			QVERIFY(fits());
			QTest::qWait(20);
			QVERIFY(fits());
			e.view(true, false, false);
			QVERIFY(fits());
			e.view(false, false, false);
			QVERIFY(fits());
			QVERIFY(!e.document()->isModified());
			QVERIFY(!e.document()->isUndoAvailable());
		}
	}
	void wrappedCells()
	{
		Editor e(nullptr);
		e.resize(700, 500);
		TextFile file;
		file.text = "| A | B |\n| --- | --- |\n| short | " +
					QString("word ").repeated(60) + "|\n| x | y |\n";
		e.load(file, {});
		e.show();
		QVERIFY(QTest::qWaitForWindowExposed(&e));
		const auto layout = e.document()->documentLayout();
		const auto tall = e.document()->findBlockByNumber(2);
		const auto small = e.document()->findBlockByNumber(3);
		const auto top = [&](const QTextBlock& block)
		{ return layout->blockBoundingRect(block).top(); };
		const auto height = top(small) - top(tall);
		QVERIFY(height > 4 * layout->blockBoundingRect(small).height());
		QVERIFY(height >= e.rowHeight(tall) - 1);
		QTest::mouseClick(
		  e.viewport(),
		  Qt::LeftButton,
		  Qt::NoModifier,
		  QPoint(e.viewport()->width() / 2 + 30, qRound(top(small) - 12)));
		QCOMPARE(e.textCursor().block(), tall);
		const auto last = e.textCursor().positionInBlock();
		QVERIFY(last > tall.length() / 2);
		QTest::keyClick(&e, Qt::Key_Up);
		QCOMPARE(e.textCursor().block(), tall);
		QVERIFY(e.textCursor().positionInBlock() < last);
		QTest::keyClick(&e, Qt::Key_Down);
		QCOMPARE(e.textCursor().positionInBlock(), last);
		QTest::keyClick(&e, Qt::Key_Down);
		QCOMPARE(e.textCursor().block(), small);
	}
	void hangingIndent()
	{
		Editor e(nullptr);
		e.resize(500, 500);
		const auto words = QString("word ").repeated(40);
		TextFile file;
		file.text = "- " + words + "\n  - " + words + "\n\t- " + words +
					"\n-\t" + words + "\n12. " + words + "\n- [ ] " + words +
					"\n> " + words + "\nplain " + words;
		e.load(file, {});
		e.show();
		QVERIFY(QTest::qWaitForWindowExposed(&e));
		for (const double zoom : { 1.0, 1.5 })
		{
			e.apply(e.colors, zoom);
			e.jump(e.document()->characterCount());
			for (int i = 0; i < 7; ++i)
			{
				const auto block = e.document()->findBlockByNumber(i);
				const auto prefix =
				  int(md::list.match(block.text()).capturedEnd());
				const auto text = block.layout();
				QVERIFY(text->lineCount() > 1);
				const auto second = text->lineAt(1);
				QVERIFY(second.x() > 10 * zoom);
				QVERIFY(qAbs(text->lineAt(0).cursorToX(prefix) -
							 second.cursorToX(second.textStart())) < 1.5);
			}
			QCOMPARE(e.document()->lastBlock().blockFormat().indent(), 0);
		}
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.document()->isUndoAvailable());
	}
	void indentUndo()
	{
		Editor e(nullptr);
		e.load({}, {});
		const auto indent = [&]
		{ return e.document()->firstBlock().blockFormat().indent(); };
		e.insertPlainText("text");
		e.prefix("- ");
		QCOMPARE(e.toPlainText(), "- text");
		QVERIFY(indent() > 0);
		e.undo();
		QCOMPARE(e.toPlainText(), "text");
		QCOMPARE(indent(), 0);
		e.apply(e.colors, 1.5);
		QVERIFY(e.document()->isRedoAvailable());
		e.redo();
		QCOMPARE(e.toPlainText(), "- text");
		QVERIFY(indent() > 0);
		e.undo();
		e.undo();
		QVERIFY(e.toPlainText().isEmpty());
		QVERIFY(!e.document()->isModified());
	}
	void emphasisSpacing()
	{
		QCOMPARE(md::plain("2 * 3 * 4 *yes*"), "2 * 3 * 4 yes");
		QCOMPARE(md::inlineHtml("2 * 3 * 4 *yes* a_b_c _it_"),
				 "2 * 3 * 4 <em>yes</em> a_b_c <em>it</em>");
	}
	void tableEdgeOperations()
	{
		Editor e(nullptr);
		const QString compact = "|A|\n|---|\n|item|";
		e.setPlainText(compact);
		for (auto op :
			 { TableOp::RemoveColumn, TableOp::ShiftLeft, TableOp::ShiftRight })
			e.editTable(op);
		QCOMPARE(e.toPlainText(), compact);
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.document()->isUndoAvailable());
	}
	void fullTable()
	{
		Editor e(nullptr);
		e.insertTable(Editor::maxTableRows, 1);
		const auto text = e.toPlainText();
		QCOMPARE(text.count('\n'), Editor::maxTableRows + 2);
		e.jump(
		  e.document()->findBlockByNumber(Editor::maxTableRows + 1).position() +
		  2);
		e.editTable(TableOp::AddRow);
		QCOMPARE(e.toPlainText(), text);
		e.editTable(TableOp::AddRowBefore);
		QCOMPARE(e.toPlainText(), text);
		e.editTable(TableOp::RemoveRow);
		QCOMPARE(e.toPlainText().count('\n'), Editor::maxTableRows + 1);
		e.editTable(TableOp::AddRow);
		QCOMPARE(e.toPlainText(), text);
	}
	void tableBefore()
	{
		Window window(true);
		window.newDocument();
		auto& e = window.editor();
		const QString original = "| A | B |\n| --- | :---: |\n| one | two |";
		e.setPlainText(original);
		e.jump(int(original.indexOf("two")));
		auto column = command(window, "Add Column Before");
		auto row = command(window, "Add Row Above");
		QVERIFY(column && row);
		column->trigger();
		QCOMPARE(e.toPlainText(),
				 "| A |  | B |\n| --- | --- | :---: |\n| one |  | two |");
		row->trigger();
		QCOMPARE(e.document()->findBlockByNumber(2).text(), "|  |  |  |");
		QCOMPARE(e.document()->findBlockByNumber(3).text(), "| one |  | two |");
		e.undo();
		e.undo();
		QCOMPARE(e.toPlainText(), original);
	}
	void saveReopen()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("summer.md");
		QVERIFY(!writeBytes(path, "# Summer\r\n\r\n"));
		auto window = std::make_unique<Window>(true);
		window->openPath(path);
		auto& e = window->editor();
		QVERIFY(e.saved.crlf);
		e.jump(999);
		QTest::keyClicks(&e, "One.");
		QVERIFY(e.document()->isModified());
		window->save();
		QVERIFY(!e.document()->isModified());
		const auto note = readNote(path);
		QVERIFY(std::holds_alternative<TextFile>(note));
		QCOMPARE(std::get<TextFile>(note).original, "# Summer\r\n\r\nOne.");
		window->newDocument();
		QVERIFY(window->editor().path.isEmpty());
		window->openPath(path);
		QCOMPARE(window->editor().toPlainText(), "# Summer\n\nOne.");
		window->openFolder(dir.path());
		window->setSource(true);
		window->setSource(false);
	}
	void searching()
	{
		auto window = std::make_unique<Window>(true);
		window->newDocument();
		auto& e = window->editor();
		e.insertPlainText("two one TWO");
		window->showFind(true);
		for (auto line : window->findChildren<QLineEdit*>())
		{
			if (line->placeholderText() == "Find")
				line->setText("two");
			if (line->placeholderText() == "Replace with")
				line->setText("three");
		}
		window->findText();
		QCOMPARE(e.textCursor().selectedText(), "two");
		window->replaceText(true);
		QCOMPARE(e.toPlainText(), "three one three");
		e.undo();
		QCOMPARE(e.toPlainText(), "two one TWO");
	}
	void searchLimit()
	{
		Window window(true);
		window.newDocument();
		window.showFind(false);
		auto label = window.findChild<QLabel*>("matchCount");
		QVERIFY(label);
		auto& e = window.editor();
		e.setPlainText(QString("a\n").repeated(5000));
		for (auto line : window.findChildren<QLineEdit*>())
			if (line->placeholderText() == "Find")
				line->setText("a");
		QCOMPARE(label->text(), "1 / 5000");
		QCOMPARE(e.extraSelections().size(), 5000);
		e.insertPlainText("a\n");
		window.updateInfo();
		QCOMPARE(label->text(), "5000+");
		QVERIFY(e.extraSelections().isEmpty());
	}
	void extensions()
	{
		QCOMPARE(md::mathText("E = mc^2"), "E = mc²");
		QCOMPARE(md::mathText("\\pi r^{12}"), "π r¹²");
		auto window = std::make_unique<Window>(true);
		window->newDocument();
		auto& e = window->editor();
		e.insertPlainText("# Notes\n\n[TOC]\n\n## Formula\n\n$$");
		QTest::keyClick(&e, Qt::Key_Return);
		QCOMPARE(e.toPlainText().right(6), "$$\n\n$$");
		e.insertPlainText("a^2 + b^2 = c^2");
		window->updateInfo();
		QVERIFY(e.html(true).contains("aria-label=\"a^2 + b^2 = c^2\""));
		QCOMPARE(e.contents.size(), 2);
		e.selectAll();
		e.copyRich();
		const auto text = e.toPlainText();
		e.clear();
		e.pasteRich();
		QCOMPARE(e.toPlainText(), text);
	}
	void diagramFences()
	{
		const QString text =
		  "# Note\n````md\n```mermaid\nflowchart LR\nA-->B\n```\n````\n"
		  "  ~~~ MERMAID \nsequenceDiagram\n  A->>B: Hello\n~~~~\n"
		  "```mermaid\nflowchart TD\n# Hidden\n~~~\n```\n"
		  "```mermaid\npie\n";
		const auto blocks = md::diagrams(text, 32);
		QCOMPARE(blocks.size(), 2);
		QCOMPARE(blocks.at(0).source, "sequenceDiagram\n  A->>B: Hello");
		QCOMPARE(blocks.at(0).first, 7);
		QCOMPARE(blocks.at(0).last, 10);
		QCOMPARE(blocks.at(1).source, "flowchart TD\n# Hidden\n~~~");
		QCOMPARE(md::outline(text).size(), 1);
		QCOMPARE(md::diagrams(text, 1).size(), 1);
		QVERIFY(
		  md::diagrams("```mermaidx\nx\n```\n```mermaid\n\n```", 32).isEmpty());
		const auto markup = md::html(text,
									 themes().first(),
									 false,
									 [](const QString&) { return "<img>"; });
		QCOMPARE(markup.count("<img>"), 2);
		QVERIFY(markup.contains("```mermaid\nflowchart LR\nA--&gt;B"));
		QVERIFY(markup.contains(
		  "<pre><code class=\"language-mermaid\">pie\n</code></pre>"));
	}
#ifdef Q_OS_MACOS
	void diagramCancellation()
	{
		Mermaid renderer;
		const QString chart = "flowchart LR\nA-->B";
		renderer.request({ chart });
		QVERIFY(renderer.pending());
		renderer.request({});
		renderer.request({ chart });
		QTRY_VERIFY_WITH_TIMEOUT(!renderer.pending(), 10000);
		const auto result = renderer.lookup(chart);
		QVERIFY(result);
		QVERIFY2(!result->image.isNull(), qPrintable(result->error));
	}
	void diagramStarters()
	{
		auto window = std::make_unique<Window>(true);
		window->newDocument();
		auto& e = window->editor();
		QMenu* menu = nullptr;
		for (auto item : window->findChildren<QMenu*>())
			if (item->title() == "Mermaid Diagram")
				menu = item;
		if (!menu)
			QFAIL("Missing Mermaid Diagram menu");
		QCOMPARE(menu->actions().size(), 10);
		for (auto action : menu->actions())
			action->trigger();
		const auto source = e.toPlainText();
		QCOMPARE(md::diagrams(source, 32).size(), 10);
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 15000);
		const auto html = e.html(true);
		QCOMPARE(html.count("data:image/png;base64,"), 10);
		QVERIFY(!html.contains("<script"));
		QVERIFY(!html.contains("<pre>"));
		QVERIFY(!html.contains("</p>\\n"));
		QCOMPARE(e.html(false).count("data:image/png;base64,"), 10);
		QCOMPARE(e.toPlainText(), source);
		PrintDocument doc(window.get());
		e.preparePrint(doc);
		QCOMPARE(doc.toHtml().count("mermaid:"), 10);
		QVERIFY(!doc.toPlainText().contains("\\n"));
		QByteArray bytes;
		QBuffer buffer(&bytes);
		QVERIFY(buffer.open(QIODevice::WriteOnly));
		{
			QPdfWriter pdf(&buffer);
			pdf.setResolution(96);
			doc.print(&pdf);
		}
		QVERIFY(bytes.startsWith("%PDF"));
		QVERIFY(bytes.count("/Subtype /Image") >= 10);
		PrintDocument plain(window.get());
		e.preparePrint(plain, false);
		QVERIFY(plain.toPlainText().contains("flowchart LR"));
		e.setReadOnly(true);
		menu->actions().first()->trigger();
		QCOMPARE(e.toPlainText(), source);
	}
	void diagramEditing()
	{
		auto window = std::make_unique<Window>(true);
		window->show();
		window->newDocument();
		auto& e = window->editor();
		const QString note =
		  "# Test\n\n```mermaid\nflowchart LR\n  A[Start] --> B[End]\n```\n\nText";
		e.load({ note, false, false, {} }, {});
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		const auto html = e.html(false);
		QVERIFY(html.contains("data:image/png;base64,"));
		const auto first = e.document()->findBlockByNumber(2);
		const auto body = first.next();
		QTRY_VERIFY(!body.isVisible());
		QVERIFY(!e.document()->isModified());
		const auto rect =
		  e.document()->documentLayout()->blockBoundingRect(first);
		QTest::mouseClick(
		  e.viewport(),
		  Qt::LeftButton,
		  Qt::NoModifier,
		  QPoint(e.viewport()->width() / 2, qRound(rect.center().y())));
		QCOMPARE(e.textCursor().block(), body);
		QVERIFY(body.isVisible());
		QVERIFY(e.diagramHeight(e.document()->findBlockByNumber(5)) > 0);
		QCOMPARE(e.toPlainText(), note);
		QVERIFY(!e.document()->isModified());
		e.jump(int(note.indexOf("End")));
		e.insertPlainText("The ");
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QVERIFY(e.html(false).contains("data:image/png;base64,"));
		QVERIFY(e.html(false) != html);
		e.undo();
		QCOMPARE(e.toPlainText(), note);
		e.jump(0);
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QTRY_VERIFY(!body.isVisible());
		window->setSource(true);
		QVERIFY(body.isVisible());
		QCOMPARE(e.diagramHeight(first), 0);
		window->setSource(false);
		QVERIFY(!body.isVisible());
		e.insertPlainText("Before\n");
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QVERIFY(!body.isVisible());
		QVERIFY(e.diagramHeight(first) > 0);
		e.selectAll();
		e.insertPlainText("After");
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QVERIFY(e.document()->firstBlock().isVisible());
		QCOMPARE(e.toPlainText(), "After");
		e.undo();
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QCOMPARE(e.toPlainText(), "Before\n" + note);
		QVERIFY(e.html(false).contains("data:image/png;base64,"));
	}
	void clickBetweenLines()
	{
		Editor e(nullptr);
		e.resize(700, 700);
		TextFile file;
		file.text = "First\n\n# Second\n\n- third\n\n```mermaid\nflowchart "
					"LR\n  A --> B\n```\n\nLast\n";
		e.load(file, {});
		e.show();
		QVERIFY(QTest::qWaitForWindowExposed(&e));
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QTRY_VERIFY(!e.document()->findBlockByNumber(7).isVisible());
		const auto layout = e.document()->documentLayout();
		for (int i = 0; i < 5; ++i)
		{
			const auto block = e.document()->findBlockByNumber(i);
			const auto next = layout->blockBoundingRect(block.next()).top();
			QTest::mouseClick(e.viewport(),
							  Qt::LeftButton,
							  Qt::NoModifier,
							  QPoint(300, qFloor(next) - 1));
			QCOMPARE(e.textCursor().blockNumber(), i);
		}
	}
	void diagramErrors()
	{
		Editor e(nullptr);
		const QString broken =
		  "Header\n```mermaid\nflowchart LR\nA[\n```\nAfter";
		e.insertPlainText(broken);
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QVERIFY(e.html(false).contains("flowchart LR"));
		QVERIFY(e.document()->findBlockByNumber(3).isVisible());
		QVERIFY(e.diagramHeight(e.document()->findBlockByNumber(4)) > 0);
		e.jump(int(broken.indexOf("A[")) + 2);
		e.insertPlainText("Start] --> B");
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QVERIFY(e.html(false).contains("data:image/png;base64,"));
		const auto changed = e.toPlainText();
		e.jump(0);
		e.view(true, false, false);
		e.insertPlainText("~~par\n");
		e.view(false, false, false);
		QCOMPARE(e.toPlainText(), "~~par\n" + changed);
		e.setPlainText("```mermaid\n<script>alert(1)</script>\n```");
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QVERIFY(e.html(false).contains("&lt;script&gt;"));
		QVERIFY(!e.html(false).contains("<script>"));
		e.setPlainText("```mermaid\n" + QString(50001, 'A') + "\n```");
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 5000);
		QVERIFY(!e.html(false).contains("data:image"));
		QVERIFY(e.document()->findBlockByNumber(1).isVisible());
	}
#endif
	void render()
	{
		auto window = std::make_unique<Window>(true);
		window->show();
		auto& e = window->editor();
		QVERIFY(!e.document()->isModified());
		QVERIFY(e.html(true).contains("data:image/png;base64,"));
		QVERIFY(!e.html(false).contains("<style>"));
		QVERIFY(e.picture("https://invalid.invalid/pic.png").isNull());
		PrintDocument doc(window.get());
		e.preparePrint(doc);
		QByteArray bytes;
		QBuffer buffer(&bytes);
		QVERIFY(buffer.open(QIODevice::WriteOnly));
		{
			QPdfWriter pdf(&buffer);
			pdf.setResolution(96);
			doc.print(&pdf);
		}
		QVERIFY(bytes.startsWith("%PDF"));
		QVERIFY(bytes.size() > 1000);
		const auto before = e.toPlainText();
		for (int i = 0; i < themes().size(); ++i)
			window->setTheme(i);
		window->resize(630, 430);
		e.view(false, true, true);
		e.jump(99);
		QVERIFY(!window->grab().isNull());
		QCOMPARE(e.toPlainText(), before);
		QVERIFY(!e.document()->isModified());
	}
};
int main(int argc, char** argv)
{
#ifdef Q_OS_MACOS
	if (argc == 2 && QByteArrayView(argv[1]) == "--render-mermaid")
		return renderMermaid();
#endif
	QApplication app(argc, argv);
	WritingTests tests;
	return QTest::qExec(&tests, argc, argv);
}
#include "writing_tests.moc"
