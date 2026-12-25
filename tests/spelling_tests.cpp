#include "editor.h"
#include <QMenu>
#include <QtTest/QTest>

// Finds words that contain "zz".
class FakeChecker final : public SpellChecker
{
  public:
	QStringList texts, learned;
	Ranges check(const QString& text) override
	{
		texts.append(text);
		Ranges ranges;
		static const QRegularExpression word("\\w*zz\\w*");
		for (auto it = word.globalMatch(text); it.hasNext();)
		{
			const auto match = it.next();
			if (!learned.contains(match.captured()))
				ranges.append(
				  { int(match.capturedStart()), int(match.capturedLength()) });
		}
		return ranges;
	}
	QStringList suggestions(const QString&) override { return { "fixed" }; }
	void learn(const QString& word) override { learned.append(word); }
	void ignore(const QString& word) override { learned.append(word); }
};

class SpellingTests final : public QObject
{
	Q_OBJECT
	std::shared_ptr<FakeChecker> checker;

  private slots:
	void init()
	{
		checker = std::make_shared<FakeChecker>();
		Editor::setSpelling(checker);
	}
	void cleanup() { Editor::setSpelling(nullptr); }
	void onlyWords()
	{
		Editor e(nullptr);
		TextFile file;
		file.text = "x\nazz `bzz` [czz](dzz.md) $ezz$ https://fzz.com "
					"<b>gzz</b> **hzz**\n```\nizz\n```\n";
		e.load(file, {});
		const auto line = e.document()->findBlockByNumber(1);
		QStringList words;
		for (const auto& [start, length] : e.mistakes(line))
			words.append(line.text().sliced(start, length));
		QCOMPARE(words, QStringList({ "azz", "czz", "gzz", "hzz" }));
		QVERIFY(e.mistakes(e.document()->findBlockByNumber(3)).isEmpty());
		// The result is kept until the text changes.
		(void)e.mistakes(line);
		QCOMPARE(checker->texts.size(), 1);
		QCOMPARE(checker->texts.first().size(), line.text().size());
	}
	void whileTyping()
	{
		Editor e(nullptr);
		e.show();
		QTest::keyClicks(&e, "one bazz");
		const auto line = e.document()->firstBlock();
		QVERIFY(e.mistakes(line).isEmpty());
		QTest::keyClicks(&e, " ");
		QCOMPARE(e.mistakes(line).size(), 1);
		QVERIFY(!e.viewport()->grab().isNull());
	}
	void corrections()
	{
		Editor e(nullptr);
		e.setPlainText("a bazz c");
		QTextCursor place(e.document());
		place.setPosition(4);
		QMenu menu;
		menu.addAction("Copy");
		e.addCorrections(menu, place);
		QStringList names;
		for (const auto item : menu.actions())
			if (!item->isSeparator())
				names.append(item->text());
		QCOMPARE(names,
				 QStringList(
				   { "fixed", "Learn Spelling", "Ignore Spelling", "Copy" }));
		menu.actions().first()->trigger();
		QCOMPARE(e.source(), "a fixed c");
		e.undo();
		QCOMPARE(e.source(), "a bazz c");
		for (const auto item : menu.actions())
			if (item->text() == "Learn Spelling")
				item->trigger();
		QVERIFY(e.mistakes(e.document()->firstBlock()).isEmpty());
		e.setReadOnly(true);
		checker->learned.clear();
		Editor::setSpelling(checker);
		QMenu locked;
		locked.addAction("Copy");
		e.addCorrections(locked, place);
		QVERIFY(locked.actions().first()->text() != "fixed");
	}
	void textIsUntouched()
	{
		Editor e(nullptr);
		TextFile file;
		file.text = "a bazz c\nmore zz\n";
		e.load(file, {});
		e.resize(500, 300);
		e.show();
		QVERIFY(!e.viewport()->grab().isNull());
		QVERIFY(checker->texts.size() >= 1);
		QCOMPARE(e.source(), file.text);
		QVERIFY(!e.document()->isModified());
		QVERIFY(!e.document()->isUndoAvailable());
	}
};
QTEST_MAIN(SpellingTests)
#include "spelling_tests.moc"
