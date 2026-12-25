#include "code.h"
#include "preferences.h"
#include "themes.h"
#include "window.h"
#include <QApplication>
#include <QBuffer>
#include <QSettings>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <memory>

class ThemeTests final : public QObject
{
	Q_OBJECT
	QTemporaryDir profile;

	static QAction* command(const Window& window, const QString& name)
	{
		for (const auto action : window.commands())
			if (action->property("command").toString() == name)
				return action;
		return nullptr;
	}
	static void prefer(const std::function<void(Preferences&)>& change)
	{
		auto next = preferences();
		change(next);
		PreferenceStore::instance().set(next, false);
	}
	static void systemTurns(Qt::ColorScheme scheme)
	{
		emit QGuiApplication::styleHints() -> colorSchemeChanged(scheme);
	}

  private slots:
	void initTestCase()
	{
		QVERIFY(profile.isValid());
		QCoreApplication::setOrganizationName("MarkettaTests");
		QCoreApplication::setApplicationName("Themes");
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, profile.path());
		QVERIFY(QSettings().fileName().startsWith(profile.path()));
	}
	void init()
	{
		QSettings().clear();
		PreferenceStore::instance().set({}, false);
	}
	void names()
	{
		// Settings store the index, so the first themes must stay in place.
		QStringList all;
		for (const auto& theme : themes())
			all.append(theme.name);
		QCOMPARE(
		  all.first(6),
		  QStringList(
			{ "Paper", "Night", "Newsprint", "Grove", "Slate", "Type" }));
		QCOMPARE(all.size(), 39);
		QCOMPARE(QSet<QString>(all.cbegin(), all.cend()).size(), 39);
		int dark = 0;
		for (const auto& theme : themes())
			dark += isDark(theme);
		QCOMPARE(dark, 24);
		QCOMPARE(themeNamed("Nord"), int(all.indexOf("Nord")));
		QCOMPARE(themeNamed("nothing"), -1);
	}
	void contrasts()
	{
		QCOMPARE(qRound(contrast(Qt::white, Qt::black)), 21);
		QCOMPARE(contrast(Qt::red, Qt::red), 1.0);
		QCOMPARE(legible(Qt::black, { Qt::white }, 4.5), QColor(Qt::black));
		QVERIFY(contrast(legible(0xeeeeee, { Qt::white }, 4.5), Qt::white) >=
				4.5);
	}
	void legibility_data()
	{
		QTest::addColumn<int>("index");
		for (int i = 0; i < themes().size(); ++i)
			QTest::newRow(qPrintable(themes().at(i).name)) << i;
	}
	void legibility()
	{
		QFETCH(int, index);
		const auto& t = themes().at(index);
		const bool added = index >= 6;
		for (const auto& back : { t.paper, t.stripe, t.sidebar, t.selected })
			QVERIFY2(contrast(t.ink, back) >= 4.5,
					 qPrintable(back.name() + ' ' +
								QString::number(contrast(t.ink, back))));
		QVERIFY(contrast(t.muted, t.paper) >= 4.5);
		QVERIFY(contrast(t.link, t.paper) >= (added ? 4.5 : 3.5));
		for (int kind = 0; kind <= int(code::Kind::Removed); ++kind)
		{
			const auto color = code::color(code::Kind(kind), t);
			const double least = kind == 0 || added ? 4.5 : 3.5;
			QVERIFY2(contrast(color, t.stripe) >= least,
					 qPrintable(QString::number(kind) + ' ' + color.name() +
								' ' +
								QString::number(contrast(color, t.stripe))));
		}
		// The selection must stand out from the paper.
		QVERIFY2(contrast(t.selected, t.paper) >= 1.15,
				 qPrintable(QString::number(contrast(t.selected, t.paper))));
	}
	void storedChoice()
	{
		QSettings().setValue("theme", 2);
		Window window;
		QCOMPARE(window.editor().colors.name, "Newsprint");
		QVERIFY(!preferences().followSystemTheme);
		// Changes of the system leave it alone.
		systemTurns(Qt::ColorScheme::Dark);
		QCOMPARE(window.editor().colors.name, "Newsprint");
		QSettings().setValue("theme", 999);
		QCOMPARE(Window().editor().colors.name, themes().last().name);
	}
	void firstStart()
	{
		Window window;
		QVERIFY(preferences().followSystemTheme);
		systemTurns(Qt::ColorScheme::Dark);
		QCOMPARE(window.editor().colors.name, "Night");
		systemTurns(Qt::ColorScheme::Light);
		QCOMPARE(window.editor().colors.name, "Paper");
		const auto follow = command(window, "Themes › Follow System Theme");
		QVERIFY(follow && follow->isChecked());
		follow->trigger();
		QVERIFY(!preferences().followSystemTheme);
		// The choice to stay fixed holds at the next start.
		PreferenceStore::instance().load();
		Window next;
		QVERIFY(!preferences().followSystemTheme);
	}
	void following()
	{
		Window window(true);
		auto& other = window.newWindow();
		prefer(
		  [](Preferences& p)
		  {
			  p.followSystemTheme = true;
			  p.lightTheme = "Nord";
			  p.darkTheme = "Dracula";
		  });
		QCOMPARE(window.editor().colors.name, "Nord");
		systemTurns(Qt::ColorScheme::Dark);
		QCOMPARE(window.editor().colors.name, "Dracula");
		QCOMPARE(other.editor().colors.name, "Dracula");
		QVERIFY(command(window, "Themes › Dark › Dracula")->isChecked());
		prefer([](Preferences& p) { p.lightTheme = "No such theme"; });
		systemTurns(Qt::ColorScheme::Light);
		QCOMPARE(window.editor().colors.name, "Paper");
		// A light theme fits the system and becomes its light theme.
		const auto light = command(window, "Themes › Light › Grove");
		QVERIFY(light);
		light->trigger();
		QVERIFY(preferences().followSystemTheme);
		QCOMPARE(preferences().lightTheme, "Grove");
		QCOMPARE(other.editor().colors.name, "Grove");
		// A dark one is a choice against the system.
		command(window, "Themes › Dark › Nord")->trigger();
		QVERIFY(!preferences().followSystemTheme);
		QCOMPARE(window.editor().colors.name, "Nord");
		QCOMPARE(preferences().darkTheme, "Dracula");
	}
	void movedShortcuts()
	{
		QSettings settings;
		settings.setValue("theme", 0);
		settings.setValue("shortcuts/Themes › Night", "Ctrl+Meta+N");
		settings.sync();
		Window window;
		QCOMPARE(command(window, "Themes › Dark › Night")->shortcut(),
				 QKeySequence("Ctrl+Meta+N"));
		QVERIFY(!QSettings().contains("shortcuts/Themes › Night"));
	}
#ifdef Q_OS_MACOS
	void mermaidNames()
	{
		// Every name draws, and each one looks different from the first.
		Mermaid renderer;
		const QString chart =
		  "flowchart LR\n  A[Plan] --> B{Ready?}\n  B -->|Yes| C[Go]";
		QByteArray usual;
		for (const auto& theme : Mermaid::themes())
		{
			renderer.request({ chart }, theme);
			QTRY_VERIFY_WITH_TIMEOUT(!renderer.pending(), 10000);
			const auto result = renderer.lookup(chart, theme);
			QVERIFY(result);
			QVERIFY2(!result->image.isNull(),
					 qPrintable(theme + ": " + result->error));
			QCOMPARE(result->theme, theme);
			if (usual.isEmpty())
				usual = result->png;
			else
				QVERIFY2(result->png != usual, qPrintable(theme));
		}
		renderer.request({ chart }, "no such theme");
		QTRY_VERIFY_WITH_TIMEOUT(!renderer.pending(), 10000);
		QVERIFY(renderer.lookup(chart)->image.isNull());
	}
	void mermaidFollowsTheme()
	{
		Editor e(nullptr);
		e.resize(700, 600);
		e.apply(themes().at(0), 1);
		const QString note = "text\n\n```mermaid\nflowchart LR\nA-->B\n```";
		TextFile file;
		file.text = note;
		e.load(file, {});
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 10000);
		const auto light = e.html(false);
		QVERIFY(light.contains("data:image/png"));
		e.apply(themes().at(1), 1);
		QVERIFY(e.diagramsPending());
		// The old picture stays until the new one is ready.
		QVERIFY(e.diagramHeight(e.document()->findBlockByNumber(2)) > 0);
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 10000);
		QVERIFY(e.html(false) != light);
		// Paper gets the light picture.
		e.requestExportDiagrams();
		QVERIFY(e.diagramsPending());
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 10000);
		QCOMPARE(e.html(false), light);
		e.requestExportDiagrams();
		QVERIFY(!e.diagramsPending());
		// An unknown name changes nothing, a known one draws again.
		prefer([](Preferences& p) { p.mermaidDark = "unknown"; });
		QVERIFY(!e.diagramsPending());
		prefer([](Preferences& p) { p.mermaidDark = "neo-dark"; });
		QVERIFY(e.diagramsPending());
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 10000);
		QCOMPARE(e.toPlainText(), note);
		QVERIFY(!e.document()->isModified());
	}
#endif
};
int main(int argc, char** argv)
{
#ifdef Q_OS_MACOS
	if (argc == 2 && QByteArrayView(argv[1]) == "--render-mermaid")
		return renderMermaid();
#endif
	QApplication app(argc, argv);
	ThemeTests tests;
	return QTest::qExec(&tests, argc, argv);
}
#include "theme_tests.moc"
