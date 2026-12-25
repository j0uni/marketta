#include "openwith.h"
#include <QApplication>
#include <QFileOpenEvent>
#include <QMessageBox>
#include <QSettings>

OpenRequests::OpenRequests(QObject& app)
{
	retry.setSingleShot(true);
	connect(&retry, &QTimer::timeout, this, &OpenRequests::deliver);
	app.installEventFilter(this);
}
void OpenRequests::begin(Window& first)
{
	root = &first;
	deliver();
}
bool OpenRequests::eventFilter(QObject* target, QEvent* event)
{
	if (event->type() != QEvent::FileOpen)
		return QObject::eventFilter(target, event);
	const auto path = static_cast<QFileOpenEvent*>(event)->file();
	if (path.isEmpty())
		return false;
	waiting.append(path);
	// Several files arrive one by one. Take them together.
	if (root)
		retry.start(0);
	return true;
}
void OpenRequests::deliver()
{
	if (!root || waiting.isEmpty())
		return;
	// A dialog belongs to the note that is open now, so finish that first.
	if (QApplication::activeModalWidget())
	{
		retry.start(200);
		return;
	}
	auto target = qobject_cast<Window*>(QApplication::activeWindow());
	if (!target && !root->isVisible())
		for (const auto widget : QApplication::topLevelWidgets())
			if (const auto window = qobject_cast<Window*>(widget);
				window && window->isVisible())
				target = window;
	const QPointer<Window> chosen = target ? target : root.data();
	if (chosen->isMinimized())
		chosen->showNormal();
	chosen->raise();
	chosen->activateWindow();
	// Reading may show an error, and more requests can arrive meanwhile.
	const auto paths = std::exchange(waiting, {});
	for (const auto& path : paths)
		if (chosen)
			chosen->openOutside(path);
}

MarkdownHandler& MarkdownHandler::instance()
{
	static MarkdownHandler handler = system();
	return handler;
}
#ifndef Q_OS_MACOS
MarkdownHandler MarkdownHandler::system()
{
	return { [] { return false; }, [] { return false; }, {} };
}
#endif

void Window::offerMarkdown()
{
	const auto& handler = MarkdownHandler::instance();
	const QString asked = "askedForMarkdown";
	if (QSettings().contains(asked) || !handler.available() || handler.chosen())
		return;
	// Once means once, whatever the answer is.
	QSettings().setValue(asked, true);
	QMessageBox box(this);
	box.setWindowTitle(tr("Markdown files"));
	box.setText(tr("Open Markdown files with Marketta?"));
	box.setInformativeText(
	  tr("A double click on a .md file will then open it here. You can also do "
		 "this later with File > Make Default for Markdown Files."));
	const auto use = box.addButton(tr("Use Marketta"), QMessageBox::AcceptRole);
	const auto later = box.addButton(tr("Not Now"), QMessageBox::RejectRole);
	box.setDefaultButton(use);
	box.setEscapeButton(later);
	box.exec();
	if (box.clickedButton() == use)
		useForMarkdown(false);
}
void Window::useForMarkdown(bool confirm)
{
	const auto finish = [w = QPointer(this), confirm](bool worked)
	{
		if (!w)
			return;
		if (!worked)
			w->error(
			  tr("The app for Markdown files did not change. In Finder, select a "
				 ".md file, choose File > Get Info, and set the app under Open "
				 "with."));
		else if (confirm)
			QMessageBox::information(
			  w,
			  tr("Markdown files"),
			  tr("Markdown files now open with Marketta."));
	};
	const auto& handler = MarkdownHandler::instance();
	if (handler.chosen())
		finish(true);
	else
		handler.choose(finish);
}
