#include "preferencewindow.h"
#include "window.h"
#include <QAbstractTextDocumentLayout>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QPainter>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <limits>

class PreferencesTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;
	template<typename T>
	static void choose(T Preferences::* field, const T& value)
	{
		auto next = preferences();
		next.*field = value;
		PreferenceStore::instance().set(next, false);
	}
	static QAction* named(const Window& window, const QString& name)
	{
		for (const auto action : window.commands())
			if (action->property("command").toString() == name)
				return action;
		return nullptr;
	}
	static void show(Editor& page, const QString& text)
	{
		TextFile file;
		file.text = text;
		page.load(std::move(file), {});
	}
	static QRectF box(const Editor& page, int line)
	{
		return page.document()->documentLayout()->blockBoundingRect(
		  page.document()->findBlockByNumber(line));
	}
	// Qt leaves the space below the last line out of the height of a block.
	static qreal height(const Editor& page, int line)
	{
		return box(page, line + 1).top() - box(page, line).top();
	}
	static qreal fontSize(const Editor& page, int line, int at = 0)
	{
		const auto block = page.document()->findBlockByNumber(line);
		for (const auto& range : block.layout()->formats())
			if (range.start <= at && at < range.start + range.length)
				return range.format.font().pixelSize();
		return 0;
	}

  private slots:
	void initTestCase()
	{
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Preferences");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
		QVERIFY(QSettings().fileName().startsWith(profile.path()));
	}
	void cleanup()
	{
		PreferenceStore::instance().set({}, false);
		QSettings().clear();
	}
	void everyFieldHasAControl()
	{
		PreferenceWindow window({}, false, nullptr);
		Preferences::visit(preferences(),
						   [&](const char* key, const auto&)
						   {
							   // QTextEdit can only scroll the whole page, so
							   // code always wraps.
							   if (QByteArrayView(key) == "wrapCode")
								   return;
							   QVERIFY2(window.findChild<QWidget*>(key), key);
						   });
	}
	void changesApplyAtOnce()
	{
		PreferenceWindow window({}, true, nullptr);
		window.findChild<QSpinBox*>("fontSize")->setValue(20);
		QCOMPARE(preferences().fontSize, 20);
		QCOMPARE(QSettings().value("preferences/fontSize").toInt(), 20);
		window.findChild<QDoubleSpinBox*>("lineHeight")->setValue(1.8);
		QCOMPARE(preferences().lineHeight, 1.8);
		window.findChild<QCheckBox*>("rightToLeft")->setChecked(true);
		QVERIFY(preferences().rightToLeft);
		auto ending = window.findChild<QComboBox*>("trailingNewline");
		ending->setCurrentIndex(ending->findData(0));
		QCOMPARE(preferences().trailingNewline, 0);
		// Out of range input is limited.
		window.findChild<QSpinBox*>("fontSize")->setValue(200);
		QCOMPARE(preferences().fontSize, 32);
		// A change from elsewhere shows up.
		choose(&Preferences::fontSize, 18);
		QCOMPARE(window.findChild<QSpinBox*>("fontSize")->value(), 18);
		window.restoreDefaults();
		QVERIFY(preferences() == Preferences{});
		QCOMPARE(window.findChild<QSpinBox*>("fontSize")->value(), 16);
		QVERIFY(!QSettings().contains("preferences/fontSize"));
	}
	void unknownChoicesStay()
	{
		choose(&Preferences::defaultEncoding, QString("koi8-r"));
		PreferenceWindow window({}, false, nullptr);
		auto box = window.findChild<QComboBox*>("defaultEncoding");
		QCOMPARE(box->currentText(), "koi8-r");
		QCOMPARE(preferences().defaultEncoding, "koi8-r");
	}
	void textIsCheckedBeforeUse()
	{
		PreferenceWindow window({}, false, nullptr);
		const auto enter = [&](const char* name, const QString& text)
		{
			auto line = window.findChild<QLineEdit*>(name);
			line->clear();
			QTest::keyClicks(line, text);
			QTest::keyClick(line, Qt::Key_Return);
		};
		auto server = window.findChild<QLineEdit*>("plantumlServer");
		QTest::keyClicks(server, "https://example.org/uml");
		// Nothing half typed may be contacted.
		QVERIFY(preferences().plantumlServer.isEmpty());
		QTest::keyClick(server, Qt::Key_Return);
		QCOMPARE(preferences().plantumlServer, "https://example.org/uml");
		enter("plantumlServer", "file:///etc");
		QCOMPARE(preferences().plantumlServer, "https://example.org/uml");
		enter("plantumlServer", "");
		QVERIFY(preferences().plantumlServer.isEmpty());
		enter("lineWidth", "80");
		QVERIFY(preferences().lineWidth.isEmpty());
		enter("lineWidth", "80ch");
		QCOMPARE(preferences().lineWidth, "80ch");
		enter("imageFolder", "../outside");
		QCOMPARE(preferences().imageFolder, "assets");
		enter("uploader", "/no/such/program");
		QVERIFY(preferences().uploader.isEmpty());
		enter("searchExclusions", " a, b ,,a, *.tmp ");
		QCOMPARE(preferences().searchExclusions,
				 QStringList({ "a", "b", "*.tmp" }));
		// Closing the window accepts the last text.
		auto names = window.findChild<QLineEdit*>("treeExclusions");
		QTest::keyClicks(names, "build");
		window.done(0);
		QCOMPARE(preferences().treeExclusions, QStringList("build"));
	}
	void widths_data()
	{
		QTest::addColumn<QString>("text");
		QTest::addColumn<bool>("valid");
		for (const auto text : { "80ch", "900px", "70%", " 72.5 CH ", "100%" })
			QTest::newRow(text) << QString(text) << true;
		for (const auto text :
			 { "", "80", "ch", "-80ch", "5ch", "120%", "0%", "80em", "1e3px" })
			QTest::newRow(*text ? text : "empty") << QString(text) << false;
	}
	void widths()
	{
		QFETCH(QString, text);
		QFETCH(bool, valid);
		QCOMPARE(Preferences::width(text).has_value(), valid);
	}
	void damagedValues()
	{
		QSettings settings;
		settings.setValue("preferences/fontSize", 900);
		settings.setValue("preferences/codeFontSize", -1);
		settings.setValue("preferences/lineHeight",
						  std::numeric_limits<double>::quiet_NaN());
		settings.setValue("preferences/lineWidth", "wide");
		settings.setValue("preferences/tabWidth", 0);
		settings.setValue("autoSaveSeconds", -4);
		settings.setValue("wordsPerMinute", 100000);
		PreferenceStore::instance().load();
		QCOMPARE(preferences().fontSize, 32);
		QCOMPARE(preferences().codeFontSize, 12);
		QCOMPARE(preferences().lineHeight, 1.36);
		QVERIFY(preferences().lineWidth.isEmpty());
		QCOMPARE(preferences().tabWidth, 1);
		QCOMPARE(preferences().autoSaveSeconds, 1);
		QCOMPARE(preferences().wordsPerMinute, 382);
	}
	void olderSettings()
	{
		QSettings settings;
		settings.setValue("autoSave", false);
		settings.setValue("autoSaveSeconds", 45);
		settings.setValue("restoreSession", false);
		settings.setValue("wordsPerMinute", 250);
		settings.setValue("imageFolder", "pictures");
		settings.setValue("copyImages", true);
		settings.setValue("spelling", true);
		settings.setValue("shortcuts/File › Auto Save Interval", "Ctrl+Alt+J");
		settings.setValue("shortcuts/Paragraph › Task List", "Ctrl+Alt+7");
		PreferenceStore::instance().load();
		QVERIFY(!preferences().autoSave);
		QCOMPARE(preferences().autoSaveSeconds, 45);
		QCOMPARE(preferences().startUp, "blank");
		QCOMPARE(preferences().wordsPerMinute, 250);
		QCOMPARE(preferences().imageFolder, "pictures");
		QCOMPARE(preferences().imageAction, "folder");
		QVERIFY(preferences().spelling);
		// Going back to a default must win over the old value.
		PreferenceStore::instance().set({}, true);
		PreferenceStore::instance().load();
		QVERIFY(preferences() == Preferences{});
		// Another change keeps what came from the old settings.
		settings.setValue("restoreSession", false);
		PreferenceStore::instance().load();
		auto next = preferences();
		next.fontSize = 20;
		PreferenceStore::instance().set(next, true);
		PreferenceStore::instance().load();
		QCOMPARE(preferences().startUp, "blank");
		QCOMPARE(QSettings().value("shortcuts/File › Auto Save Delay"),
				 "Ctrl+Alt+J");
		QCOMPARE(QSettings().value("shortcuts/Paragraph › List › Task List"),
				 "Ctrl+Alt+7");
		QVERIFY(!QSettings().contains("shortcuts/Paragraph › Task List"));
		// Every new name must be the name of a command.
		Window window(true);
		for (const auto key : { "Paragraph › List › Outdent",
								"Paragraph › Table › Align Center",
								"Paragraph › Block › Duplicate Block",
								"Paragraph › Block › Delete Block",
								"Format › Image › Insert Image",
								"Format › Image › Image Folder",
								"File › Export › HTML Without Styles",
								"File › Export › Plain Text" })
			QVERIFY2(named(window, key), key);
	}
	void menusAgree()
	{
		Window window(true);
		PreferenceWindow panel({}, false, nullptr);
		auto save = named(window, "File › Auto Save");
		auto resume = named(window, "File › Restore Windows at Startup");
		auto copy = named(window, "Format › Image › Copy Images Into Image Folder");
		QVERIFY(save->isChecked() && resume->isChecked() && !copy->isChecked());
		save->trigger();
		QVERIFY(!panel.findChild<QCheckBox*>("autoSave")->isChecked());
		QVERIFY(!panel.findChild<QWidget*>("autoSaveSeconds")->isEnabled());
		resume->trigger();
		QCOMPARE(
		  panel.findChild<QComboBox*>("startUp")->currentData().toString(),
		  "blank");
		choose(&Preferences::startUp, QString("lastFolder"));
		QVERIFY(!resume->isChecked());
		QCOMPARE(preferences().startUp, "lastFolder");
		copy->trigger();
		QCOMPARE(preferences().imageAction, "folder");
		QVERIFY(Editor::images.copy);
		choose(&Preferences::imageAction, QString("upload"));
		QVERIFY(!copy->isChecked());
		QCOMPARE(preferences().imageAction, "upload");
		choose(&Preferences::imageFolder, QString("figures"));
		QCOMPARE(Editor::images.folder, "figures");
		choose(&Preferences::imageFolder, QString("assets"));
		if (auto check = named(window, "Edit › Check Spelling"))
		{
			choose(&Preferences::spelling, true);
			QVERIFY(check->isChecked());
			choose(&Preferences::spelling, false);
			QVERIFY(!check->isChecked());
		}
	}
	void opensFromTheMenu()
	{
		Window window(true);
		window.show();
		auto item = named(window, "File › Preferences");
		QVERIFY(item);
		QCOMPARE(item->shortcut(), QKeySequence("Ctrl+,"));
		item->trigger();
		const QPointer panel(&window.showPreferences());
		QVERIFY(panel->isVisible());
		item->trigger();
		QCOMPARE(&window.showPreferences(), panel.data());
		// The theme follows in both directions.
		auto box = panel->findChild<QComboBox*>("theme");
		QCOMPARE(box->currentText(), "Paper");
		window.setTheme(1);
		QCOMPARE(box->currentText(), "Night");
		box->setCurrentIndex(2);
		emit box->activated(2);
		QCOMPARE(window.editor().colors.name, "Newsprint");
		QCOMPARE(chrome::theme(*panel).name, "Newsprint");
		QCOMPARE(panel->palette().color(QPalette::Window),
				 window.editor().colors.paper);
		// It must not keep the program running.
		QVERIFY(window.close());
		QVERIFY(!panel || !panel->isVisible());
		QPointer<PreferenceWindow> late;
		{
			Window other(true);
			late = &other.showPreferences();
		}
		QVERIFY(!late);
	}
	void searching()
	{
		PreferenceWindow window({}, false, nullptr);
		window.show();
		auto pages = window.findChild<QListWidget*>("pages");
		const auto visible = [&]
		{
			QStringList names;
			for (int i = 0; i < pages->count(); ++i)
				if (!pages->item(i)->isHidden())
					names.append(pages->item(i)->text());
			return names;
		};
		QCOMPARE(visible().size(), 8);
		window.filter("LINE numbers");
		QCOMPARE(visible(), QStringList("Editor"));
		QVERIFY(window.findChild<QWidget*>("codeLineNumbers")->isVisible());
		QVERIFY(!window.findChild<QWidget*>("fontSize")->isVisible());
		window.filter("privacy");
		QCOMPARE(visible(), QStringList({ "Markdown", "Images" }));
		window.filter("no such thing");
		QVERIFY(visible().isEmpty());
		window.filter("");
		QCOMPARE(visible().size(), 8);
		pages->setCurrentRow(1);
		QVERIFY(window.findChild<QWidget*>("fontSize")->isVisible());
	}
	void textSizes()
	{
		Window window(true);
		auto& page = window.editor();
		show(page, "plain\n# Title\n```\ncode\n```\nend");
		QCOMPARE(fontSize(page, 0), 16);
		QCOMPARE(fontSize(page, 1, 2), 30);
		QCOMPARE(fontSize(page, 3), 14);
		const auto before = page.source();
		const auto normal = height(page, 0);
		choose(&Preferences::fontSize, 24);
		QCOMPARE(fontSize(page, 0), 24);
		QCOMPARE(fontSize(page, 1, 2), 45);
		QCOMPARE(fontSize(page, 3), 14);
		QVERIFY(height(page, 0) > normal * 1.4);
		choose(&Preferences::codeFontSize, 20);
		QCOMPARE(fontSize(page, 3), 20);
		QCOMPARE(fontSize(page, 0), 24);
		// The zoom of the window multiplies both.
		page.apply(page.colors, 2);
		QCOMPARE(fontSize(page, 0), 48);
		QCOMPARE(fontSize(page, 3), 40);
		page.view(true, false, false);
		QCOMPARE(fontSize(page, 0), 40);
		page.view(false, false, false);
		QCOMPARE(fontSize(page, 0), 48);
		QCOMPARE(page.source(), before);
		QVERIFY(!page.document()->isModified());
		QVERIFY(!page.document()->isUndoAvailable());
	}
	void families()
	{
		Window window(true);
		auto& page = window.editor();
		choose(&Preferences::fontFamily, QString("Georgia"));
		choose(&Preferences::codeFontFamily, QString("Courier"));
		QCOMPARE(page.colors.font(16).family(), "Georgia");
		QCOMPARE(page.colors.font(16, true).family(), "Courier");
		choose(&Preferences::fontFamily, QString());
		QCOMPARE(page.colors.font(16).family(), page.colors.family);
	}
	void lineHeights()
	{
		Window window(true);
		auto& page = window.editor();
		show(page, "one\ntwo\nthree");
		const auto normal = height(page, 1);
		page.insertPlainText("typed ");
		choose(&Preferences::lineHeight, 2.0);
		QVERIFY(qAbs(height(page, 1) / normal - 2 / 1.36) < 0.05);
		QCOMPARE(page.source(), "typed one\ntwo\nthree");
		page.undo();
		QCOMPARE(page.source(), "one\ntwo\nthree");
		QVERIFY(!page.document()->isModified());
		// The setting was no edit, so it adds no step.
		QVERIFY(!page.document()->isUndoAvailable());
		page.redo();
		QCOMPARE(page.source(), "typed one\ntwo\nthree");
		QVERIFY(qAbs(height(page, 1) / normal - 2 / 1.36) < 0.05);
		// A new line and a new note get it as well.
		page.insertPlainText("\nmore");
		show(page, "one\ntwo\nthree");
		QVERIFY(qAbs(height(page, 1) / normal - 2 / 1.36) < 0.05);
	}
	void hiddenLinesKeepTheirHeight_data()
	{
		QTest::addColumn<QString>("family");
		QTest::addColumn<double>("lineHeight");
		QTest::newRow("default") << QString() << 1.36;
		QTest::newRow("tall") << QString() << 2.0;
		QTest::newRow("tight") << QString() << 1.2;
		QTest::newRow("font") << QString("Georgia") << 1.6;
	}
	void hiddenLinesKeepTheirHeight()
	{
		QFETCH(QString, family);
		QFETCH(double, lineHeight);
		Window window(true);
		window.show();
		auto& page = window.editor();
		choose(&Preferences::fontFamily, family);
		choose(&Preferences::lineHeight, lineHeight);
		show(page,
			 "start\n[TOC]\ntext\n# A\n# B\n# C\n# D\n"
			 "| a | b |\n|---|---|\n| c | d |\nend");
		window.updateInfo();
		QCOMPARE(page.contents.size(), 4);
		QVERIFY2(qAbs(height(page, 1) - 100) < 8,
				 qPrintable(QString::number(height(page, 1))));
		const auto row = page.rowHeight(page.document()->findBlockByNumber(9));
		QVERIFY2(qAbs(height(page, 9) - row) < 4,
				 qPrintable(QString::number(height(page, 9) - row)));
	}
	void lineWidths()
	{
		Window window(true);
		window.resize(1700, 800);
		window.show();
		auto& page = window.editor();
		choose(&Preferences::lineWidth, QString("600px"));
		// The scroll bar takes its part.
		QVERIFY2(qAbs(page.viewport()->width() - 600) <= 12,
				 qPrintable(QString::number(page.viewport()->width())));
		choose(&Preferences::lineWidth, QString("50%"));
		QVERIFY(qAbs(page.viewport()->width() - page.width() / 2) <= 12);
		choose(&Preferences::lineWidth, QString("60ch"));
		const auto letter =
		  QFontMetricsF(page.colors.font(16)).horizontalAdvance('0');
		QVERIFY(qAbs(page.viewport()->width() - 60 * letter) <= 12);
		// Text never leaves the window.
		choose(&Preferences::lineWidth, QString("5000px"));
		QVERIFY(page.viewport()->width() <= page.width() - 60);
		choose(&Preferences::lineWidth, QString());
		QVERIFY(page.viewport()->width() <= 1024);
	}
	void numbersStayOutOfTheText()
	{
		Window window(true);
		window.show();
		auto& page = window.editor();
		const QString text = "a\n```\nfirst\nsecond\n\nfourth\n```\nend";
		show(page, text);
		const auto width = page.viewport()->width();
		const auto ink = [&]
		{
			const auto part =
			  page.grab(QRect(0, 0, page.viewport()->x(), page.height()))
				.toImage();
			int rows = 0;
			for (int y = 0; y < part.height(); ++y)
				for (int x = 0; x < part.width(); ++x)
					if (part.pixelColor(x, y).lightness() < 200)
					{
						++rows;
						break;
					}
			return rows;
		};
		QCOMPARE(ink(), 0);
		choose(&Preferences::codeLineNumbers, true);
		QVERIFY(ink() > 20);
		QCOMPARE(page.viewport()->width(), width);
		QCOMPARE(page.source(), text);
		page.view(true, false, false);
		QCOMPARE(ink(), 0);
		const auto left = page.viewport()->x();
		choose(&Preferences::sourceLineNumbers, true);
		QVERIFY(page.viewport()->x() > left);
		QVERIFY(ink() > 40);
		// More digits need more room.
		const auto narrow = page.viewport()->x();
		page.insertPlainText(QString(200, '\n'));
		QTRY_VERIFY(page.viewport()->x() > narrow);
		choose(&Preferences::codeLineNumbers, false);
		choose(&Preferences::sourceLineNumbers, false);
		QCOMPARE(page.viewport()->x(), left);
	}
	void rightToLeft()
	{
		Window window(true);
		window.show();
		auto& page = window.editor();
		show(page,
			 "- [ ] item\n```\ncode\n```\n| a | b |\n|---|---|\n| c | d |");
		const auto x = [&](int line)
		{
			const auto block = page.document()->findBlockByNumber(line);
			return block.layout()->lineAt(0).naturalTextRect().center().x();
		};
		const auto middle = page.viewport()->width() / 2;
		QVERIFY(x(0) < middle && x(2) < middle);
		choose(&Preferences::rightToLeft, true);
		QVERIFY(x(0) > middle);
		QVERIFY(x(2) < middle);
		QVERIFY(!page.document()->isModified());
		const auto y = [&](int line)
		{
			return int(box(page, line).center().y()) -
				   page.verticalScrollBar()->value();
		};
		// The checkbox and the first column are on the right.
		QTest::mouseClick(page.viewport(),
						  Qt::LeftButton,
						  {},
						  { page.viewport()->width() - 10, y(0) });
		QVERIFY(page.source().startsWith("- [x] item"));
		QTest::mouseClick(page.viewport(),
						  Qt::LeftButton,
						  {},
						  { page.viewport()->width() - 30, y(6) });
		QCOMPARE(page.document()->characterAt(page.textCursor().position()),
				 'c');
		choose(&Preferences::rightToLeft, false);
		QVERIFY(x(0) < middle);
	}
	void tabs()
	{
		Window window(true);
		auto& page = window.editor();
		show(page, "");
		choose(&Preferences::tabWidth, 4);
		QTest::keyClick(&page, Qt::Key_Tab);
		QCOMPARE(page.source(), "    ");
		show(page, "text\nmore");
		page.selectAll();
		page.indent(false);
		QCOMPARE(page.source(), "    text\n    more");
		page.selectAll();
		page.indent(true);
		QCOMPARE(page.source(), "text\nmore");
		show(page, "- item");
		page.indent(false);
		QCOMPARE(page.source(), "  - item");
	}
	void scrollBar()
	{
		Window window(true);
		auto& page = window.editor();
		QCOMPARE(page.verticalScrollBarPolicy(), Qt::ScrollBarAsNeeded);
		choose(&Preferences::hideScrollBar, true);
		QCOMPARE(page.verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
	}
	void savesAfterTheLastChange()
	{
		QTemporaryDir folder;
		const auto path = folder.filePath("note.md");
		const auto read = [&]
		{
			QFile file(path);
			return file.open(QIODevice::ReadOnly) ? file.readAll()
												  : QByteArray{};
		};
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write("text");
		file.close();
		choose(&Preferences::autoSaveSeconds, 1);
		Window window;
		window.openPath(path);
		auto& page = window.editor();
		page.moveCursor(QTextCursor::End);
		page.insertPlainText(" a");
		QTest::qWait(700);
		page.insertPlainText("b");
		QTest::qWait(700);
		// The second change started the delay again.
		QCOMPARE(read(), "text");
		// Moving the cursor is not a change.
		page.moveCursor(QTextCursor::Start);
		QTRY_COMPARE_WITH_TIMEOUT(read(), "text ab", 500);
		QVERIFY(!page.document()->isModified());
		choose(&Preferences::autoSave, false);
		page.insertPlainText("c");
		QTest::qWait(1200);
		QCOMPARE(read(), "text ab");
		// Turning it on includes changes made before.
		choose(&Preferences::autoSave, true);
		QTRY_COMPARE_WITH_TIMEOUT(read(), "ctext ab", 2000);
	}
};

QTEST_MAIN(PreferencesTests)
#include "preferences_tests.moc"
