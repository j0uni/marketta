#include "recovery.h"
#include "window.h"
#include <QAbstractButton>
#include <QDirIterator>
#include <QJsonArray>
#include <QMessageBox>
#include <QProcess>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QtTest/QTest>
#include <cstdio>
#include <memory>
#include <thread>

// Nothing the user typed may get lost, and nothing else may change.
class SafetyTests final : public QObject
{
	Q_OBJECT
	static QByteArray read(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
	}
	static void answer(QObject* context, QMessageBox::StandardButton button)
	{
		QTimer::singleShot(0,
						   context,
						   [button]
						   {
							   if (auto box = qobject_cast<QMessageBox*>(
									 QApplication::activeModalWidget()))
								   box->button(button)->click();
						   });
	}
	static QWidget& notice(Window& window)
	{
		return *window.findChild<QWidget*>("notice");
	}
	static QStringList draftsIn(const QString& root)
	{
		QStringList found;
		QDirIterator it(
		  root, { "*.draft" }, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext())
			found.append(it.next());
		return found;
	}

  private slots:
	void roundTrip_data()
	{
		QTest::addColumn<QByteArray>("bytes");
		const QByteArray sample =
		  "Title\n===\n\n* one\n+ two\n-   three\n1) four\n7. five\n\n"
		  "A hard\nwrapped   paragraph with trailing spaces  \nand a tab\there"
		  "\\\n\n\n\n| a |b|\n|-|:-:|\n|1|  2 |\n\n~~~\ncode\n~~~\n   ***\n"
		  "[x]: <y>  'z'\n&amp; &nbsp; \xc2\xa0nbsp\n";
		QTest::newRow("sample") << sample;
		QTest::newRow("no final newline") << sample.chopped(1);
		QTest::newRow("two final newlines") << sample + "\n";
		QTest::newRow("bom") << "\xef\xbb\xbf" + sample;
		QTest::newRow("empty") << QByteArray();
		QTest::newRow("only newline") << QByteArray("\n");
		auto windows = sample;
		windows.replace("\n", "\r\n");
		QTest::newRow("crlf") << windows;
		QTest::newRow("bom and crlf") << "\xef\xbb\xbf" + windows;
		QTest::newRow("one lf in crlf") << windows + "a\nb\r\nc";
		QTest::newRow("one crlf in lf") << sample + "a\r\nb\nc";
		QTest::newRow("old mac") << QByteArray("a\rb\rc");
		QTest::newRow("cr at end") << QByteArray("a\nb\r");
		QTest::newRow("cr before crlf") << QByteArray("a\r\r\nb\r\n");
		QTest::newRow("unicode separators")
		  << QByteArray("a\xe2\x80\xa8 b\xe2\x80\xa9 c\n d\n");
		QTest::newRow("latin-1") << QByteArray("Hyv\xe4\xe4 p\xe4iv\xe4\xe4\n");
		QTest::newRow("windows-1252")
		  << QByteArray("\x80 \x93quoted\x94 \x81\x8d\x9f\r\n");
		QByteArray all;
		for (int i = 160; i < 256; ++i)
			all += char(i);
		QTest::newRow("all western") << all;
		QTest::newRow("utf-16 le")
		  << QByteArray::fromHex("fffe4100e4000a003dd889de");
		QTest::newRow("utf-16 be") << QByteArray::fromHex("feff004100e4000a");
		QTest::newRow("astral") << QByteArray("\xf0\x9f\x8e\x89 e\xcc\x81\n");
		QTest::newRow("control") << QByteArray("a\x1b[0m\x0c b\x7f\n");
		QTest::newRow("object character") << QByteArray("a \xef\xbf\xbc c\n");
	}
	void roundTrip()
	{
		QFETCH(QByteArray, bytes);
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, bytes));
		Window window(true);
		window.show();
		window.openPath(path);
		auto& e = window.editor();
		QCOMPARE(e.path, QFileInfo(path).canonicalFilePath());
		QVERIFY(!e.document()->isModified());
		// Every way to look at a note, without typing.
		window.setSource(true);
		window.setSource(false);
		window.setTheme(1);
		(void)e.html(true);
		e.jump(int(e.source().size()));
		QCOMPARE(e.file().encoded(), bytes);
		e.document()->setModified(true);
		window.save();
		QCOMPARE(read(path), bytes);
		// One typed character changes one character in the file.
		e.jump(0);
		e.insertPlainText("x");
		window.save();
		const bool little = bytes.startsWith("\xff\xfe");
		const bool big = bytes.startsWith("\xfe\xff");
		const bool marked = bytes.startsWith("\xef\xbb\xbf");
		auto expected = bytes;
		expected.insert(marked			? 3
						: little || big ? 2
										: 0,
						little ? QByteArray("x\0", 2)
						: big  ? QByteArray("\0x", 2)
							   : QByteArray("x"));
		QCOMPARE(read(path), expected);
		e.undo();
		window.save();
		QCOMPARE(read(path), bytes);
	}
	void mixedEndingsFollowTheirLines()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, "a\nb\r\nc\nd\n"));
		Window window(true);
		window.openPath(path);
		auto& e = window.editor();
		e.jump(0);
		e.insertPlainText("new\n");
		e.jump(int(e.source().size()));
		e.insertPlainText("end");
		window.save();
		QCOMPARE(read(path), "new\na\nb\r\nc\nd\nend\n");
	}
	void encodings()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("note.txt");
		QVERIFY(!writeBytes(path, "\xe4"));
		Window window(true);
		window.openPath(path);
		auto& e = window.editor();
		QCOMPARE(e.source(), "ä");
		e.jump(0);
		e.insertPlainText("ö€");
		window.save();
		QCOMPARE(read(path), "\xf6\x80\xe4");
		e.insertPlainText("日");
		answer(&window, QMessageBox::Cancel);
		window.save();
		QCOMPARE(read(path), "\xf6\x80\xe4");
		QVERIFY(e.document()->isModified());
		answer(&window, QMessageBox::Save);
		window.save();
		QCOMPARE(read(path), "ö€日ä");
		// The text engine cannot hold this character, so do not open the file.
		QVERIFY(!writeBytes(path, "a\xef\xb7\x90"));
		QVERIFY(std::holds_alternative<Failure>(readNote(path)));
		QVERIFY(!writeBytes(path, QByteArray("PNG\x01\xff\x02", 6)));
		QVERIFY(std::holds_alternative<Failure>(readNote(path)));
	}
	void replaceSource()
	{
		Editor e(nullptr);
		TextFile file;
		file.text = "one 🎉\ntwo\nthree";
		e.load(file, {});
		e.jump(int(file.text.size()));
		e.replaceSource("one 🎊\ntwo\nthree");
		QCOMPARE(e.source(), "one 🎊\ntwo\nthree");
		QCOMPARE(e.textCursor().position(), int(file.text.size()));
		e.replaceSource("");
		e.replaceSource("a\nb");
		e.replaceSource("a\na\nb");
		QCOMPARE(e.source(), "a\na\nb");
		while (e.document()->isUndoAvailable())
			e.undo();
		QCOMPARE(e.source(), file.text);
	}
	void briefReader()
	{
		// On Windows, a file that something reads cannot be replaced.
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, "old"));
		QSemaphore open;
		std::thread reader(
		  [&]
		  {
			  QFile file(path);
			  const bool opened = file.open(QIODevice::ReadOnly);
			  open.release();
			  if (opened)
				  QThread::msleep(150);
		  });
		open.acquire();
		const auto failure = writeBytes(path, "new");
		reader.join();
		QVERIFY2(!failure, failure ? qPrintable(failure->reason) : "");
		QCOMPARE(read(path), "new");
	}
	void recoveryCopy()
	{
		QTemporaryDir dir;
		const auto root = dir.filePath("data/recovery");
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, "saved\r\nold\n"));
		{
			Window window(true);
			window.startRecovery(root);
			window.newDocument();
			window.editor().insertPlainText("secret");
			QTRY_COMPARE_WITH_TIMEOUT(draftsIn(root).size(), 1, 5000);
			const QFileInfo copy(draftsIn(root).first());
#ifndef Q_OS_WIN
			// Windows has access lists, which a folder of the user's own sets.
			constexpr auto others = QFile::ReadGroup | QFile::WriteGroup |
									QFile::ExeGroup | QFile::ReadOther |
									QFile::WriteOther | QFile::ExeOther;
			QCOMPARE(copy.permissions() & others, QFile::Permissions{});
			QCOMPARE(QFileInfo(copy.absolutePath()).permissions() & others,
					 QFile::Permissions{});
#endif
			// A live session is not offered to another one.
			QVERIFY(Recovery(root).abandoned().isEmpty());
			window.editor().undo();
			QTRY_VERIFY_WITH_TIMEOUT(draftsIn(root).isEmpty(), 5000);
			window.openPath(path);
			window.editor().insertPlainText("new ");
			window.rescueNow();
			QTRY_COMPARE(draftsIn(root).size(), 1);
			window.save();
			QTRY_VERIFY(draftsIn(root).isEmpty());
			window.editor().insertPlainText("discarded ");
			window.rescueNow();
			QTRY_COMPARE(draftsIn(root).size(), 1);
			answer(&window, QMessageBox::Discard);
			QVERIFY(window.close());
		}
		QVERIFY(draftsIn(root).isEmpty());
		QVERIFY(QDir(root).isEmpty());
	}
	void recoverAfterCrash()
	{
		QTemporaryDir dir;
		const auto base = QFileInfo(dir.path()).canonicalFilePath();
		const auto root = base + "/recovery";
		const auto path = base + "/note.md";
		const auto changed = base + "/changed.md";
		QVERIFY(!writeBytes(path, "one\r\ntwo\nthree\r\n"));
		QVERIFY(!writeBytes(changed, "one"));
		QVERIFY(QDir().mkpath(base + "/left"));
		{
			Window window(true);
			window.startRecovery(root);
			window.newDocument();
			window.editor().insertPlainText("untitled text\nä🎉");
			window.openPath(path);
			window.editor().jump(0);
			window.editor().insertPlainText("> ");
			window.openPath(changed);
			window.editor().jump(0);
			window.editor().insertPlainText("mine ");
			window.rescueNow();
			QTRY_COMPARE_WITH_TIMEOUT(draftsIn(root).size(), 3, 5000);
			// Keep what a killed process would leave behind.
			for (const auto& file : draftsIn(root))
				QVERIFY(QFile::copy(
				  file, base + "/left/" + QFileInfo(file).fileName()));
			for (auto page : window.findChildren<Editor*>())
				page->document()->setModified(false);
		}
		QVERIFY(QDir().rename(base + "/left", root + "/left"));
		QVERIFY(!writeBytes(changed, "theirs"));
		Window window(true);
		window.startRecovery(root);
		const auto drafts = Recovery(root).abandoned();
		QCOMPARE(drafts.size(), 3);
		QTimer::singleShot(0,
						   &window,
						   []
						   {
							   if (const auto box = qobject_cast<QMessageBox*>(
									 QApplication::activeModalWidget()))
								   for (const auto button : box->buttons())
									   if (button->text() == "Recover")
										   button->click();
						   });
		window.offerDrafts();
		QVERIFY(!QFileInfo::exists(root + "/left"));
		QStringList texts;
		for (auto page : window.findChildren<Editor*>())
			texts.append(page->source());
		QVERIFY(texts.contains("untitled text\nä🎉"));
		QVERIFY(texts.contains("mine one"));
		window.openPath(path);
		auto& e = window.editor();
		QVERIFY(e.document()->isModified());
		QVERIFY(notice(window).isHidden());
		window.save();
		QCOMPARE(read(path), "> one\r\ntwo\nthree\r\n");
		e.undo();
		QCOMPARE(e.source(), "one\ntwo\nthree\n");
		window.openPath(changed);
		QVERIFY(!notice(window).isHidden());
		answer(&window, QMessageBox::Cancel);
		window.save();
		QCOMPARE(read(changed), "theirs");
		for (auto page : window.findChildren<Editor*>())
			page->document()->setModified(false);
	}
	void killedProcess()
	{
		QTemporaryDir dir;
		const auto root = dir.filePath("recovery");
		QProcess child;
		child.start(QCoreApplication::applicationFilePath(),
					{ "--hold-draft", root });
		QVERIFY(child.waitForReadyRead(10000));
		QVERIFY(Recovery(root).abandoned().isEmpty());
		child.kill();
		QVERIFY(child.waitForFinished());
		const auto drafts = Recovery(root).abandoned();
		QCOMPARE(drafts.size(), 1);
		QCOMPARE(drafts.first().file.text, "survivor");
	}
	void damagedDrafts()
	{
		QTemporaryDir dir;
		QVERIFY(QDir(dir.path()).mkdir("old"));
		const QList<QByteArray> contents{
			"",
			"{\"version\":1",
			"[]\ntext",
			"{\"version\":1,\"encoding\":99,\"endings\":[[1,77],3]}\nok"
		};
		for (int i = 0; i < contents.size(); ++i)
			QVERIFY(
			  !writeBytes(dir.filePath("old/" + QString::number(i) + ".draft"),
						  contents.at(i)));
		const auto drafts = Recovery(dir.path()).abandoned();
		QCOMPARE(drafts.size(), 1);
		QCOMPARE(drafts.first().file.text, "ok");
	}
	void changedOnDisk()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, "one\ntwo\n"));
		Window window(true);
		window.show();
		window.openPath(path);
		auto& e = window.editor();
		e.jump(4);
		QVERIFY(!writeBytes(path, "zero\none\ntwo\n"));
		QTRY_COMPARE_WITH_TIMEOUT(e.source(), "zero\none\ntwo\n", 5000);
		QCOMPARE(e.textCursor().position(), 9);
		QVERIFY(!e.document()->isModified());
		QVERIFY(notice(window).isHidden());
		// With changes on both sides, nothing is replaced without a choice.
		e.insertPlainText("my ");
		QVERIFY(!writeBytes(path, "theirs\n"));
		QTRY_VERIFY_WITH_TIMEOUT(!notice(window).isHidden(), 5000);
		QCOMPARE(e.source(), "zero\none\nmy two\n");
		answer(&window, QMessageBox::Cancel);
		window.save();
		QCOMPARE(read(path), "theirs\n");
		const auto buttons = notice(window).findChildren<QPushButton*>();
		QCOMPARE(buttons.size(), 2);
		buttons.at(0)->click();
		QCOMPARE(e.source(), "theirs\n");
		QVERIFY(notice(window).isHidden());
		e.undo();
		QCOMPARE(e.source(), "zero\none\nmy two\n");
		QVERIFY(!writeBytes(path, "again\n"));
		QTRY_VERIFY_WITH_TIMEOUT(!notice(window).isHidden(), 5000);
		buttons.at(1)->click();
		window.save();
		QCOMPARE(read(path), "zero\none\nmy two\n");
		// A deleted file leaves the text in the editor, marked as unsaved.
		QVERIFY(QFile::remove(path));
		QTRY_VERIFY_WITH_TIMEOUT(!notice(window).isHidden(), 5000);
		QVERIFY(e.document()->isModified());
		answer(&window, QMessageBox::Save);
		window.save();
		QCOMPARE(read(path), "zero\none\nmy two\n");
		QVERIFY(notice(window).isHidden());
	}
	void sessionState()
	{
		QTemporaryDir dir;
		const auto one = dir.filePath("one.md");
		const auto two = dir.filePath("two.md");
		QVERIFY(!writeBytes(one, "first"));
		QVERIFY(!writeBytes(two, "second"));
		QJsonObject state;
		{
			Window window(true);
			window.show();
			window.openPath(one);
			window.openPath(two);
			window.setSource(true);
			window.newDocument();
			window.openPath(one);
			window.editor().jump(3);
			auto& child = window.newWindow();
			child.openPath(two);
			child.editor().jump(2);
			state = window.session();
			QVERIFY(window.close());
		}
		QCOMPARE(state.value("tabs").toArray().size(), 2);
		{
			Window window(true);
			window.restoreSession(state);
			QCOMPARE(window.editor().source(), "first");
			QCOMPARE(window.editor().textCursor().position(), 3);
			const auto children = window.findChildren<Window*>();
			QCOMPARE(children.size(), 1);
			QCOMPARE(children.first()->editor().source(), "second");
			QCOMPARE(children.first()->editor().textCursor().position(), 2);
			window.openPath(two);
			QVERIFY(window.editor().raw);
		}
		QVERIFY(QFile::remove(one));
		Window missing(true);
		missing.restoreSession(state);
		QCOMPARE(missing.editor().source(), "second");
	}
};
int main(int argc, char** argv)
{
	QApplication app(argc, argv);
	if (argc == 3 && QByteArrayView(argv[1]) == "--hold-draft")
	{
		Recovery recovery(QString::fromLocal8Bit(argv[2]));
		Draft draft;
		draft.id = "held";
		draft.file.text = "survivor";
		recovery.save(draft);
		recovery.wait();
		std::puts("ready");
		std::fflush(stdout);
		return QApplication::exec();
	}
	SafetyTests tests;
	return QTest::qExec(&tests, argc, argv);
}
#include "safety_tests.moc"
