#include "chrome.h"
#include "diagramsource.h"
#include "imageline.h"
#include "mediatools.h"
#include "themes.h"
#include "network.h"
#include "preferences.h"
#include "uploader.h"
#include "viewer.h"
#include "window.h"
#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QClipboard>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPdfWriter>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QXmlStreamReader>
#include <QtTest/QTest>
#ifdef MARKETTA_NETWORK
#include <QTcpServer>
#include <QTcpSocket>
#endif

using Op = MediaTools::Op;

#ifdef MARKETTA_NETWORK
// Answers on this computer only.
class FakeServer final : public QTcpServer
{
  public:
	struct Answer
	{
		QByteArray status = "200 OK", headers, body;
		bool silent = false;
	};
	std::function<Answer(const QByteArray& path)> answer;
	QList<QByteArray> requests;
	FakeServer()
	{
		connect(this,
				&QTcpServer::newConnection,
				this,
				[this]
				{
					while (auto socket = nextPendingConnection())
						connect(socket,
								&QTcpSocket::readyRead,
								this,
								[this, socket] { reply(*socket); });
				});
		if (!listen(QHostAddress::LocalHost))
			qFatal("No local server");
	}
	QString url(const QString& path = {}) const
	{
		return "http://127.0.0.1:" + QString::number(serverPort()) + path;
	}

  private:
	void reply(QTcpSocket& socket)
	{
		const auto request = socket.readAll();
		requests.append(request);
		const auto result = answer(request.split(' ').value(1));
		if (result.silent)
			return;
		socket.write("HTTP/1.1 " + result.status +
					 "\r\nConnection: close\r\nContent-Length: " +
					 QByteArray::number(result.body.size()) + "\r\n" +
					 result.headers + "\r\n" + result.body);
		socket.disconnectFromHost();
	}
};
#endif

class MediaTests final : public QObject
{
	Q_OBJECT
	static QByteArray png(QColor color, int width = 400, int height = 200)
	{
		QImage image(width, height, QImage::Format_RGB32);
		image.fill(color);
		QByteArray bytes;
		QBuffer buffer(&bytes);
		return buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG")
				 ? bytes
				 : QByteArray{};
	}
	static TextFile note(const QString& text)
	{
		TextFile file;
		file.text = text;
		return file;
	}
	static void prefer(const std::function<void(Preferences&)>& change)
	{
		auto next = preferences();
		change(next);
		PreferenceStore::instance().set(next, false);
	}
	static QRectF lineRect(const Editor& e, int line)
	{
		const auto layout = e.document()->documentLayout();
		const auto block = e.document()->findBlockByNumber(line);
		auto rect = layout->blockBoundingRect(block);
		// Qt leaves the space of the line height out.
		auto next = block.next();
		while (next.isValid() && !next.isVisible())
			next = next.next();
		if (next.isValid())
			rect.setBottom(layout->blockBoundingRect(next).top());
		return rect.translated(0, -e.verticalScrollBar()->value());
	}
	static void hover(Editor& e, QPoint at)
	{
		QMouseEvent move(QEvent::MouseMove,
						 at,
						 e.viewport()->mapToGlobal(QPointF(at)),
						 Qt::NoButton,
						 Qt::NoButton,
						 Qt::NoModifier);
		QApplication::sendEvent(e.viewport(), &move);
	}
	static QToolButton* button(const Editor& e, const QString& name)
	{
		for (const auto item : e.viewport()->findChildren<QToolButton*>())
			if (item->accessibleName() == name)
				return item;
		return nullptr;
	}
	static void keep(QWidget& widget, const QString& name)
	{
		const auto folder = qEnvironmentVariable("MEDIA_SHOTS");
		if (!folder.isEmpty())
			QVERIFY(widget.grab().save(folder + "/" + name + ".png"));
	}
	// The same view on dark paper, then back.
	static void keepDark(Window& window,
						 const QString& name,
						 const std::function<QWidget*()>& view)
	{
		if (!qEnvironmentVariableIsSet("MEDIA_SHOTS"))
			return;
		window.setTheme(themeNamed("Night"));
		QTRY_VERIFY_WITH_TIMEOUT(!window.editor().diagramsPending(), 15000);
		QCoreApplication::processEvents();
		keep(*view(), name);
		window.setTheme(0);
		QTRY_VERIFY_WITH_TIMEOUT(!window.editor().diagramsPending(), 15000);
	}
	static std::unique_ptr<Window> opened(const QTemporaryDir& dir,
										  const QByteArray& text)
	{
		const auto path = dir.filePath("note.md");
		if (writeBytes(path, text) ||
			writeBytes(dir.filePath("a.png"), png(QColor(0x3b82c4))))
			return nullptr;
		auto window = std::make_unique<Window>(true);
		window->resize(1000, 760);
		window->show();
		window->openPath(path);
		return window;
	}
	static QString program(const QTemporaryDir& dir, const QByteArray& body)
	{
		const auto path = dir.filePath("fake picgo.sh");
		if (writeBytes(path, "#!/bin/sh\n" + body) ||
			!QFile::setPermissions(
			  path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
			return {};
		return path;
	}

  private slots:
	void cleanup()
	{
		PreferenceStore::instance().set({}, false);
		Editor::images = {};
	}
	void readImages()
	{
		const QHash<QString, QString> none;
		auto image =
		  md::parseImage("  <IMG alt='a \"b\"' width=50% SRC=\"x&amp;y.png\" "
						 "align=\"Right\" title=\"T\" data-x=1 /> ",
						 none);
		QVERIFY(image && image->html);
		QCOMPARE(image->address, "x&y.png");
		QCOMPARE(image->alt, "a \"b\"");
		QCOMPARE(image->align, "right");
		QCOMPARE(image->width, "50%");
		QCOMPARE(image->title, "T");
		for (const auto bad : { "<img>",
								"<img src=\"a.png\"> text",
								"<img src=\"a.png\"><img src=\"b.png\">",
								"<image src=\"a.png\">",
								"    <img src=\"a.png\">",
								"<p><img src=\"a.png\"></p>",
								"![a](a.png) b" })
			QVERIFY2(!md::parseImage(bad, none), bad);
		image = md::parseImage("![x](a_(1).png \"A \\\"T\\\"\")", none);
		QVERIFY(image && !image->html);
		QCOMPARE(image->address, "a_(1).png");
		QCOMPARE(image->alt, "x");
		QCOMPARE(image->title, "A \"T\"");
	}
	void sizes()
	{
		md::ImageLine image;
		const QSizeF natural(400, 200);
		QVERIFY(!md::askedSize(image, natural, 800));
		const auto size = [&](const QString& width, const QString& height)
		{
			image.width = width;
			image.height = height;
			return md::askedSize(image, natural, 800).value_or(QSizeF{});
		};
		QCOMPARE(size("100", {}), QSizeF(100, 50));
		QCOMPARE(size("100px", {}), QSizeF(100, 50));
		QCOMPARE(size("25%", {}), QSizeF(200, 100));
		QCOMPARE(size({}, "100"), QSizeF(200, 100));
		QCOMPARE(size("100", "100"), QSizeF(100, 100));
		QCOMPARE(size("1600", {}), QSizeF(800, 400));
		for (const auto bad : { "0", "-5", "auto", "1e9", "", "99999999" })
			QVERIFY(size(bad, {}).isEmpty());
	}
	void editSource()
	{
		const QHash<QString, QString> none{ { "ref", "a b.png" } };
		const auto parsed = [&](const QString& line)
		{ return md::parseImage(line, none).value_or(md::ImageLine{}); };
		QString line = " ![A \"b\"](my%20a.png \"T\") ";
		QCOMPARE(md::resized(line, parsed(line), 300),
				 " <img src=\"my%20a.png\" alt=\"A &quot;b&quot;\" title=\"T\" "
				 "width=\"300\"> ");
		QCOMPARE(md::aligned(line, parsed(line), {}), line);
		line = "<img  data-x='1' WIDTH=20 height=9  src=a.png alt=''/>";
		QCOMPARE(md::resized(line, parsed(line), 40),
				 "<img  data-x='1' width=\"40\"  src=a.png alt=''/>");
		QCOMPARE(md::aligned(line, parsed(line), "left"),
				 "<img  data-x='1' WIDTH=20 height=9  src=a.png alt='' "
				 "align=\"left\"/>");
		auto next = parsed(line);
		QCOMPARE(md::described(line, parsed(line), next), line);
		next.alt = "<b>";
		QCOMPARE(md::described(line, parsed(line), next),
				 "<img  data-x='1' WIDTH=20 height=9  src=a.png "
				 "alt=\"&lt;b&gt;\"/>");
		// What the dialog writes must read back the same.
		line = "![x][ref]";
		next = parsed(line);
		QCOMPARE(next.address, "a b.png");
		next.alt = "a [b] c";
		next.title = "Say \"hi\" (now)";
		next.address = "dir/a b(1.png";
		const auto written = md::described(line, parsed(line), next);
		const auto again = parsed(written);
		QCOMPARE(again.address, "dir/a%20b%281.png");
		QCOMPARE(again.alt, next.alt);
		QCOMPARE(again.title, next.title);
	}
	void drawHtmlImage()
	{
		QTemporaryDir dir;
		auto window = opened(dir,
							 "Text\n\n<img src=\"a.png\" width=\"200\" "
							 "align=\"right\">\n\n<img src=\"a.png\" "
							 "width=\"50%\" align=\"left\">\n\n![a](a.png)\n");
		QVERIFY(window);
		auto& e = window->editor();
		QCOMPARE(e.imageAddress(e.document()->findBlockByNumber(2).text()),
				 "a.png");
		const auto width = e.viewport()->width();
		const auto box = [&](int line)
		{
			return e.pictureBox(e.document()->findBlockByNumber(line).text(),
								e.picture("a.png"));
		};
		QCOMPARE(box(2), QRectF(width - 200, 0, 200, 100));
		QCOMPARE(box(4).width(), width / 2.0);
		QCOMPARE(box(4).left(), 0);
		QCOMPARE(box(6).center().x(), width / 2.0);
		QVERIFY(qAbs(lineRect(e, 2).height() - 100) < 12);
		const auto shot = e.viewport()->grab().toImage();
		const auto ratio = shot.devicePixelRatio();
		const auto at = [&](double x, double y)
		{ return shot.pixelColor(QPoint(qRound(x * ratio), qRound(y * ratio))); };
		const auto y = lineRect(e, 2).top() + 50;
		QCOMPARE(at(width - 100, y), QColor(0x3b82c4));
		QVERIFY(at(100, y) != QColor(0x3b82c4));
		keep(*window, "html-images");
		// The line of the cursor still shows its source.
		QTest::mouseClick(e.viewport(),
						  Qt::LeftButton,
						  Qt::NoModifier,
						  QPoint(width - 100, qRound(y)));
		QCOMPARE(e.textCursor().blockNumber(), 2);
		keep(*window, "html-source");
		QVERIFY(lineRect(e, 2).height() < 60);
		// The source is visible wherever the cursor is, for both ways to write it.
		for (const int number : { 2, 6 })
		{
			const auto block = e.document()->findBlockByNumber(number);
			for (const int column :
				 { 0, 3, int(block.text().size()) })
			{
				e.jump(block.position() + column);
				QVERIFY(lineRect(e, number).height() < 60);
				const auto formats = block.layout()->formats();
				QVERIFY(!formats.isEmpty());
				for (const auto& part : formats)
				{
					QVERIFY(part.format.foreground().color().alpha() > 0);
					QVERIFY(part.format.font().pixelSize() > 5);
				}
			}
		}
		prefer([](Preferences& p) { p.renderHtml = false; });
		QVERIFY(e.imageAddress("<img src=\"a.png\">").isEmpty());
		QCOMPARE(e.imageAddress("![x](a.png)"), "a.png");
		QVERIFY(!e.document()->isModified());
	}
	void toolbar()
	{
		QTemporaryDir dir;
		auto window =
		  opened(dir, "Text\n\n![Blue](a.png)\n\nMore\n");
		QVERIFY(window);
		auto& e = window->editor();
		const auto original = e.source();
		const auto rect = lineRect(e, 2);
		const QPoint middle(e.viewport()->width() / 2, qRound(rect.center().y()));
		hover(e, middle);
		auto resize = button(e, "Align Left");
		QVERIFY(resize && resize->isVisible());
		// The frame keeps the room for its shadow.
		QVERIFY(resize->y() >= chrome::shadow);
		QVERIFY(resize->parentWidget()->height() >
				resize->height() + 2 * chrome::shadow);
		keep(*window, "toolbar");
		keepDark(*window,
				 "toolbar-dark",
				 [&]
				 {
					 hover(e, { 2, 2 });
					 e.media->hide();
					 hover(e, middle);
					 return window.get();
				 });
		hover(e, middle);
		QTest::mouseClick(resize, Qt::LeftButton);
		QCOMPARE(e.document()->findBlockByNumber(2).text(),
				 "<img src=\"a.png\" alt=\"Blue\" align=\"left\">");
		// The cursor stays where it was, so the picture stays visible.
		QCOMPARE(e.textCursor().blockNumber(), 0);
		QVERIFY(!resize->isVisible());
		e.undo();
		e.jump(0);
		QCOMPARE(e.source(), original);
		// Drag the right side of a centered picture by 50.
		hover(e, middle);
		ResizeHandle* handle = nullptr;
		for (const auto item : e.viewport()->findChildren<ResizeHandle*>())
			if (item->right)
				handle = item;
		QVERIFY(handle && handle->isVisible());
		QTest::mousePress(handle, Qt::LeftButton, {}, QPoint(7, 20));
		const auto from = handle->mapToGlobal(QPointF(7, 20));
		QMouseEvent move(QEvent::MouseMove,
						 QPointF(-43, 20),
						 from - QPointF(50, 0),
						 Qt::NoButton,
						 Qt::LeftButton,
						 Qt::NoModifier);
		QApplication::sendEvent(handle, &move);
		keep(*window, "resizing");
		QCOMPARE(e.source(), original);
		QTest::mouseRelease(handle, Qt::LeftButton, {}, QPoint(-43, 20));
		QCOMPARE(e.document()->findBlockByNumber(2).text(),
				 "<img src=\"a.png\" alt=\"Blue\" width=\"300\">");
		e.undo();
		QCOMPARE(e.source(), original);
		QVERIFY(!e.document()->isUndoAvailable());
		e.jump(0);
		// Pressing without moving changes nothing.
		hover(e, middle);
		QTest::mouseClick(handle, Qt::LeftButton);
		QCOMPARE(e.source(), original);
		hover(e, middle);
		QTest::mouseClick(button(e, "Remove"), Qt::LeftButton);
		QCOMPARE(e.source(), "Text\n\n\nMore\n");
		e.undo();
		e.jump(0);
		QCOMPARE(e.source(), original);
		e.setReadOnly(true);
		hover(e, middle);
		QVERIFY(button(e, "View")->isVisible());
		QVERIFY(!button(e, "Remove")->isVisible());
		QVERIFY(!handle->isVisible());
		e.media->run(Op::Left, *e.media->at(middle));
		QCOMPARE(e.source(), original);
		e.setReadOnly(false);
		window->setSource(true);
		QVERIFY(!e.media->at(middle));
	}
	void contextMenu()
	{
		QTemporaryDir dir;
		auto window = opened(dir, "Text\n\n![Blue](a.png)\n\nMore\n");
		QVERIFY(window);
		auto& e = window->editor();
		const QPoint middle(e.viewport()->width() / 2,
							qRound(lineRect(e, 2).center().y()));
		bool removed = false;
		QTimer::singleShot(
		  0,
		  [&]
		  {
			  const auto menu =
				qobject_cast<QMenu*>(QApplication::activePopupWidget());
			  if (!menu)
				  return;
			  for (const auto action : menu->actions())
				  if (action->text() == "Remove Image" && action->isEnabled())
				  {
					  action->trigger();
					  removed = true;
				  }
			  menu->close();
		  });
		QContextMenuEvent event(QContextMenuEvent::Mouse,
								middle,
								e.viewport()->mapToGlobal(middle));
		QApplication::sendEvent(e.viewport(), &event);
		QVERIFY(removed);
		QCOMPARE(e.source(), "Text\n\n\nMore\n");
		e.undo();
		QCOMPARE(e.source(), "Text\n\n![Blue](a.png)\n\nMore\n");
		e.document()->setModified(false);
	}
	void htmlBlock()
	{
		QTemporaryDir dir;
		auto window = opened(dir, "Text\n\n<div>\nHello\n</div>\n\nMore\n");
		QVERIFY(window);
		auto& e = window->editor();
		QTRY_VERIFY(!e.diagramsPending());
		// It is laid out like a diagram, but is none.
		QVERIFY(!e.media->at(QPointF(e.viewport()->width() / 2.0,
									 lineRect(e, 2).center().y())));
		e.jump(int(e.source().indexOf("Hello")));
		QVERIFY(!e.media->atCursor());
	}
	void lastLine()
	{
		QTemporaryDir dir;
		auto window = opened(dir, "Text\n![Blue](a.png)");
		QVERIFY(window);
		auto& e = window->editor();
		const auto rect = lineRect(e, 1);
		const auto target = e.media->at(
		  QPointF(e.viewport()->width() / 2.0, rect.top() + 40));
		QVERIFY(target);
		e.media->run(Op::Remove, *target);
		QCOMPARE(e.source(), "Text");
		e.document()->setModified(false);
	}
	void editDialog()
	{
		QTemporaryDir dir;
		auto window = opened(dir, "Text\n\n![Blue](a.png)\n");
		QVERIFY(window);
		auto& e = window->editor();
		e.jump(int(e.source().indexOf("Blue")));
		const auto open = [&]
		{
			e.media->run(Op::Edit);
			return window->findChild<QDialog*>("imageDialog");
		};
		auto dialog = open();
		QVERIFY(dialog);
		keep(*dialog, "dialog");
		keepDark(*window, "dialog-dark", [&] { return dialog; });
		QCOMPARE(dialog->findChild<QLineEdit*>("address")->text(), "a.png");
		dialog->accept();
		QVERIFY(!e.document()->isModified());
		QTRY_VERIFY(!window->findChild<QDialog*>("imageDialog"));
		dialog = open();
		dialog->findChild<QLineEdit*>("alt")->setText("Sea");
		dialog->findChild<QLineEdit*>("title")->setText("Title");
		dialog->accept();
		QCOMPARE(e.source(), "Text\n\n![Sea](a.png \"Title\")\n");
		QTRY_VERIFY(!window->findChild<QDialog*>("imageDialog"));
		dialog = open();
		e.insertPlainText("x");
		const auto changed = e.source();
		dialog->findChild<QLineEdit*>("alt")->setText("Lost");
		dialog->accept();
		QCOMPARE(e.source(), changed);
		e.document()->setModified(false);
	}
	void viewer()
	{
		QTemporaryDir dir;
		auto window = opened(dir, "Text\n\n![Blue](a.png)\n");
		QVERIFY(window);
		auto& e = window->editor();
		const auto rect = lineRect(e, 2);
		QTest::mouseClick(
		  e.viewport(),
		  Qt::LeftButton,
		  Qt::ControlModifier,
		  QPoint(e.viewport()->width() / 2, qRound(rect.center().y())));
		QPointer<MediaViewer> viewer = window->findChild<MediaViewer*>();
		QVERIFY(viewer);
		QCOMPARE(e.textCursor().blockNumber(), 0);
		auto& view = viewer->view();
		QCOMPARE(view.scale(), 1.0);
		viewer->resize(520, 230);
		QCoreApplication::processEvents();
		QVERIFY(view.scale() < 1.0);
		QVERIFY(QRectF(view.rect()).contains(view.pictureRect()));
		keep(*viewer, "viewer");
		keepDark(*window, "viewer-dark", [&] { return viewer; });
		QTest::keyClick(viewer, Qt::Key_1);
		QCOMPARE(view.scale(), 1.0);
		QTest::keyClick(viewer, Qt::Key_Plus);
		QCOMPARE(view.scale(), 1.25);
		QTest::keyClick(viewer, Qt::Key_Minus);
		QCOMPARE(view.scale(), 1.0);
		QTest::keyClick(viewer, Qt::Key_1);
		for (int i = 0; i < 5; ++i)
			QTest::keyClick(viewer, Qt::Key_Plus);
		const auto before = view.center();
		QTest::keyClick(viewer, Qt::Key_Right);
		QVERIFY(view.center().x() > before.x());
		QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(100, 100));
		QMouseEvent drag(QEvent::MouseMove,
						 QPointF(120, 100),
						 view.mapToGlobal(QPointF(120, 100)),
						 Qt::NoButton,
						 Qt::LeftButton,
						 Qt::NoModifier);
		const auto right = view.center();
		QApplication::sendEvent(&view, &drag);
		QVERIFY(view.center().x() < right.x());
		QTest::mouseRelease(&view, Qt::LeftButton);
		// The wheel keeps the point below the pointer in place.
		const QPointF pointer(90, 70);
		const auto below = [&]
		{ return (pointer - view.pictureRect().topLeft()) / view.scale(); };
		const auto point = below();
		QWheelEvent wheel(pointer,
						  view.mapToGlobal(pointer),
						  {},
						  QPoint(0, 120),
						  Qt::NoButton,
						  Qt::NoModifier,
						  Qt::NoScrollPhase,
						  false);
		const auto scale = view.scale();
		QApplication::sendEvent(&view, &wheel);
		QVERIFY(view.scale() > scale);
		QVERIFY(QLineF(point, below()).length() < 0.01);
		for (int i = 0; i < 60; ++i)
			view.step(1);
		QVERIFY(view.scale() <= 32);
		QTest::keyClick(viewer, Qt::Key_0);
		QVERIFY(view.scale() < 1.0);
		QTest::keySequence(viewer, QKeySequence::Copy);
		QCOMPARE(QApplication::clipboard()->image().size(), QSize(400, 200));
		QTest::keyClick(viewer, Qt::Key_Escape);
		QTRY_VERIFY(!viewer);
		QVERIFY(!e.document()->isModified());
	}
	void exportSizes()
	{
		const auto web = md::html("<img src=\"a.png\" width=\"200\" align=\"right\">\n"
								  "\ntext <img src=\"b.png\" align=\"left\">",
								  themes().first(),
								  false);
		QVERIFY(web.contains(
		  "<p align=\"right\"><img alt=\"\" src=\"a.png\" width=\"200\"></p>"));
		QVERIFY(web.contains("<img alt=\"\" src=\"b.png\" align=\"left\">"));
		QVERIFY(!md::html("<div>\n<img src=\"a.png\" align=\"right\">\n</div>",
						  themes().first(),
						  false)
				   .contains("<p align"));
		QTemporaryDir dir;
		auto window = opened(dir,
							 "<img src=\"a.png\" width=\"120\" "
							 "align=\"right\">\n\n<img src=\"a.png\" "
							 "width=\"50%\">\n\n<img src=\"a.png\" width=\"9000\">\n");
		QVERIFY(window);
		auto& e = window->editor();
		const auto path = dir.filePath("out.pdf");
		QPdfWriter pdf(path);
		pdf.setResolution(96);
		PrintDocument doc(window.get(), &pdf);
		e.preparePrint(doc);
		const auto widest = doc.imageBounds().width();
		QList<QSizeF> sizes;
		QList<Qt::Alignment> sides;
		for (auto block = doc.begin(); block.isValid(); block = block.next())
			for (auto it = block.begin(); !it.atEnd(); ++it)
				if (const auto format = it.fragment().charFormat().toImageFormat();
					format.isValid())
				{
					sizes.append({ format.width(), format.height() });
					sides.append(block.blockFormat().alignment());
				}
		QCOMPARE(sizes.size(), 3);
		QCOMPARE(sizes.at(0), QSizeF(120, 60));
		QVERIFY(sides.at(0).testFlag(Qt::AlignRight));
		QVERIFY(qAbs(sizes.at(1).width() - widest / 2.0) <= 1);
		QCOMPARE(sizes.at(2).width(), widest);
		doc.print(&pdf);
	}
	void imageActionSetting()
	{
		Window window(true);
		QAction* item = nullptr;
		for (const auto action : window.commands())
			if (action->text() == "Copy Images Into Image Folder")
				item = action;
		QVERIFY(item && !item->isChecked());
		item->trigger();
		QCOMPARE(preferences().imageAction, "folder");
		QVERIFY(Editor::images.copy);
		prefer([](Preferences& p) { p.imageAction = "path"; });
		QVERIFY(!item->isChecked() && !Editor::images.copy);
		prefer([](Preferences& p) { p.imageAction = "folder"; });
		QVERIFY(item->isChecked() && Editor::images.copy);
		prefer([](Preferences& p) { p.imageAction = "upload"; });
		QVERIFY(!item->isChecked() && !Editor::images.copy);
		QCOMPARE(preferences().imageAction, "upload");
	}
	void uploadOutput()
	{
		QCOMPARE(Uploader::address("https://x.test/a.png\n"),
				 "https://x.test/a.png");
		QCOMPARE(Uploader::address("[PicGo INFO]: Uploading... 100%\n"
								   "\x1b[32m[PicGo SUCCESS]:\x1b[0m \n"
								   "https://x.test/b.png\n"),
				 "https://x.test/b.png");
		QCOMPARE(Uploader::address("[PicGo SUCCESS]: https://x.test/c.png"),
				 "https://x.test/c.png");
		QCOMPARE(
		  Uploader::address("{\"success\":true,\"result\":[\"https://x.test/d\"]}"),
		  "https://x.test/d");
		QCOMPARE(Uploader::address(
				   "{\"success\":true,\"imgUrl\":\"https://x.test/e\"}"),
				 "https://x.test/e");
		for (const auto bad : { "",
								"done",
								"file:///etc/passwd",
								"javascript:alert(1)",
								"{\"success\":false,\"url\":\"https://x.test/f\"}",
								"see https://x.test for help" })
			QVERIFY2(Uploader::address(bad).isEmpty(), bad);
	}
#ifdef Q_OS_UNIX
	void uploads()
	{
		QTemporaryDir dir;
		auto window = opened(dir, "Text");
		QVERIFY(window);
		auto& e = window->editor();
		const auto odd = dir.filePath("odd $(touch hacked) 'name'.png");
		QVERIFY(!writeBytes(odd, png(Qt::red)));
		// Without the setting the program does not run.
		const auto log = dir.filePath("log");
		const auto script =
		  program(dir,
				  "printf '%s\\n' \"$@\" >> '" + log.toUtf8() +
					"'\necho 'https://x.test/a_(1).png'\n");
		prefer([&](Preferences& p) { p.uploader = script; });
		e.jump(4);
		e.dropImage(odd);
		QVERIFY(!e.media->uploader.busy());
		QVERIFY(!QFileInfo::exists(log));
		e.undo();
		prefer([](Preferences& p) { p.imageAction = "upload"; });
		e.jump(4);
		e.dropImage(odd);
		QCOMPARE(e.source(), "Text");
		e.insertPlainText(" more");
		QTRY_VERIFY(!e.media->uploader.busy());
		QVERIFY(e.source().contains("(https://x.test/a_%281%29.png)"));
		QVERIFY(e.source().contains(" more"));
		QFile written(log);
		QVERIFY(written.open(QIODevice::ReadOnly));
		QCOMPARE(QString::fromUtf8(written.readAll()), "u\n" + odd + "\n");
		QVERIFY(!QFileInfo::exists(dir.filePath("hacked")));
		// Two pictures keep their order.
		e.document()->setModified(false);
		e.load({}, dir.filePath("note.md"));
		QVERIFY(!writeBytes(script,
							"#!/bin/sh\necho \"https://x.test/$(basename \"$2\")\"\n"));
		QVERIFY(QFile::setPermissions(
		  script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
		QVERIFY(!writeBytes(dir.filePath("b.png"), png(Qt::red)));
		e.dropImage(dir.filePath("a.png"));
		e.dropImage(dir.filePath("b.png"));
		QTRY_VERIFY(!e.media->uploader.busy());
		QCOMPARE(e.source(),
				 "![a](https://x.test/a.png)\n![b](https://x.test/b.png)\n");
		// The command for one image works with every setting.
		prefer([](Preferences& p) { p.imageAction = "path"; });
		e.document()->setModified(false);
		e.load(note("Text\n<img src=\"a.png\" width=\"90\">\n"),
			   dir.filePath("note.md"));
		e.jump(6);
		e.media->run(Op::Upload);
		QTRY_VERIFY(!e.media->uploader.busy());
		QCOMPARE(e.source(),
				 "Text\n<img src=\"https://x.test/a.png\" width=\"90\">\n");
		e.document()->setModified(false);
	}
	void uploadFailures()
	{
		QTemporaryDir dir;
		auto window = opened(dir, "");
		QVERIFY(window);
		auto& e = window->editor();
		QSignalSpy problems(&e, &Editor::problem);
		const auto script = program(dir, "echo broken >&2\nexit 3\n");
		prefer(
		  [&](Preferences& p)
		  {
			  p.uploader = script;
			  p.imageAction = "upload";
		  });
		e.dropImage(dir.filePath("a.png"));
		QTRY_COMPARE(problems.size(), 1);
		QVERIFY(problems.at(0).at(0).toString().contains("broken"));
		QCOMPARE(e.source(), "![a](a.png)\n");
		// A pasted picture is stored when the upload fails.
		QVERIFY(e.media->uploadPasted(png(Qt::green), "image-1.png"));
		QTRY_COMPARE(problems.size(), 2);
		QVERIFY(QFileInfo::exists(dir.filePath("assets/image-1.png")));
		QVERIFY(e.source().contains("](assets/image-1.png)"));
		const auto before = e.source();
		QVERIFY(!writeBytes(script, "#!/bin/sh\nexec sleep 30\n"));
		QVERIFY(QFile::setPermissions(
		  script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
		e.media->uploader.timeout = 200;
		e.dropImage(dir.filePath("a.png"));
		QTRY_COMPARE(problems.size(), 3);
		QVERIFY(problems.at(2).at(0).toString().contains("too long"));
		e.undo();
		QCOMPARE(e.source(), before);
		e.media->uploader.timeout = 60000;
		e.dropImage(dir.filePath("a.png"));
		QTest::qWait(100);
		e.media->uploader.cancel();
		QVERIFY(!e.media->uploader.busy());
		QCOMPARE(e.source(), before);
		QCOMPARE(problems.size(), 3);
		// The next upload waits for the end of the canceled program.
		QVERIFY(!writeBytes(script, "#!/bin/sh\necho https://x.test/ok.png\n"));
		QVERIFY(QFile::setPermissions(
		  script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
		e.dropImage(dir.filePath("a.png"));
		QTRY_VERIFY(e.source().contains("https://x.test/ok.png"));
		prefer([](Preferences& p) { p.uploader = "/nowhere/picgo"; });
		e.dropImage(dir.filePath("a.png"));
		QTRY_COMPARE(problems.size(), 4);
		e.document()->setModified(false);
	}
#endif
	void flowcharts()
	{
		const auto chart = md::translateFlowchart(
		  "st=>start: Start:>http://example.com[blank]\n"
		  "e=>end\n"
		  "op1=>operation: My \"Operation\"\nsecond line\n"
		  "sub1=>subroutine: Sub|past\n"
		  "cond(align-next=no)=>condition: Yes\nor No?\n"
		  "io=>inputoutput: 1. catch\n"
		  "para=>parallel: tasks\n"
		  "unused=>operation: Never shown\n\n"
		  "st->op1->cond\n"
		  "cond(yes, right)->io->e\n"
		  "cond(no)->para\n"
		  "para(path1, bottom)->sub1(right)->op1\n"
		  "para(path2, top)->op1\n"
		  "st@>op1({\"stroke\":\"Red\",\"stroke-width\":6})@>cond\n");
		QVERIFY2(chart.error.isEmpty(), qPrintable(chart.error));
		const auto& text = chart.source;
		QVERIFY(text.startsWith("flowchart TD\n"));
		QVERIFY(text.contains("n0([\"Start\"])"));
		QVERIFY(text.contains("n1[\"My #34;Operation#34;<br/>second line\"]"));
		QVERIFY(text.contains("{\"Yes<br/>or No?\"}"));
		QVERIFY(text.contains("[/\"1#46; catch\"/]"));
		QVERIFY(text.contains("([\"End\"])"));
		QVERIFY(text.contains("n2 -->|yes| "));
		QVERIFY(text.contains("n2 -->|no| "));
		QVERIFY(text.contains("linkStyle 0 stroke:#ff0000,stroke-width:6px"));
		QVERIFY(!text.contains("Never"));
		QVERIFY(!text.contains("past"));
		// The last line that sets an exit wins, as in flowchart.js.
		const auto twice = md::translateFlowchart(
		  "a=>start: A\nb=>end: B\nc=>end: C\na->b\na->c");
		QVERIFY(!twice.source.contains("\"B\""));
		for (const auto bad :
			 { "",
			   "just text",
			   "a=>start: A",
			   "a=>rocket: A\nb=>end: B\na->b",
			   "a=>start: A\na->missing",
			   "a=>condition: A\nb=>end: B\na->b",
			   "a=>condition: A\nb=>end: B\na(yes@label)->b",
			   "a=>operation: A\nb=>end: B\na(yes)->b",
			   "a=>start: A\nb=>end: B\na->b\na@>b(red)",
			   "graph TD\nA-->B" })
			QVERIFY2(!md::translateFlowchart(bad).error.isEmpty(), bad);
	}
	void sequences()
	{
		const auto chart =
		  md::translateSequence("# comment\nTitle: The; plan\n"
								"participant Carol as C\nA->B: Hello\\nthere\n"
								"B-->A: Hi\nA->>C: open\nC-->>\"D-1\": x # y\n"
								"A-C: line\nA--C: dots\nNOTE right of A: Think\n"
								"note over A,B: Both\nA->A: self\n");
		QVERIFY2(chart.error.isEmpty(), qPrintable(chart.error));
		const auto& text = chart.source;
		QVERIFY(text.startsWith("sequenceDiagram\n  title The#59; plan\n"));
		QVERIFY(text.contains("participant p0 as Carol\n"));
		QVERIFY(text.contains("participant p3 as D#45;1\n"));
		QVERIFY(text.contains("p1->>p2: Hello<br/>there\n"));
		QVERIFY(text.contains("p2-->>p1: Hi\n"));
		QVERIFY(text.contains("p1-)p0: open\n"));
		QVERIFY(text.contains("p0--)p3: x #35; y\n"));
		QVERIFY(text.contains("p1->p0: line\n"));
		QVERIFY(text.contains("p1-->p0: dots\n"));
		QVERIFY(text.contains("Note right of p1: Think\n"));
		QVERIFY(text.contains("Note over p1,p2: Both\n"));
		for (const auto bad : { "",
								"# only a comment",
								"A->B",
								"loop every day\nA->B: x",
								"A=>B: x",
								"Note over A,A: x",
								"Note left of A,B: x",
								"A->B: x\nactivate B" })
			QVERIFY2(!md::translateSequence(bad).error.isEmpty(), bad);
	}
	void fences()
	{
		const QString text = "```sequence\nA->B: x\n```\n\n~~~ FlowChart x\n"
							 "a=>rocket: A\n~~~\n\n```plantuml\nA -> B\n```\n"
							 "```sequences\nA\n```\n";
		const auto found = md::diagrams(text, 32);
		QCOMPARE(found.size(), 3);
		QCOMPARE(found.at(0).kind, "sequence");
		QVERIFY(found.at(0).source.startsWith("sequenceDiagram"));
		QVERIFY(!found.at(1).error.isEmpty());
		QCOMPARE(md::plantumlText(found.at(2).source), "A -> B");
		QVERIFY(md::plantumlText("plantuml\nA").isEmpty());
		QStringList drawn;
		const auto html = md::html(text,
								   themes().first(),
								   false,
								   [&](const QString& source)
								   {
									   drawn.append(source);
									   return QString("<img>");
								   });
		QCOMPARE(drawn, (QStringList{ found.at(0).source, found.at(2).source }));
		QVERIFY(html.contains("a=&gt;rocket: A"));
	}
#ifdef Q_OS_MACOS
	void drawnDiagrams()
	{
		auto window = std::make_unique<Window>(true);
		window->resize(1000, 1200);
		window->show();
		window->newDocument();
		auto& e = window->editor();
		QMenu* menu = nullptr;
		for (const auto item : window->findChildren<QMenu*>())
			if (item->title() == "Other Diagram")
				menu = item;
		QVERIFY(menu);
		QCOMPARE(menu->actions().size(), 4);
		QVERIFY(!menu->actions().at(3)->isVisible());
		QVERIFY(!menu->actions().at(3)->isEnabled());
		menu->actions().at(0)->trigger();
		menu->actions().at(1)->trigger();
		e.insertPlainText("```flowchart\nst=>start: \"Größe\" <1> & #35; `x`\n"
						  "op=>operation: 1. First\\nstep\ne=>end\nst->op->e\n"
						  "st@>op({\"stroke\":\"red\",\"stroke-width\":4})\n```\n\n"
						  "```sequence\nTitle: Say; #1\nA->>B: a;b #x; <b>\n"
						  "A-B: l\nB-->>A: 日本\n```\n\nEnd");
		const auto text = e.source();
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 20000);
		QCOMPARE(e.source(), text);
		QCOMPARE(e.html(false).count("data:image/png;base64,"), 4);
		keep(*window, "diagrams");
		// Broken source stays visible, with the reason below it.
		e.load(note("Text\n\n```flowchart\na=>rocket: A\n```\n\nEnd"), {});
		QTRY_VERIFY(!e.diagramsPending());
		QVERIFY(e.document()->findBlockByNumber(3).isVisible());
		QVERIFY(e.diagramHeight(e.document()->findBlockByNumber(4)) > 0);
		QVERIFY(e.html(false).contains("a=&gt;rocket"));
		keep(*window, "broken");
	}
	void charts()
	{
		const QString data =
		  "\"data\":{\"values\":["
		  "{\"t\":\"2027-01-01\",\"c\":\"North Bay harbour\",\"v\":3,\"g\":\"A\"},"
		  "{\"t\":\"2027-02-01\",\"c\":\"Größe & <dunes>\",\"v\":7,\"g\":\"A\"},"
		  "{\"t\":\"2027-03-01\",\"c\":\"日本\",\"v\":5,\"g\":\"B\"},"
		  "{\"t\":\"2027-04-01\",\"c\":\"The lighthouse at the end of the long "
		  "coastal path\",\"v\":6000,\"g\":\"B\"}]},";
		const auto x = [](const QString& field, const QString& type)
		{
			return "\"x\":{\"field\":\"" + field + "\",\"type\":\"" + type +
				   "\"}";
		};
		const QString y = ",\"y\":{\"field\":\"v\",\"type\":\"quantitative\"}";
		const QString color = ",\"color\":{\"field\":\"g\"}";
		const QHash<QString, QString> good{
			{ "bar",
			  "{\"title\":\"Stops\"," + data +
				"\"mark\":\"bar\",\"encoding\":{" + x("c", "nominal") + y + color +
				"}}" },
			{ "line",
			  "{" + data + "\"mark\":\"line\",\"encoding\":{" +
				x("t", "temporal") + y + "}}" },
			{ "point",
			  "{" + data + "\"mark\":\"point\",\"encoding\":{" +
				x("v", "quantitative") + y + color + "}}" },
			{ "layered",
			  "{" + data + "\"encoding\":{" + x("g", "nominal") + y +
				"},\"layer\":[{\"mark\":\"bar\"},{\"mark\":{\"type\":\"text\","
				"\"dy\":-8},\"encoding\":{\"text\":{\"field\":\"v\"}}},"
				"{\"mark\":\"rule\",\"encoding\":{\"x\":null,\"y\":{\"datum\":"
				"4000}}}]}" },
			{ "faceted",
			  "{" + data + "\"mark\":\"bar\",\"encoding\":{" +
				x("c", "nominal") + y +
				",\"column\":{\"field\":\"g\"}},\"resolve\":{\"scale\":{\"x\":"
				"\"independent\"}}}" },
			{ "calculated",
			  "{" + data +
				"\"transform\":[{\"calculate\":\"datum.v * 2\",\"as\":\"twice\"},"
				"{\"filter\":\"datum.v < 100\"}],\"mark\":\"area\",\"encoding\":{" +
				x("t", "temporal") +
				",\"y\":{\"field\":\"twice\",\"type\":\"quantitative\"}}}" }
		};
		const QString encoding = "\"encoding\":{" + x("c", "nominal") + y + "}}";
		const QHash<QString, QString> bad{
			{ "{\n\"mark\":\n}", "Line 3" },
			{ "[1]", "JSON object" },
			{ "{}", {} },
			{ "{" + data + "\"mark\":\"rocket\"," + encoding, {} },
			{ "{\"data\":{\"url\":\"http://127.0.0.1:9/x.csv\"},\"mark\":\"bar\"," +
				encoding,
			  "External data" },
			{ "{\"data\":{\"url\":\"file:///etc/hosts\"},\"mark\":\"bar\"," +
				encoding,
			  "External data" },
			{ "{" + data + "\"mark\":{\"type\":\"image\",\"width\":9}," + encoding,
			  "External data" },
			{ "{\"data\":{\"sequence\":{\"start\":0,\"stop\":1e12}},\"mark\":"
			  "\"bar\"," +
				encoding,
			  "at most" }
		};
		const auto source = [](const QString& text)
		{ return md::diagramSource(u"vega-lite", text).source; };
		QStringList all;
		for (const auto& text : good)
			all.append(source(text));
		for (auto it = bad.cbegin(); it != bad.cend(); ++it)
			all.append(source(it.key()));
		const auto large = source("{\"a\":\"" + QString(50000, 'x') + "\"}");
		all.append(large);
		Mermaid renderer;
		renderer.request(all, "default", "dark");
		QTRY_VERIFY_WITH_TIMEOUT(!renderer.pending(), 60000);
		const auto folder = qEnvironmentVariable("MEDIA_SHOTS");
		for (auto it = good.cbegin(); it != good.cend(); ++it)
			for (const auto theme : { "default", "dark" })
			{
				const auto drawn =
				  renderer.lookup(source(it.value()), theme);
				QVERIFY(drawn);
				QVERIFY2(!drawn->image.isNull(),
						 qPrintable(it.key() + ": " + drawn->error));
				QVERIFY(drawn->svg.contains("<svg"));
				QCOMPARE(drawn->image.pixelColor(0, 0).alpha(), 0);
				if (!folder.isEmpty())
				{
					QImage page(drawn->image.size(), QImage::Format_RGB32);
					page.fill(QLatin1StringView(theme) == "dark" ? 0x222222
																 : 0xffffff);
					QPainter(&page).drawImage(0, 0, drawn->image);
					QVERIFY(page.save(folder + "/vega-" + it.key() + "-" + theme +
									  ".png"));
				}
			}
		for (auto it = bad.cbegin(); it != bad.cend(); ++it)
		{
			const auto drawn = renderer.lookup(source(it.key()));
			QVERIFY(drawn && drawn->image.isNull());
			QVERIFY2(!drawn->error.isEmpty() && drawn->error.contains(it.value()),
					 qPrintable(it.key() + ": " + drawn->error));
		}
		QVERIFY(renderer.lookup(large)->image.isNull());
	}
	void chartInNote()
	{
		auto window = std::make_unique<Window>(true);
		window->resize(900, 800);
		window->show();
		window->newDocument();
		auto& e = window->editor();
		for (const auto action : window->commands())
			if (action->text() == "Vega-Lite Chart")
				action->trigger();
		e.insertPlainText("\nEnd");
		const auto text = e.source();
		QCOMPARE(md::diagrams(text, 9).value(0).kind, "vega-lite");
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 15000);
		QTRY_VERIFY(!e.document()->findBlockByNumber(2).isVisible());
		keep(*window, "chart");
		keepDark(*window, "chart-dark", [&] { return window.get(); });
		QCOMPARE(e.html(true).count("data:image/png;base64,"), 1);
		PrintDocument doc(window.get());
		e.preparePrint(doc);
		QCOMPARE(doc.toHtml().count("mermaid:"), 1);
		QCOMPARE(e.source(), text);
		e.media->run(Op::View, { e.document()->firstBlock(), 0, {} });
		const auto viewer = window->findChild<MediaViewer*>();
		QVERIFY(viewer && viewer->svg().contains("<svg"));
	}
	void diagramTools()
	{
		auto window = std::make_unique<Window>(true);
		window->resize(900, 700);
		window->show();
		window->newDocument();
		auto& e = window->editor();
		const QString text =
		  "Text\n\n```mermaid\nflowchart LR\n  A --> B\n```\n\nEnd";
		e.load(note(text), {});
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 15000);
		const auto middle = [&]
		{
			return QPoint(e.viewport()->width() / 2,
						  qRound(lineRect(e, 2).center().y()));
		};
		QVERIFY2(e.html(false).contains("class=\"mermaid\""),
				 "The renderer gave no picture");
		hover(e, middle());
		auto view = button(e, "View");
		QVERIFY(view && view->isVisible());
		QVERIFY(!button(e, "Align Left")->isVisible());
		keep(*window, "diagram-toolbar");
		QTest::mouseClick(view, Qt::LeftButton);
		QPointer<MediaViewer> viewer = window->findChild<MediaViewer*>();
		QVERIFY(viewer);
		keep(*viewer, "diagram-viewer");
		QVERIFY(viewer->png().startsWith("\x89PNG"));
		const auto svg = viewer->svg();
		QVERIFY(svg.contains("<svg"));
		QVERIFY(svg.contains("<rect x="));
		QXmlStreamReader xml(svg);
		while (!xml.atEnd())
			xml.readNext();
		QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
		viewer->close();
		// Dark paper uses the dark theme on screen and the light one in exports.
		const auto light = e.html(false);
		int night = 0;
		while (themes().at(night).paper.lightness() >= 150)
			++night;
		window->setTheme(night);
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 15000);
		keep(*window, "diagram-dark");
		e.requestExportDiagrams();
		QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 15000);
		QCOMPARE(e.html(false), light);
		hover(e, middle());
		QTest::mouseClick(button(e, "Edit"), Qt::LeftButton);
		QCOMPARE(e.textCursor().blockNumber(), 3);
		e.jump(0);
		QTRY_VERIFY(!e.document()->findBlockByNumber(3).isVisible());
		hover(e, middle());
		QTest::mouseClick(button(e, "Remove"), Qt::LeftButton);
		QCOMPARE(e.source(), "Text\n\n\nEnd");
		e.undo();
		QCOMPARE(e.source(), text);
		for (const auto theme : { "forest", "neutral", "base", "dark" })
		{
			prefer([&](Preferences& p) { p.mermaidDark = theme; });
			QTRY_VERIFY_WITH_TIMEOUT(!e.diagramsPending(), 15000);
			QVERIFY2(e.diagramHeight(e.document()->findBlockByNumber(2)) > 60,
					 theme);
		}
	}
#endif
	void plantumlEncoding()
	{
		QCOMPARE(md::plantumlEncoded("Bob -> Alice : hello"),
				 "SyfFKj2rKt3CoKnELR1Io4ZDoSa70000");
		QCOMPARE(md::plantumlEncoded(
				   "@startuml\nAlice -> Bob: Authentication Request\nBob --> "
				   "Alice: Authentication Response\n@enduml"),
				 "SoWkIImgAStDuNBCoKnELT2rKt3AJx9IS2mjoKZDAybCJYp9pCzJ24ejB4qjBk"
				 "42oYde0jM05MDHLLoGdrUSokMGcfS2D1C0");
		const auto good =
		  Plantuml::address(" https://x.test/plantuml// ", "A -> B");
		QVERIFY(good.toString().startsWith("https://x.test/plantuml/png/"));
		for (const auto bad : { "",
								"ftp://x.test",
								"file:///tmp",
								"https://user@x.test",
								"https://x.test?q",
								"x.test" })
			QVERIFY2(Plantuml::address(bad, "A -> B").isEmpty(), bad);
	}
#ifdef MARKETTA_NETWORK
	void plantumlServer()
	{
		FakeServer server;
		server.answer = [](const QByteArray& path) -> FakeServer::Answer
		{
			if (path.endsWith(md::plantumlEncoded("bad").toLatin1()))
				return { "400 Bad Request", {}, "no" };
			if (path.endsWith(md::plantumlEncoded("away").toLatin1()))
				return { "302 Found", "Location: http://x.invalid/\r\n", {} };
			return { "200 OK", "Content-Type: image/png\r\n", png(Qt::red, 120, 60) };
		};
		auto window = std::make_unique<Window>(true);
		window->resize(900, 700);
		window->show();
		window->newDocument();
		auto& e = window->editor();
		const QString text = "Text\n\n```plantuml\nA -> B\n```\n\nEnd";
		e.load(note(text), {});
		QTest::qWait(Plantuml::pause + 200);
		QVERIFY(server.requests.isEmpty());
		QVERIFY(!e.diagramsPending());
		QVERIFY(e.document()->findBlockByNumber(3).isVisible());
		prefer([&](Preferences& p) { p.plantumlServer = server.url("/uml/"); });
		QTRY_VERIFY(!e.diagramsPending());
		QCOMPARE(server.requests.size(), 1);
		QVERIFY(server.requests.first().startsWith(
		  "GET /uml/png/" + md::plantumlEncoded("A -> B").toLatin1() + " "));
		QVERIFY(!server.requests.first().toLower().contains("cookie"));
		QTRY_VERIFY(!e.document()->findBlockByNumber(3).isVisible());
		QVERIFY(e.html(false).contains("data:image/png;base64,"));
		QCOMPARE(e.source(), text);
		// The answer is kept.
		window->setSource(true);
		window->setSource(false);
		QVERIFY(!e.diagramsPending());
		QCOMPARE(server.requests.size(), 1);
		for (const auto source : { "bad", "away" })
		{
			e.load(note(QString("Text\n```plantuml\n%1\n```\nEnd").arg(source)), {});
			QTRY_VERIFY(!e.diagramsPending());
			QVERIFY(e.document()->findBlockByNumber(2).isVisible());
			QVERIFY(e.diagramHeight(e.document()->findBlockByNumber(3)) > 0);
			QVERIFY(!e.html(false).contains("data:image"));
		}
		QCOMPARE(server.requests.size(), 3);
	}
	void remoteImages()
	{
		FakeServer server;
		int served = 0;
		server.answer = [&](const QByteArray& path) -> FakeServer::Answer
		{
			++served;
			if (path == "/moved.png")
				return { "302 Found", "Location: /a.png\r\n", {} };
			if (path == "/file.png")
				return { "302 Found", "Location: file:///etc/hosts\r\n", {} };
			if (path == "/text.png")
				return { "200 OK", {}, "<html>" };
			if (path == "/none.png")
				return { "404 Not Found", {}, {} };
			return { "200 OK",
					 "Set-Cookie: id=1; Path=/\r\n",
					 png(QColor(0x3f9a5b)) };
		};
		Window window(true);
		window.resize(900, 700);
		window.show();
		auto& e = window.editor();
		const auto address = server.url("/a.png");
		e.load(note("Text\n\n![x](" + address + ")\n"), {});
		QTest::qWait(150);
		QCOMPARE(served, 0);
		QVERIFY(e.picture(address).isNull());
		QVERIFY(e.html(false).contains("<a href=\"" + address));
		auto& images = RemoteImages::instance();
		prefer([](Preferences& p) { p.remoteImages = true; });
		QTRY_VERIFY(!e.picture(address).isNull());
		QCOMPARE(served, 1);
		QTRY_VERIFY(lineRect(e, 2).height() > 150);
		keep(window, "remote");
		// The export has the picture itself and still contacts nobody.
		QVERIFY(e.html(false).contains("src=\"data:image/png;base64,"));
		QVERIFY(!e.html(false).contains("127.0.0.1"));
		PrintDocument doc(&window);
		e.preparePrint(doc);
		QVERIFY(doc.toHtml().contains("remote:"));
		const auto fetched = [&](const QString& path)
		{
			const auto wanted = server.url(path);
			(void)images.picture(wanted);
			return QTest::qWaitFor([&] { return !images.pending(); }) &&
				   !images.picture(wanted).isNull();
		};
		QVERIFY(fetched("/moved.png"));
		const int before = served;
		for (const auto bad : { "/file.png", "/text.png", "/none.png" })
			QVERIFY2(!fetched(bad), bad);
		QCOMPARE(served, before + 3);
		for (const auto& request : std::as_const(server.requests))
			QVERIFY(!request.toLower().contains("cookie:"));
		e.media->reload();
		QTRY_VERIFY(!e.picture(address).isNull());
		QCOMPARE(served, before + 4);
		QVERIFY(images.picture("ftp://127.0.0.1/a.png").isNull());
		QVERIFY(!images.pending());
		prefer([](Preferences& p) { p.remoteImages = false; });
		QVERIFY(e.picture(address).isNull());
		QTest::qWait(150);
		QCOMPARE(served, before + 4);
	}
	void requestLimits()
	{
		FakeServer server;
		server.answer = [](const QByteArray& path) -> FakeServer::Answer
		{ return { "200 OK", {}, QByteArray(5000, 'x'), path == "/slow" }; };
		const auto result = [&](const QString& path, network::Limits limits)
		{
			std::optional<network::Reply> reply;
			const std::unique_ptr<QObject> request(
			  network::get(server.url(path),
						   limits,
						   nullptr,
						   [&](const network::Reply& got) { reply = got; }));
			return QTest::qWaitFor([&] { return reply.has_value(); })
					 ? *reply
					 : network::Reply{ {}, "test timeout" };
		};
		QCOMPARE(result("/a", { 5000, 2000, true }).data.size(), 5000);
		QVERIFY(result("/a", { 4999, 2000, true }).error.contains("too large"));
		QVERIFY(result("/slow", { 5000, 200, true }).error.contains("too long"));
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
	MediaTests tests;
	return QTest::qExec(&tests, argc, argv);
}
#include "media_tests.moc"
