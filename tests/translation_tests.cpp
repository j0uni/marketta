#include "encodings.h"
#include "exportdialog.h"
#include "foldertree.h"
#include "openwith.h"
#include "picker.h"
#include "popups.h"
#include "preferencewindow.h"
#include "searchpane.h"
#include "translation.h"
#include "window.h"
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QLayout>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QtTest/QTest>

// Set MARKETTA_PICTURES to a folder to get pictures of the windows in the
// pseudo-language and in all languages.
class TranslationTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;

	static QByteArray english()
	{
		QFile file(":/translations/en.txt");
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
	}
	// Every text in brackets, 40% longer and with characters of another script.
	static QByteArray pseudo()
	{
		QByteArray result;
		const auto longer = [](const QByteArray& text)
		{
			QByteArray more;
			for (qsizetype i = 0; i < text.size() * 2 / 5; ++i)
				more += i % 6 == 5 ? " " : "ö";
			return "⟦" + text + " " + more + "漢⟧";
		};
		for (const auto& line : english().split('\n'))
		{
			result += line + '\n';
			if (line.startsWith("en: ") && !line.contains("%n"))
				result += "to: " + longer(line.sliced(4)) + '\n';
			else if (line.startsWith("one: "))
				result.chop(line.size() + 1),
				  result += "one: " + longer(line.sliced(5)) + '\n';
			else if (line.startsWith("other: "))
				result.chop(line.size() + 1),
				  result += "other: " + longer(line.sliced(7)) + '\n';
		}
		return result;
	}
	// The language that a test looks at, or "pseudo".
	inline static QString shown;
	static void languages()
	{
		QTest::addColumn<QString>("code");
		QTest::newRow("pseudo") << "pseudo";
		for (const auto& known : translation::languages())
			if (known.code != "en")
				QTest::newRow(qPrintable(known.code)) << known.code;
	}
	static void useLanguage()
	{
		QFETCH(QString, code);
		shown = code;
		if (code == "pseudo")
			translation::use("de", pseudo());
		else
			translation::use(code);
	}
	// A real language can have the same word as English.
	static bool translated(const QString& text)
	{
		return shown != "pseudo" || text.contains(u'⟦');
	}
	static void picture(QWidget& widget, const QString& name)
	{
		const auto folder = qEnvironmentVariable("MARKETTA_PICTURES");
		if (!folder.isEmpty())
			widget.grab().save(QDir(folder).filePath(
			  (shown.isEmpty() ? QString{} : shown + '-') + name + ".png"));
	}
	// Texts that no language changes.
	static bool neutral(QString text)
	{
		static const QStringList names{ "Aa",
										"PlantUML",
										"Word",
										"OpenDocument",
										"EPUB",
										"LaTeX",
										"Org Mode",
										"RTF",
										"MediaWiki",
										"Textile",
										"Markdown",
										"reStructuredText",
										"AsciiDoc",
										"PDF",
										"HTML",
										"Marketta",
										"Name of a note.md",
										"Notes",
										"assets",
										"×",
										"+",
										"−" };
		text.remove('&').remove(u'…');
		return names.contains(text.trimmed()) || QDir::isAbsolutePath(text) ||
			   std::ranges::any_of(themes(),
								   [&](const Theme& theme)
								   { return theme.name == text; }) ||
			   std::none_of(text.cbegin(),
							text.cend(),
							[](QChar c) { return c.isLetter(); });
	}
	// What a user can read or hear in a window and is still English.
	static QStringList english(const QWidget& root)
	{
		QStringList found;
		const auto look = [&](const QWidget& w, const char* what, QString text)
		{
			if (!translated(text) && !neutral(text))
				found.append(
				  QStringLiteral("%1 %2 %3: %4")
					.arg(
					  w.metaObject()->className(), w.objectName(), what, text));
		};
		auto all = root.findChildren<QWidget*>();
		all.append(const_cast<QWidget*>(&root));
		for (const auto w : all)
		{
			look(*w, "tooltip", w->toolTip());
			look(*w, "name", w->accessibleName());
			look(*w, "description", w->accessibleDescription());
			if (const auto label = qobject_cast<QLabel*>(w))
				look(*w, "label", label->text());
			if (const auto button = qobject_cast<QAbstractButton*>(w))
				look(*w, "button", button->text());
			if (const auto field = qobject_cast<QLineEdit*>(w))
				look(*w, "hint", field->placeholderText());
			if (const auto tabs = qobject_cast<QTabWidget*>(w);
				tabs && !tabs->tabBar()->isHidden())
				for (int i = 0; i < tabs->count(); ++i)
					look(*w, "tab", tabs->tabText(i));
			if (const auto box = qobject_cast<QSpinBox*>(w))
				look(*w, "unit", box->prefix() + box->suffix());
			if (const auto menu = qobject_cast<QMenu*>(w))
				for (const auto action : menu->actions())
					look(*w, "menu", action->text());
		}
		return found;
	}
	// Texts that do not fit where they are.
	static QStringList cut(const QWidget& root)
	{
		QStringList found;
		const auto check = [&](const QWidget& w, const QString& text)
		{
			if (!w.isVisibleTo(&root) || text.isEmpty())
				return;
			const auto wanted = w.minimumSizeHint();
			if (w.width() < wanted.width() || w.height() < wanted.height())
				found.append(QStringLiteral("%1: %2 of %3 x %4 of %5")
							   .arg(text)
							   .arg(w.width())
							   .arg(wanted.width())
							   .arg(w.height())
							   .arg(wanted.height()));
		};
		for (const auto label : root.findChildren<QLabel*>())
			if (label->wordWrap())
			{
				if (label->isVisibleTo(&root) &&
					label->height() < label->heightForWidth(label->width()))
					found.append("wrapped: " + label->text());
			}
			else if (label->sizePolicy().horizontalPolicy() !=
					 QSizePolicy::Ignored)
				check(*label, label->text());
		for (const auto button : root.findChildren<QAbstractButton*>())
		{
			const auto tool = qobject_cast<QToolButton*>(button);
			if (!tool || tool->icon().isNull() ||
				tool->toolButtonStyle() != Qt::ToolButtonIconOnly)
				check(*button, button->text());
		}
		// Siblings must not lie on each other or stick out of their parent.
		for (const auto w : root.findChildren<QWidget*>())
		{
			const auto parent = w->parentWidget();
			if (!w->isVisibleTo(&root) || !parent->layout() ||
				parent->layout()->indexOf(w) < 0 ||
				(!qobject_cast<QLabel*>(w) &&
				 !qobject_cast<QAbstractButton*>(w)))
				continue;
			if (!parent->rect().contains(w->geometry()))
				found.append(
				  QStringLiteral("outside: %1 %2")
					.arg(w->metaObject()->className(), w->objectName()));
		}
		for (const auto area : root.findChildren<QScrollArea*>())
			if (area->isVisibleTo(&root) && area->widget() &&
				area->widget()->width() > area->viewport()->width())
				found.append(QStringLiteral("scrolled: %1 of %2")
							   .arg(area->viewport()->width())
							   .arg(area->widget()->width()));
		return found;
	}
	// Runs something that shows a modal dialog, and looks at that.
	static void during(const std::function<void()>& run,
					   const std::function<void(QDialog&)>& look)
	{
		bool seen = false;
		QTimer::singleShot(0,
						   qApp,
						   [&]
						   {
							   const auto dialog = qobject_cast<QDialog*>(
								 QApplication::activeModalWidget());
							   if (!dialog)
								   return;
							   seen = true;
							   look(*dialog);
							   dialog->reject();
						   });
		run();
		QVERIFY(seen);
	}
	static void inspect(QWidget& widget, const QString& name)
	{
		QCoreApplication::processEvents();
		picture(widget, name);
		const auto left = english(widget);
		QVERIFY2(left.isEmpty(), qPrintable(name + "\n" + left.join('\n')));
		const auto tight = cut(widget);
		QVERIFY2(tight.isEmpty(), qPrintable(name + "\n" + tight.join('\n')));
	}
	static QAction* named(const Window& window, const QString& name)
	{
		for (const auto action : window.commands())
			if (action->property("command").toString() == name)
				return action;
		return nullptr;
	}
	static std::pair<int, QByteArray> tool(const QString& root,
										   const QStringList& arguments)
	{
		QProcess process;
		process.setProcessChannelMode(QProcess::MergedChannels);
		process.start(MARKETTA_PYTHON,
					  QStringList{ root + "/tools/translations.py" } +
						arguments);
		process.waitForFinished();
		return { process.exitCode(), process.readAll() };
	}
	static void put(const QString& path, const QByteArray& text)
	{
		QVERIFY(QDir().mkpath(QFileInfo(path).path()));
		QFile file(path);
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(text);
	}

  private slots:
	void initTestCase()
	{
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Translations");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
		QVERIFY(QSettings().fileName().startsWith(profile.path()));
	}
	void menuLetters()
	{
		// 文件(&F) is a menu name with a letter for the keyboard.
		translation::use("zh-CN");
		Window window(true);
		for (const auto action : window.commands())
		{
			const auto name = action->property("title").toString();
			QVERIFY2(!name.contains(QRegularExpression(R"(\([A-Z]\))")),
					 qPrintable(name));
		}
	}
	void cleanup()
	{
		translation::use("en");
		PreferenceStore::instance().set({}, false);
		QSettings().clear();
	}

	// The list has every text, and each language only keys and placeholders of
	// the list.
	void files()
	{
		if (QByteArrayView(MARKETTA_PYTHON).isEmpty())
			QSKIP("Python 3 checks the files.");
		const auto [code, output] = tool(MARKETTA_SOURCE, { "check" });
		QVERIFY2(code == 0, output);
	}
	void mistakes()
	{
		if (QByteArrayView(MARKETTA_PYTHON).isEmpty())
			QSKIP("Python 3 checks the files.");
		QTemporaryDir folder;
		const auto root = folder.path();
		QVERIFY(QDir().mkpath(root + "/tools"));
		QVERIFY(QFile::copy(MARKETTA_SOURCE "/tools/translations.py",
							root + "/tools/translations.py"));
		const QByteArray code =
		  "void f() { // tr(\"no\")\n"
		  "a(tr(\"One \\\"two\\\"\\n\" \"three %1\")); b(tr(\"Save\"), \"tr(x)\");\n"
		  "c(tr(\"Save\", \"game\")); d(tr(\"%n note(s)\", nullptr, 2)); }\n";
		put(root + "/src/a.cpp", code);
		// The forms for numbers are missing at first.
		QCOMPARE(tool(root, { "update" }).first, 1);
		const auto list = root + "/src/translations/en.txt";
		QFile file(list);
		QVERIFY(file.open(QIODevice::ReadWrite));
		auto text = file.readAll();
		QVERIFY2(text.contains("en: One \"two\"\\nthree %1\n"), text);
		QVERIFY(text.contains("en: Save\ncontext: game\n"));
		text.replace("one:\nother:", "one: %n note\nother: %n notes");
		file.resize(0);
		file.seek(0);
		file.write(text);
		file.close();
		auto result = tool(root, { "update" });
		QVERIFY2(result.first == 0, result.second);
		QCOMPARE(tool(root, { "check" }).first, 0);
		// A new text in the sources.
		put(root + "/src/b.cpp", "auto x = QT_TR_NOOP(\"New text\");\n");
		result = tool(root, { "check" });
		QCOMPARE(result.first, 1);
		QVERIFY2(result.second.contains("missing: 'New text'"), result.second);
		QCOMPARE(tool(root, { "update" }).first, 0);
		// A new language is a file with empty lines, which are no mistakes.
		QCOMPARE(tool(root, { "add", "pl" }).first, 0);
		result = tool(root, { "check" });
		QVERIFY2(result.first == 0 && result.second.contains("pl: 0 of 5"),
				 result.second);
		const auto wrong =
		  [&](const QByteArray& entry, const QByteArray& message)
		{
			put(root + "/src/translations/pl.txt", entry);
			const auto [status, output] = tool(root, { "check", "pl" });
			QVERIFY2(status == 1 && output.contains(message), output);
		};
		wrong("en: Gone\nto: X\n", "not in en.txt");
		wrong("en: Save\ncontext: menu\nto: X\n", "not in en.txt");
		wrong("en: Save\nto: X %1\n", "placeholders");
		wrong("en: Save\nto: &X\n", "marks a letter");
		wrong("en: Save\nto: X…\n", "only one of them");
		wrong("en: One \"two\"\\nthree %1\nto: %1\n", "line breaks");
		wrong("en: %n note(s)\none: %n\nother: %n\n", "not other");
		wrong("en: %n note(s)\none: %n\nfew: x\n", "placeholders");
		wrong("en: Save\nto: X\n\nen: Save\nto: Y\n", "twice");
		wrong("en: Save\nTo: X\n", "not a line");
		put(root + "/src/translations/pl.txt",
			"en: %n note(s)\none: Jedna\nfew: %n a\nmany: %n b\n\n"
			"en: Save\nto: Zapisz\n");
		result = tool(root, { "check", "pl" });
		QVERIFY2(result.first == 0, result.second);
		// Bringing it up to date keeps what is there.
		QCOMPARE(tool(root, { "add", "pl" }).first, 0);
		result = tool(root, { "check", "pl" });
		QVERIFY2(result.second.contains("pl: 2 of 5"), result.second);
	}

	void format()
	{
		translation::use("de",
						 "\xef\xbb\xbf# A comment: with a colon\r\n"
						 "en: Save\r\nto: Sichern\r\n\r\n"
						 "en: Left\ncontext: side\nto: Links: \"hier\"\n\n"
						 "en: a\\nb \\\\( %1\nto: c\\nd \\\\( %1 # kept\n\n"
						 "en: Empty\nto:\n");
		QCOMPARE(tr("Save"), "Sichern");
		QCOMPARE(tr("Left", "side"), "Links: \"hier\"");
		QCOMPARE(tr("a\nb \\( %1").arg("x"), "c\nd \\( x # kept");
		// What is missing stays English.
		for (const auto text : { "Left", "Empty", "Open" })
			QCOMPARE(tr(text), text);
		QCOMPARE(tr("%n word(s)", nullptr, 1), "1 word");
		QCOMPARE(tr("%n word(s)", nullptr, 3), "3 words");
		translation::use("en");
		QCOMPARE(tr("Save"), "Save");
	}
	void plurals()
	{
		const auto forms = [](const char* code, const QList<int>& numbers)
		{
			translation::use(code,
							 "en: %n x\none: one\nfew: few\nmany: many\n"
							 "other: other\n");
			QStringList result;
			for (const int n : numbers)
				result.append(tr("%n x", nullptr, n));
			return result.join(' ');
		};
		const QList<int> some{ 0, 1, 2, 5, 12, 21, 22, 112 };
		const QString one("other one other other other other other other");
		QCOMPARE(forms("de", some), one);
		QCOMPARE(forms("fr", some),
				 "one one other other other other other other");
		for (const auto code : { "ja", "ko", "tr", "zh-CN", "zh-TW" })
			QCOMPARE(forms(code, some), QStringList(8, "other").join(' '));
		QCOMPARE(forms("pl", some), "many one few many many many few many");
		QCOMPARE(forms("ru", some), "many one few many many one few many");
	}
	void systemLanguages()
	{
		// Only languages in the build are chosen.
		QStringList codes;
		for (const auto& language : translation::languages())
			codes.append(language.code);
		QVERIFY(codes.contains("en"));
		const auto expected = [&](const QString& code)
		{ return codes.contains(code) ? code : QStringLiteral("en"); };
		QCOMPARE(translation::best({}), "en");
		QCOMPARE(translation::best({ "fi-FI", "en-FI" }), "en");
		QCOMPARE(translation::best({ "de-AT" }), expected("de"));
		QCOMPARE(translation::best({ "pt_BR" }), expected("pt"));
		QCOMPARE(translation::best({ "zh-Hans-CN" }), expected("zh-CN"));
		QCOMPARE(translation::best({ "zh-Hant-HK" }), expected("zh-TW"));
		QCOMPARE(translation::best({ "zh-TW" }), expected("zh-TW"));
		QCOMPARE(translation::best({ "zh" }), expected("zh-CN"));
		// A damaged setting must not leave the window without texts.
		translation::use("../nothing");
		QCOMPARE(translation::current(), "en");
		QCOMPARE(tr("Save"), "Save");
	}
	void fileOfATranslator()
	{
		const auto path = profile.filePath("de.txt");
		put(path, "en: Save\nto: Sichern\n");
		translation::use(path);
		QCOMPARE(translation::current(), "de");
		QCOMPARE(tr("Save"), "Sichern");
		QCOMPARE(QLocale().toString(1.5), "1,5");
		translation::use("en");
		QCOMPARE(QLocale(), QLocale::system());
	}
	void choice()
	{
		PreferenceWindow panel({}, false);
		const auto box = panel.findChild<QComboBox*>("language");
		QVERIFY(box);
		QCOMPARE(box->itemText(0), "System language");
		QCOMPARE(box->count(), translation::languages().size() + 1);
		const int at = box->findData("en");
		QCOMPARE(box->itemText(at), "English");
		box->setCurrentIndex(at);
		QCOMPARE(preferences().language, "en");
		box->setCurrentIndex(0);
		QCOMPARE(preferences().language, "");
	}

	void commands()
	{
		QStringList before;
		QHash<QString, QString> keys;
		{
			Window window(true);
			for (const auto action : window.commands())
			{
				const auto name = action->property("command").toString();
				before.append(name);
				keys.insert(name, action->shortcut().toString());
				QCOMPARE(action->property("title").toString(), name);
			}
		}
		translation::use("de", pseudo());
		QSettings().setValue("shortcuts/File › Save", "Ctrl+Alt+Shift+F5");
		Window window;
		QStringList after, untouched;
		for (const auto action : window.commands())
		{
			const auto name = action->property("command").toString();
			after.append(name);
			if (name != "File › Save")
				QCOMPARE(action->shortcut().toString(), keys.value(name));
			const auto title = action->property("title").toString();
			for (const auto& part : title.split(" › "))
				if (!translated(part) && !neutral(part))
					untouched.append(title);
		}
		QCOMPARE(after, before);
		// Themes keep their names.
		untouched.removeIf([](const QString& name)
						   { return name.startsWith(u"⟦Themes"); });
		QVERIFY2(untouched.isEmpty(), qPrintable(untouched.join('\n')));
		auto save = named(window, "File › Save");
		QCOMPARE(save->shortcut(), QKeySequence("Ctrl+Alt+Shift+F5"));
		window.setShortcut(*save, { QKeySequence("Ctrl+Alt+Shift+F6") });
		QCOMPARE(QSettings().value("shortcuts/File › Save"),
				 "Ctrl+Alt+Shift+F6");
		// The new item of each section keeps the place macOS gives it.
		QCOMPARE(named(window, "File › Preferences")->menuRole(),
				 QAction::PreferencesRole);
		QCOMPARE(named(window, "File › Quit")->menuRole(), QAction::QuitRole);
		QCOMPARE(named(window, "File › Export › Export Options")->menuRole(),
				 QAction::NoRole);
	}
	void searches()
	{
		translation::use("de",
						 "en: &File\nto: &Datei\n\nen: Save\nto: Sichern\n\n"
						 "en: Reading speed\nto: Lesetempo\n\n"
						 "en: Heading %1\nto: Überschrift %1\n");
		Window window(true);
		window.show();
		window.showCommands();
		const auto picker = window.findChild<Picker*>();
		QVERIFY(picker);
		const auto query = picker->findChild<QLineEdit*>();
		const auto list = picker->findChild<QListWidget*>();
		for (const auto typed : { "datei sichern", "file › save", "sichern" })
		{
			query->setText(typed);
			QVERIFY(list->count() > 0);
			QCOMPARE(list->item(0)->text(), "Datei › Sichern");
		}
		picker->close();
		PreferenceWindow panel({}, false);
		const auto field = panel.findChild<QWidget*>("wordsPerMinute");
		for (const auto typed : { "lesetempo", "reading speed" })
		{
			panel.filter(typed);
			QVERIFY(field->parentWidget()->isVisibleTo(&panel));
			QVERIFY(!panel.findChild<QWidget*>("fontSize")
					   ->parentWidget()
					   ->isVisibleTo(&panel));
		}
		// The list after typing / as well.
		window.resize(900, 700);
		auto& e = window.editor();
		e.setFocus();
		for (const auto typed : { "/über", "/head" })
		{
			TextFile note;
			e.load(note, {});
			QTest::keyClicks(&e, QString(typed).first(1));
			e.insertPlainText(QString(typed).sliced(1, 3));
			QTest::keyClicks(&e, QString(typed).sliced(4));
			const auto choices = window.findChild<Suggestions*>();
			QVERIFY(choices);
			QCOMPARE(choices->choices().first().label, "Überschrift 1");
		}
	}
	void buttonsOfQt()
	{
		translation::use(
		  "de",
		  "en: Cancel\nto: Abbrechen\n\nen: Save\nto: Sichern\n\n"
		  "en: Discard\nto: Verwerfen\n\n"
		  "en: Don't Save\nto: Nicht sichern\n\n"
		  "en: Left\nto: Falsch\n\n"
		  "en: Left\ncontext: key\nto: Links\n");
		QDialogButtonBox box(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
		QCOMPARE(box.button(QDialogButtonBox::Save)->text().remove('&'),
				 "Sichern");
		QCOMPARE(box.button(QDialogButtonBox::Cancel)->text().remove('&'),
				 "Abbrechen");
		QMessageBox message(QMessageBox::Question,
							{},
							"?",
							QMessageBox::Discard | QMessageBox::Cancel);
		const auto text = message.button(QMessageBox::Discard)->text();
		QVERIFY2(text == "Verwerfen" || text == "Nicht sichern",
				 qPrintable(text));
		QCOMPARE(QCoreApplication::translate("QShortcut", "Left"), "Links");
		// Shortcuts are read and stored the same in every language.
		QCOMPARE(QKeySequence("Ctrl+Left"),
				 QKeySequence(Qt::ControlModifier | Qt::Key_Left));
		QCOMPARE(QKeySequence("Ctrl+Left").toString(), "Ctrl+Left");
	}
	void exportsStayEnglish()
	{
		const auto html = []
		{
			Window window(true);
			TextFile note;
			note.text = "[TOC]\n\n# A\n\n> [!NOTE]\n> b\n\nc[^1]\n\n[^1]: d\n";
			auto& e = window.editor();
			e.load(note, {});
			ExportJob job;
			job.options.contents = true;
			return e.html(true, job) + e.name();
		};
		const auto before = html();
		translation::use("de", pseudo());
		QCOMPARE(html(), before);
		QCOMPARE(encodings::find("Western (Windows-1252)")->id, "cp1252");
	}

	void windowFits_data() { languages(); }
	void windowFits()
	{
		useLanguage();
		QTemporaryDir folder;
		const auto path = folder.filePath("Notes/Name of a note.md");
		put(path, "# Heading\n\nSome text here\n");
		Window window(true);
		window.resize(1000, 700);
		window.show();
		window.openPath(path);
		window.newDocument();
		window.editor().insertPlainText("Words to count\n\n> [!TIP]\n> b\n");
		window.updateInfo();
		window.openFolder(folder.filePath("Notes"));
		window.showFind(true);
		for (const auto pane : { "Outline", "Files", "File Tree" })
		{
			named(window, QStringLiteral("View › ") + pane)->trigger();
			QCoreApplication::processEvents();
			// The sidebar as narrow as it can get.
			const auto title = window.findChild<QLabel*>("paneTitle");
			QVERIFY(translated(title->text()));
			QVERIFY2(title->width() >= title->sizeHint().width(),
					 qPrintable(title->text()));
			inspect(window, QStringLiteral("window-") + pane);
		}
		window.searchFiles();
		const auto search = window.findChild<SearchPane*>();
		search->begin("Words");
		QTRY_VERIFY(
		  window.findChild<QTreeWidget*>("searchResults")->topLevelItemCount() >
		  0);
		QTRY_VERIFY(!window.findChild<QLabel*>("searchStatus")
					   ->text()
					   .contains(u"Searching"));
		inspect(window, "window-search");
	}
	void englishKeepsItsSize()
	{
		PreferenceWindow panel({}, false);
		panel.show();
		const auto pages = panel.findChild<QListWidget*>("pages");
		for (int i = 0; i < pages->count(); ++i)
		{
			pages->setCurrentRow(i);
			QCoreApplication::processEvents();
			const auto tight = cut(panel);
			QVERIFY2(tight.isEmpty(), qPrintable(tight.join('\n')));
		}
		QCOMPARE(panel.width(), 840);
		Window window(true);
		window.resize(1000, 700);
		window.show();
		window.searchFiles();
		QCoreApplication::processEvents();
		const auto pane = window.findChild<SearchPane*>();
		const auto boxes = pane->findChildren<QCheckBox*>();
		QCOMPARE(boxes.size(), 3);
		QCOMPARE(boxes.at(0)->y(), boxes.at(2)->y());
	}
	void preferencesFit_data() { languages(); }
	void preferencesFit()
	{
		useLanguage();
		PreferenceWindow panel({}, false);
		Window window(true);
		panel.show();
		const auto pages = panel.findChild<QListWidget*>("pages");
		for (int i = 0; i < pages->count(); ++i)
		{
			pages->setCurrentRow(i);
			QVERIFY2(translated(pages->item(i)->text()),
					 qPrintable(pages->item(i)->text()));
			inspect(panel, QStringLiteral("preferences-%1").arg(i));
		}
		QStringList left;
		for (const auto box : panel.findChildren<QComboBox*>())
			if (!QStringList{ "language",
							  "fontFamily",
							  "codeFontFamily",
							  "theme",
							  "lightTheme",
							  "darkTheme",
							  "mermaidLight",
							  "mermaidDark",
							  "defaultEncoding" }
				   .contains(box->objectName()))
				for (int i = 0; i < box->count(); ++i)
					if (!translated(box->itemText(i)))
						left.append(box->objectName() + ": " +
									box->itemText(i));
		QVERIFY2(left.isEmpty(), qPrintable(left.join('\n')));
	}
	void dialogsFit_data() { languages(); }
	void dialogsFit()
	{
		useLanguage();
		ExportDialog dialog(nullptr, {}, {}, "Name of a note.md", {});
		dialog.show();
		const auto tabs = dialog.findChild<QTabWidget*>();
		for (int i = 0; i < tabs->count(); ++i)
		{
			tabs->setCurrentIndex(i);
			inspect(dialog, QStringLiteral("export-%1").arg(i));
		}
		Window window(true);
		window.show();
		during(
		  [&] { named(window, "Paragraph › Table › Insert Table")->trigger(); },
		  [](QDialog& open) { inspect(open, "table"); });
		during([&] { named(window, "Help › Keyboard Shortcuts")->trigger(); },
			   [](QDialog& open)
			   {
				   inspect(open, "shortcuts");
				   const auto grid = open.findChild<QTableWidget*>();
				   QVERIFY(translated(grid->item(0, 0)->text()));
				   QVERIFY(translated(grid->horizontalHeaderItem(0)->text()));
			   });
		for (const auto name : { "File › Auto Save Delay",
								 "View › Reading Speed",
								 "Format › Image › Image Folder",
								 "Format › Hyperlink",
								 "Help › Writing Guide" })
			during([&] { named(window, name)->trigger(); },
				   [&](QDialog& open)
				   {
					   // macOS shows no titles over messages.
					   QVERIFY(translated(open.windowTitle()) ||
							   qobject_cast<QMessageBox*>(&open));
					   inspect(open, QString(name).section("› ", -1));
				   });
		{
			auto& handler = MarkdownHandler::instance();
			const auto usual = handler;
			const auto restore = qScopeGuard(
			  [&]
			  {
				  handler = usual;
				  QSettings().remove("askedForMarkdown");
			  });
			handler = { [] { return true; }, [] { return false; }, {} };
			during([&] { window.offerMarkdown(); },
				   [](QDialog& open)
				   {
					   const auto box = qobject_cast<QMessageBox*>(&open);
					   QVERIFY(box && translated(box->text()) &&
							   translated(box->informativeText()));
					   inspect(open, "markdown");
				   });
		}
		window.editor().insertPlainText("x");
		during([&] { window.close(); },
			   [](QDialog& open) { inspect(open, "unsaved"); });
		window.editor().document()->setModified(false);
	}
	void popupsFit_data() { languages(); }
	void popupsFit()
	{
		useLanguage();
		QTemporaryDir folder;
		const auto path = folder.filePath("Notes/Name of a note.md");
		put(path, "# Heading\n\nSome text here\n");
		Window window(true);
		window.resize(1000, 700);
		window.show();
		window.openPath(path);
		window.openFolder(folder.filePath("Notes"));
		named(window, "View › File Tree")->trigger();
		QCoreApplication::processEvents();
		for (const auto name : { "View › Command Palette",
								 "File › Open Quickly",
								 "Format › Emoji",
								 "Help › About Marketta" })
		{
			const auto before = window.findChildren<QDialog*>();
			// About waits for an answer, except on macOS.
			bool seen = false;
			QTimer::singleShot(
			  100,
			  &window,
			  [&]
			  {
				  for (const auto dialog : window.findChildren<QDialog*>())
				  {
					  if (!dialog->isVisible() || before.contains(dialog))
						  continue;
					  seen = true;
					  inspect(*dialog, QString(name).section("› ", -1));
					  dialog->close();
					  return;
				  }
			  });
			named(window, name)->trigger();
			QTRY_VERIFY2(seen, name);
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		}
		// Menus of a right click, on a file, on its folder and in the text.
		const auto menuAt = [&](QWidget& target, QPoint at, const QString& name)
		{
			bool seen = false;
			QTimer::singleShot(
			  0,
			  qApp,
			  [&]
			  {
				  const auto menu =
					qobject_cast<QMenu*>(QApplication::activePopupWidget());
				  if (!menu)
					  return;
				  seen = true;
				  picture(*menu, name);
				  const auto left = english(*menu);
				  menu->close();
				  QVERIFY2(left.isEmpty(), qPrintable(left.join('\n')));
			  });
			QContextMenuEvent event(
			  QContextMenuEvent::Mouse, at, target.mapToGlobal(at));
			QCoreApplication::sendEvent(&target, &event);
			QVERIFY2(seen, qPrintable(name));
		};
		const auto tree = window.findChild<FolderTree*>();
		QVERIFY(tree);
		QTRY_VERIFY(tree->indexAt({ 60, 40 }).isValid());
		menuAt(*tree->viewport(), { 60, 40 }, "menu-file");
		menuAt(*tree->viewport(),
			   tree->visualItemRect(tree->topLevelItem(0)).center(),
			   "menu-folder");
		menuAt(*window.editor().viewport(), { 100, 100 }, "menu-text");
	}
	void menusFit_data() { languages(); }
	void menusFit()
	{
		useLanguage();
		Window window(true);
		window.resize(1000, 700);
		window.show();
		window.newDocument();
		const std::unique_ptr<QMenu> tab(window.tabMenu(0));
		QVERIFY2(english(*tab).isEmpty(), qPrintable(english(*tab).join('\n')));
		picture(*tab, "menu-tab");
		auto& e = window.editor();
		e.insertPlainText("Some words to format");
		e.setFocus();
		e.selectAll();
		// The button for colors has the same place in every language.
		translation::use("en");
		FormatBar usual(e);
		int place = -1;
		const auto usualButtons = usual.findChildren<QToolButton*>();
		for (int i = 0; i < usualButtons.size(); ++i)
			if (place < 0 && usualButtons.at(i)->toolTip().contains("Text Color"))
				place = i;
		QVERIFY(place >= 0);
		const auto colors = [place](FormatBar& bar)
		{
			bar.findChildren<QToolButton*>().at(place)->click();
			bar.adjustSize();
		};
		colors(usual);
		useLanguage();
		FormatBar bar(e);
		colors(bar);
		QVERIFY2(english(bar).isEmpty(), qPrintable(english(bar).join('\n')));
		// The bar has only pictures, so a language does not change its size.
		const auto wide = bar.sizeHint();
		picture(bar, "format-bar");
		QVERIFY(wide.height() > FormatBar(e).sizeHint().height());
		QCOMPARE(usual.sizeHint(), wide);
	}
};
QTEST_MAIN(TranslationTests)
#include "translation_tests.moc"
