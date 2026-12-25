#include "picker.h"
#include "window.h"
#include <QAbstractTextDocumentLayout>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QScrollBar>
#include <QSplitter>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <cmath>

class UiTests final : public QObject
{
	Q_OBJECT
	static QAction* command(const Window& window, const QString& name)
	{
		for (const auto action : window.commands())
			if (action->text() == name)
				return action;
		return nullptr;
	}
	static double light(const QColor& color)
	{
		const auto part = [](double value)
		{
			return value <= 0.03928 ? value / 12.92
									: std::pow((value + 0.055) / 1.055, 2.4);
		};
		return 0.2126 * part(color.redF()) + 0.7152 * part(color.greenF()) +
			   0.0722 * part(color.blueF());
	}
	static double contrast(const QColor& a, const QColor& b)
	{
		const auto x = light(a), y = light(b);
		return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05);
	}
	static QTextBlock line(const Editor& e, int number)
	{
		return e.document()->findBlockByNumber(number);
	}

	static void open(Editor& e, const QString& text)
	{
		TextFile note;
		note.text = text;
		e.load(note, {});
	}

  private slots:
	void contrasts()
	{
		for (const auto& t : themes())
		{
			const auto name = t.name.toUtf8();
			for (const auto& text : { t.ink, t.muted, t.link })
				for (const auto& back : { t.paper, t.stripe })
					QVERIFY2(contrast(text, back) >= 4.5, name);
			for (const auto& back : { t.active, t.selected, t.sidebar })
				QVERIFY2(contrast(t.ink, back) >= 4.5, name);
			QVERIFY2(contrast(t.muted, t.sidebar) >= 4.5, name);
			QVERIFY2(contrast(QColor(chrome::colored("$error", t)), t.paper) >= 4.5,
					 name);
			// The label of the default button.
			QVERIFY2(contrast(t.paper, t.accent) >= 4.5, name);
		}
	}
	void sheets()
	{
		for (const auto& t : themes())
		{
			const auto sheet = chrome::sheet(t);
			QVERIFY(!sheet.contains('$'));
			QCOMPARE(sheet.count('{'), sheet.count('}'));
		}
		QCOMPARE(chrome::colored("a{color:$muted}", themes().first()),
				 "a{color:" + themes().first().muted.name() + "}");
	}
	void themeOfPopups()
	{
		Window window(true);
		window.setTheme(1);
		QWidget child(&window);
		QCOMPARE(chrome::theme(child).name, themes().at(1).name);
		QWidget alone;
		QCOMPARE(chrome::theme(alone).name, themes().first().name);
		// A framed popup keeps its contents clear of the shadow.
		chrome::frame(child);
		QCOMPARE(child.contentsMargins().left(), chrome::shadow);
		child.resize(200, 120);
		QImage image(child.size(), QImage::Format_ARGB32);
		image.fill(Qt::white);
		child.render(&image);
		QCOMPARE(image.pixelColor(100, 60), themes().at(1).paper);
		QVERIFY(image.pixelColor(0, 0) != themes().at(1).paper);
	}
	void calmAtRest()
	{
		Window window(true);
		window.show();
#ifdef Q_OS_MACOS
		QCOMPARE(window.menuBar()->height(), 0);
#endif
		auto tabs = window.findChild<QTabWidget*>();
		QVERIFY(!tabs->tabBar()->isVisible());
		window.newDocument();
		window.editor().insertPlainText("x");
		window.newDocument();
		QCOMPARE(tabs->count(), 2);
		QVERIFY(tabs->tabBar()->isVisible());
		const auto counter = window.findChild<QToolButton*>("words");
		QVERIFY(counter->isHidden());
		const auto corner = window.findChild<QWidget*>("corner");
		QVERIFY(!corner->property("open").toBool());
		// Quiet controls keep their place and name while they are invisible.
		const auto reveals = window.findChildren<chrome::Reveal*>();
		QCOMPARE(reveals.size(), 2);
		for (const auto reveal : reveals)
		{
			reveal->show(true);
			QVERIFY(reveal->visible());
		}
		QVERIFY(!counter->isHidden());
		for (const auto reveal : reveals)
			reveal->show(false);
		QVERIFY(counter->isHidden());
		for (const auto button : window.findChildren<QToolButton*>())
			if (button->objectName().isEmpty() && !button->icon().isNull() &&
				button->parentWidget()->objectName() == "footer")
			{
				QVERIFY(button->isVisible());
				QVERIFY(!button->accessibleName().isEmpty());
			}
		window.newDocument();
	}
	void toolbarActionsStayInMenus()
	{
		Window window(true);
		for (const auto& name : { "Toggle Sidebar",
								  "Search Files",
								  "New",
								  "Open Quickly…",
								  "Word Count",
								  "Source Code Mode",
								  "Outline",
								  "Files",
								  "File Tree",
								  "Open Folder…" })
			QVERIFY2(command(window, name), name);
	}
	void windowTitle()
	{
		QTemporaryDir dir;
#ifdef Q_OS_WIN
		const auto path = dir.filePath("odd [] name.md");
#else
		const auto path = dir.filePath("odd [*] name.md");
#endif
		QVERIFY(!writeBytes(path, "text"));
		Window window(true);
		window.show();
		window.openPath(path);
		QCOMPARE(window.windowFilePath(), window.editor().path);
		QVERIFY(!window.isWindowModified());
		window.editor().insertPlainText("more ");
		QVERIFY(window.isWindowModified());
		window.editor().undo();
		QVERIFY(!window.isWindowModified());
		window.newDocument();
		QVERIFY(window.windowFilePath().isEmpty());
	}
	void sidebarHasOnePanel()
	{
		Window window(true);
		window.show();
		const auto side = window.findChild<QWidget*>("side");
		const auto title = side->findChild<QLabel*>("paneTitle");
		const auto stack = side->findChild<QStackedWidget*>();
		command(window, "Files")->trigger();
		QCOMPARE(title->text(), "FILES");
		QCOMPARE(stack->currentIndex(), 1);
		command(window, "Search Files")->trigger();
		QCOMPARE(title->text(), "SEARCH");
		command(window, "Outline")->trigger();
		QCOMPARE(title->text(), "OUTLINE");
		QCOMPARE(stack->currentIndex(), 0);
		// The keyboard reaches the outline.
		const auto tree = window.findChild<chrome::QuietTree*>("outline");
		tree->setFocus(Qt::TabFocusReason);
		const auto target = tree->topLevelItem(0)->child(1);
		tree->setCurrentItem(target);
		emit tree->itemActivated(target, 0);
		QCOMPARE(window.editor().textCursor().block().text(),
				 "## " + tree->topLevelItem(0)->child(1)->toolTip(0));
	}
	void spacesAreFormats()
	{
		Editor e(nullptr);
		e.resize(800, 600);
		e.show();
		const QString text =
		  "# One\n\ntext\n\n## Two\n- a\n- b\n\n```\ncode\n```\n\nend";
		open(e, text);
		QCOMPARE(e.source(), text);
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.document()->isUndoAvailable());
		QCOMPARE(line(e, 2).blockFormat().topMargin(), 0.0);
		const auto space = line(e, 4).blockFormat().topMargin();
		QVERIFY(space > 0);
		QVERIFY(line(e, 6).blockFormat().topMargin() > 0);
		QVERIFY(line(e, 9).blockFormat().rightMargin() > 0);
		// Spaces follow the zoom.
		e.apply(themes().first(), 2);
		QCOMPARE(line(e, 4).blockFormat().topMargin(), 2 * space);
		e.apply(themes().first(), 1);
		QCOMPARE(e.source(), text);
		QVERIFY(!e.document()->isModified());
		// Neither an open file nor a saved one looks edited after a zoom.
		e.insertPlainText("x");
		e.document()->setModified(false);
		e.apply(themes().first(), 1.5);
		QCOMPARE(line(e, 4).blockFormat().topMargin(), 1.5 * space);
		QVERIFY(!e.document()->isModified());
		e.apply(themes().first(), 1);
		QVERIFY(!e.document()->isModified());
		e.undo();
		QCOMPARE(e.source(), text);
		QVERIFY(e.document()->isModified());
		// One undo step reverts both the edit and its space.
		e.jump(line(e, 2).position());
		e.prefix("## ");
		QCOMPARE(line(e, 2).blockFormat().topMargin(), space);
		e.undo();
		QCOMPARE(e.source(), text);
		QCOMPARE(line(e, 2).blockFormat().topMargin(), 0.0);
		e.redo();
		QVERIFY(e.source().contains("## text"));
	}
	void undoWithSpaces_data()
	{
		QTest::addColumn<QString>("start");
		QTest::addColumn<QString>("typed");
		QTest::addColumn<bool>("keys");
		for (const bool keys : { true, false })
			for (const auto& start : { "# A\none", "- A\none", "one\ntwo" })
				for (const auto& typed : { "x", "# ", "- ", "```" })
					QTest::addRow("%s %s %d", start, typed, keys)
					  << QString(start) << QString(typed) << keys;
	}
	void undoWithSpaces()
	{
		QFETCH(QString, start);
		QFETCH(QString, typed);
		QFETCH(bool, keys);
		Editor e(nullptr);
		e.show();
		open(e, start);
		e.jump(0);
		if (keys)
			QTest::keyClicks(&e, typed);
		else
			e.insertPlainText(typed);
		// This was lost when the edit changed an indent.
		QVERIFY(e.document()->isModified());
		int steps = 0;
		const auto edited = e.source();
		while (e.source() != start && steps < 10)
		{
			const auto before = e.source();
			e.undo();
			// Every step changes the text, not only its spaces.
			QVERIFY(e.source() != before);
			++steps;
		}
		QCOMPARE(e.source(), start);
		QVERIFY(steps <= typed.size());
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.document()->isUndoAvailable());
		for (int i = 0; i < steps; ++i)
			e.redo();
		QCOMPARE(e.source(), edited);
		QVERIFY(!e.document()->isRedoAvailable());
	}
	void codePanel()
	{
		Editor e(nullptr);
		e.resize(800, 600);
		e.show();
		open(e, "text\n\n```\na\n\nb\n```\n\nend");
		const auto image = e.viewport()->grab().toImage();
		const auto at = [&](int number)
		{
			const auto box =
			  e.document()->documentLayout()->blockBoundingRect(line(e, number));
			// The panel reaches the right edge, whatever the text.
			const auto ratio = image.devicePixelRatio();
			return image.pixelColor(
			  int((e.viewport()->width() - 20) * ratio),
			  int((box.center().y() - e.verticalScrollBar()->value()) * ratio));
		};
		QCOMPARE(at(3), e.colors.stripe);
		QCOMPARE(at(4), e.colors.stripe);
		QCOMPARE(at(0), e.colors.paper);
		QCOMPARE(at(8), e.colors.paper);
	}
	void headingCaret()
	{
		Editor e(nullptr);
		e.resize(800, 600);
		e.show();
		open(e, "# Title");
		QCOMPARE(e.textCursor().position(), 2);
		// It was one pixel high here.
		QVERIFY(e.cursorRect().height() > 20);
		QVERIFY(e.cursorRect().left() < 4);
	}
	void closeTabs()
	{
		Window window(true);
		window.show();
		window.newDocument();
		window.editor().insertPlainText("x");
		window.newDocument();
		const auto tabs = window.findChild<QTabWidget*>();
		const int before = tabs->count();
		QVERIFY(before >= 2);
		const auto cross = qobject_cast<QAbstractButton*>(
		  tabs->tabBar()->tabButton(0, QTabBar::RightSide));
		QVERIFY(cross && !cross->accessibleName().isEmpty());
		static_cast<Editor*>(tabs->widget(0))->document()->setModified(false);
		const auto first = tabs->widget(0);
		QTest::mouseClick(cross, Qt::LeftButton);
		QCOMPARE(tabs->count(), before - 1);
		QVERIFY(tabs->indexOf(first) < 0);
	}
	void manyTabs()
	{
		QTemporaryDir dir;
		Window window(true);
		window.resize(900, 600);
		window.show();
		for (int i = 0; i < 12; ++i)
		{
			const auto name =
			  dir.filePath(QString("A note with a long name %1.md").arg(i));
			QVERIFY(!writeBytes(name, "text"));
			window.openPath(name);
		}
		const auto bar = window.findChild<QTabWidget*>()->tabBar();
		for (int i = 0; i < bar->count(); ++i)
			QVERIFY(bar->tabRect(i).width() >= 100);
		// The current tab is in sight, and so is a way to the others.
		QVERIFY(bar->rect().intersects(bar->tabRect(bar->currentIndex())));
		QVERIFY(bar->usesScrollButtons());
	}
	void menuGroups()
	{
		Window window(true);
		QList<QMenu*> menus;
		for (const auto top : window.menuBar()->actions())
			menus.append(top->menu());
		for (qsizetype i = 0; i < menus.size(); ++i)
		{
			const auto menu = menus.at(i);
			const auto name = menu->title().toUtf8();
			// The themes are a long list by nature.
			if (name == "Dark" || name == "Light")
				continue;
			int group = 0;
			QStringList labels;
			for (const auto action : menu->actions())
			{
				if (!action->isVisible())
					continue;
				if (action->isSeparator())
				{
					QVERIFY2(group > 0, name);
					group = 0;
					continue;
				}
				QVERIFY2(++group <= 10, name);
				QVERIFY2(!labels.contains(action->text()), name);
				labels.append(action->text());
				if (action->menu())
					menus.append(action->menu());
			}
			QVERIFY2(group > 0 || menu->actions().isEmpty(), name);
		}
	}
	void dialogs()
	{
		Window window(true);
		window.setTheme(1);
		window.show();
		QMessageBox message(
		  QMessageBox::Warning, "Title", "Text", QMessageBox::Ok, &window);
		message.show();
		QVERIFY(message.iconPixmap().isNull());
		QCOMPARE(message.text(), "Text");
		QInputDialog input(&window);
		input.setLabelText("Name");
		input.show();
		QVERIFY(input.width() >= 320);
		QCOMPARE(input.palette().color(QPalette::Window), themes().at(1).paper);
	}
	void alertFrame()
	{
		Editor e(nullptr);
		e.resize(600, 500);
		open(e,
			 "> [!NOTE]\n> Text\n> - One\n>   - Two\n> 1. Three\n"
			 "> - [ ] Four\n>\n> End\n\n> Plain\n> - One\n\nLast");
		e.apply(themes().first(), 1);
		e.show();
		e.jump(int(e.toPlainText().size()));
		QCoreApplication::processEvents();
		const auto image = e.viewport()->grab().toImage();
		const auto frame = [&](int number)
		{
			const auto rect =
			  e.document()->documentLayout()->blockBoundingRect(line(e, number));
			const double scale = image.devicePixelRatio();
			return image.pixelColor(
			  int(1 * scale), int((rect.top() + rect.height() / 2) * scale));
		};
		for (int i = 0; i < 8; ++i)
			QCOMPARE(frame(i), md::alert(u"note")->color);
		QCOMPARE(frame(9), e.colors.border);
		QCOMPARE(frame(10), e.colors.border);
	}
	void htmlTables()
	{
		Editor e(nullptr);
		e.resize(700, 400);
		open(e,
			 "<table><tr><th>A</th><th>B</th></tr>"
			 "<tr><td>C</td><td>D</td></tr></table>\n\nLast");
		e.apply(themes().first(), 1);
		e.show();
		e.jump(int(e.toPlainText().size()));
		int across = 0, down = 0;
		const auto measure = [&]
		{
			const auto image = e.viewport()->grab().toImage();
			const auto ruled = [&](int x, int y)
			{
				const auto color = image.pixelColor(x, y);
				return color == e.colors.rule || color == e.colors.border;
			};
			across = down = 0;
			for (int y = 0; y < image.height(); ++y)
				for (int x = 0, run = 0; x < image.width(); ++x)
					across = qMax(across, run = ruled(x, y) ? run + 1 : 0);
			for (int x = 0; x < image.width(); ++x)
				for (int y = 0, run = 0; y < image.height(); ++y)
					down = qMax(down, run = ruled(x, y) ? run + 1 : 0);
			return across;
		};
		// The table is drawn a moment after the text.
		QTRY_VERIFY(measure() > 40);
		QVERIFY(down < 8);
	}
	void pickerDetails()
	{
		Window window(true);
		window.show();
		auto picker =
		  new Picker(&window, "Pick", { { "One", "Ctrl+1", [] {} } });
		const auto list = picker->findChild<QListWidget*>();
		QCOMPARE(list->item(0)->text(), "One");
		QCOMPARE(list->item(0)->data(chrome::detailRole).toString(), "Ctrl+1");
		picker->show();
		QVERIFY(!picker->grab().isNull());
		picker->close();
	}
};
QTEST_MAIN(UiTests)
#include "ui_tests.moc"
