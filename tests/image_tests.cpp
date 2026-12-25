#include "recovery.h"
#include "window.h"
#include <QBuffer>
#include <QClipboard>
#include <QMimeData>
#include <QTemporaryDir>
#include <QtTest/QTest>

class ImageTests final : public QObject
{
	Q_OBJECT
	static QByteArray png(QColor color, int width = 4)
	{
		QImage image(width, 3, QImage::Format_RGB32);
		image.fill(color);
		QByteArray bytes;
		QBuffer buffer(&bytes);
		return buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG")
				 ? bytes
				 : QByteArray{};
	}
	static void copy(const QByteArray& bytes)
	{
		auto mime = new QMimeData;
		mime->setData("image/png", bytes);
		mime->setImageData(QImage::fromData(bytes));
		QApplication::clipboard()->setMimeData(mime);
	}
	static QString token(const Editor& page)
	{
		static const QRegularExpression link(R"(!\[Image\]\(([^)]+)\))");
		return link.match(page.source()).captured(1);
	}

  private slots:
	void cleanup() { Editor::images = {}; }
	void folders()
	{
		QCOMPARE(md::imageFolder("assets", {}).value(), "assets");
		QCOMPARE(md::imageFolder("${filename}/img", "/x/My note.md").value(),
				 "My note/img");
		QCOMPARE(md::imageFolder("", "/x/a.md").value(), ".");
		for (const auto& bad :
			 { "/tmp", "../assets", "a/../../b", "..", "~/x", "C:\\x", "a\\b" })
			QVERIFY(!md::imageFolder(bad, "/x/a.md"));
	}
	void pasteIntoSavedNote()
	{
		QTemporaryDir dir;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, "Text"));
		Window window(true);
		window.openPath(path);
		auto& e = window.editor();
		e.jump(4);
		copy(png(Qt::red));
		e.pasteRich();
		const auto first = token(e);
		QVERIFY(first.startsWith("assets/image-"));
		QFile stored(dir.filePath(first));
		QVERIFY(stored.open(QIODevice::ReadOnly));
		QCOMPARE(stored.readAll(), png(Qt::red));
		QVERIFY(!e.picture(first).isNull());
		// The same second again: another image gets another name, and the same
		// image keeps the one it has.
		const QDir assets(dir.filePath("assets"));
		for (int i = 0; i < 3; ++i)
		{
			copy(png(i ? Qt::blue : Qt::green));
			e.pasteRich();
		}
		QVERIFY(assets.entryList(QDir::Files).size() >= 3);
		QVERIFY(stored.seek(0));
		QCOMPARE(stored.readAll(), png(Qt::red));
		e.document()->setModified(false);
	}
	void untitledNote()
	{
		QTemporaryDir dir;
		const auto root = dir.filePath("recovery");
		Editor e(nullptr);
		e.insertPlainText("Untitled\n");
		copy(png(Qt::red));
		e.pasteRich();
		const auto name = token(e);
		QCOMPARE(e.pending.size(), 1);
		QVERIFY(!e.picture(name).isNull());
		QVERIFY(e.html(false).contains("data:image/png;base64,"));
		// A file with this name must survive, and the link must follow.
		QVERIFY(QDir(dir.path()).mkdir("assets"));
		QVERIFY(!writeBytes(dir.filePath(name), "other"));
		QVERIFY(e.storePending(dir.filePath("note.md")));
		QVERIFY(e.pending.isEmpty());
		QVERIFY(token(e) != name);
		QFile stored(dir.filePath(token(e)));
		QVERIFY(stored.open(QIODevice::ReadOnly));
		QCOMPARE(stored.readAll(), png(Qt::red));
		QCOMPARE(QFileInfo(dir.filePath(name)).size(), 5);
	}
	void recovery()
	{
		QTemporaryDir dir;
		Draft draft;
		draft.id = "a";
		draft.name = "Untitled";
		draft.file.text = "![Image](assets/x%20y.png)";
		draft.images = { { "assets/x y.png", png(Qt::red) } };
		Window window(true);
		window.newDocument();
		window.restoreDrafts({ draft });
		QVERIFY(!window.editor().picture("assets/x%20y.png").isNull());
		window.editor().document()->setModified(false);
	}
	void dropFiles()
	{
		QTemporaryDir dir;
		QVERIFY(QDir(dir.path()).mkpath("notes"));
		const auto path = dir.filePath("notes/note.md");
		const auto picture = dir.filePath("My photo.png");
		QVERIFY(!writeBytes(path, ""));
		QVERIFY(!writeBytes(picture, png(Qt::red)));
		Window window(true);
		window.openPath(path);
		auto& e = window.editor();
		QMimeData mime;
		mime.setUrls({ QUrl::fromLocalFile(picture) });
		mime.setImageData(QImage(2, 2, QImage::Format_RGB32));
		const auto paste = [&]
		{
			auto content = new QMimeData;
			content->setUrls(mime.urls());
			content->setImageData(mime.imageData());
			QApplication::clipboard()->setMimeData(content);
			e.pasteRich();
		};
		paste();
		QVERIFY(e.source().contains("My%20photo.png)"));
		QVERIFY(!QFileInfo::exists(dir.filePath("notes/assets")));
		e.undo();
		Editor::images.copy = true;
		paste();
		QCOMPARE(e.source(), "![My photo](assets/My%20photo.png)\n");
		QVERIFY(!e.picture("assets/My%20photo.png").isNull());
		QVERIFY(QFileInfo::exists(picture));
		paste();
		QCOMPARE(
		  QDir(dir.filePath("notes/assets")).entryList(QDir::Files).size(), 1);
		e.document()->setModified(false);
	}
	void stayInside()
	{
#ifdef Q_OS_UNIX
		QTemporaryDir dir, outside;
		const auto path = dir.filePath("note.md");
		QVERIFY(!writeBytes(path, ""));
		QVERIFY(QFile::link(outside.path(), dir.filePath("assets")));
		Window window(true);
		window.openPath(path);
		copy(png(Qt::red));
		window.editor().pasteRich();
		QVERIFY(window.editor().source().isEmpty());
		QVERIFY(QDir(outside.path()).isEmpty());
#endif
	}
	void otherContent()
	{
		Editor e(nullptr);
		auto mime = new QMimeData;
		mime->setText("cells");
		mime->setImageData(QImage(2, 2, QImage::Format_RGB32));
		QApplication::clipboard()->setMimeData(mime);
		e.pasteRich();
		QCOMPARE(e.source(), "cells");
		e.clear();
		mime = new QMimeData;
		mime->setData("image/png", png(Qt::red, 4).first(20));
		QApplication::clipboard()->setMimeData(mime);
		e.pasteRich();
		QVERIFY(e.source().isEmpty());
		// A small file can describe a huge image.
		auto huge = png(Qt::red);
		huge.replace(16, 8, QByteArray::fromHex("0000ffff0000ffff"));
		mime = new QMimeData;
		mime->setData("image/png", huge);
		QApplication::clipboard()->setMimeData(mime);
		e.pasteRich();
		QVERIFY(e.source().isEmpty());
		e.setPlainText("| a | b |\n| - | - |\n|  |  |");
		e.jump(int(e.source().size()) - 4);
		copy(png(Qt::red));
		e.pasteRich();
		QCOMPARE(e.document()->blockCount(), 3);
		e.setReadOnly(true);
		const auto before = e.source();
		e.pasteRich();
		QCOMPARE(e.source(), before);
	}
};
QTEST_MAIN(ImageTests)
#include "image_tests.moc"
