// Keeps work safe: recovery copies, the session, and files that other
// programs change.
#include "encodings.h"
#include "preferences.h"
#include "recovery.h"
#include "window.h"
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <utility>

namespace
{
std::pair<qint64, QDateTime> stampOf(const QString& path)
{
	const QFileInfo info(path);
	return { info.exists() ? info.size() : -1, info.lastModified() };
}
} // namespace

Window& Window::root()
{
	auto window = this;
	while (auto owner = qobject_cast<Window*>(window->parentWidget()))
		window = owner;
	return *window;
}
QList<Editor*> Window::pages() const
{
	QList<Editor*> result;
	for (int i = 0; i < tabs->count(); ++i)
		result.append(static_cast<Editor*>(tabs->widget(i)));
	return result;
}

void Window::startRecovery(const QString& directory)
{
	recovery = std::make_shared<Recovery>(directory);
}
void Window::rescueNow()
{
	if (!recovery || !recovery->ready())
		return;
	for (const auto page : pages())
	{
		if (!page->document()->isModified())
		{
			if (std::exchange(page->rescued, -1) >= 0)
				recovery->remove(page->id);
			continue;
		}
		const int revision = page->document()->revision();
		if (page->rescued == revision)
			continue;
		page->rescued = revision;
		Draft draft;
		draft.id = page->id;
		draft.path = page->path;
		draft.name = page->name();
		draft.file = page->file();
		draft.base = Draft::digest(page->saved.original);
		draft.file.original.clear();
		draft.cursor = page->textCursor().position();
		draft.images = page->pending;
		draft.time = QDateTime::currentDateTime();
		recovery->save(std::move(draft));
	}
}
void Window::forgetDraft(const Editor& page)
{
	if (recovery)
		recovery->remove(page.id);
}
void Window::offerDrafts()
{
	if (!recovery)
		return;
	const auto drafts = recovery->abandoned();
	if (drafts.isEmpty())
		return;
	QStringList names;
	for (const auto& draft : drafts.first(qMin(qsizetype(10), drafts.size())))
		names.append(QStringLiteral("%1, %2").arg(
		  draft.name == "Untitled" ? tr("Untitled") : draft.name,
		  QLocale().toString(draft.time.toLocalTime(), QLocale::ShortFormat)));
	if (drafts.size() > names.size())
		names.append(
		  //: Last line of a list of notes
		  tr("and %n more", nullptr, int(drafts.size() - names.size())));
	QMessageBox box(this);
	box.setIcon(QMessageBox::Question);
	box.setWindowTitle(tr("Recover documents"));
	box.setText(tr("Marketta closed before these changes were saved."));
	box.setInformativeText(names.join('\n'));
	const auto recover = box.addButton(tr("Recover"), QMessageBox::AcceptRole);
	const auto later = box.addButton(tr("Not Now"), QMessageBox::RejectRole);
	const auto discard =
	  box.addButton(tr("Delete Changes"), QMessageBox::DestructiveRole);
	box.setDefaultButton(recover);
	box.setEscapeButton(later);
	box.exec();
	if (box.clickedButton() == recover)
		restoreDrafts(drafts);
	else if (box.clickedButton() == discard)
		for (const auto& draft : drafts)
			Recovery::forget(draft);
}
void Window::restoreDrafts(const QList<Draft>& drafts)
{
	for (const auto& draft : drafts)
	{
		Editor* target = nullptr;
		for (const auto page : pages())
			if (!draft.path.isEmpty() && page->path == draft.path &&
				!page->document()->isModified())
				target = page;
		if (!target)
		{
			TextFile file;
			const auto result = draft.path.isEmpty() ? FileResult{ Failure{} }
													 : readNote(draft.path);
			if (const auto disk = std::get_if<TextFile>(&result))
				file = *disk;
			addDocument(std::move(file), draft.path);
			target = &editor();
		}
		// Undo leads back to the version on disk.
		const auto disk = target->saved.original;
		target->pending = draft.images;
		target->replaceSource(draft.file.text);
		target->setEndings(draft.file.endings);
		target->saved.crlf = draft.file.crlf;
		target->saved.bom = draft.file.bom;
		target->saved.finalNewline = draft.file.finalNewline;
		target->saved.encoding = draft.file.encoding;
		if (draft.path.isEmpty())
			target->draftName =
			  draft.name == "Untitled" ? QString{} : draft.name;
		target->jump(draft.cursor);
		target->document()->setModified(true);
		if (!draft.path.isEmpty() && Draft::digest(disk) != draft.base)
		{
			// Another program changed the file as well. Ask before saving.
			target->saved.original = "\n" + disk;
			target->disk = QFileInfo::exists(draft.path)
							 ? Editor::Disk::Changed
							 : Editor::Disk::Missing;
		}
	}
	// The old copies go only after this session has its own.
	rescueNow();
	if (!recovery || !recovery->ready())
		return;
	recovery->wait();
	for (const auto& draft : drafts)
		Recovery::forget(draft);
	syncView();
}

QJsonObject Window::session() const
{
	QJsonArray open;
	int current = 0;
	for (const auto page : pages())
	{
		if (page->path.isEmpty())
			continue;
		if (page == tabs->currentWidget())
			current = int(open.size());
		QJsonArray folds;
		for (const int line : page->foldedLines())
			folds.append(line);
		open.append(QJsonObject{
		  { "path", page->path },
		  { "cursor", page->textCursor().position() },
		  { "scroll",
			page->wantedScroll >= 0 ? page->wantedScroll
									: page->verticalScrollBar()->value() },
		  { "folds", folds },
		  { "preview", page->preview },
		  { "encoding", encodings::of(page->saved).id },
		  { "source", page->raw },
		  { "readOnly", page->isReadOnly() },
		});
	}
	QJsonArray children;
	for (const auto child : findChildren<Window*>(Qt::FindDirectChildrenOnly))
		if (child->isVisible())
			children.append(child->session());
	return { { "geometry", QString::fromLatin1(saveGeometry().toBase64()) },
			 { "tabs", open },
			 { "current", current },
			 { "folders", QJsonArray::fromStringList(browser->folders()) },
			 { "windows", children } };
}
void Window::restoreSession(const QJsonObject& state)
{
	QStringList places;
	for (const auto& place : state.value("folders").toArray())
		places.append(place.toString());
	browser->setFolders(places);
	QString front;
	QPointer<Editor> glance;
	const auto open = state.value("tabs").toArray();
	for (int i = 0; i < open.size(); ++i)
	{
		const auto entry = open.at(i).toObject();
		const auto path = entry.value("path").toString();
		// A file that is gone is not an error when nobody asked for it.
		if (!QFileInfo(path).isFile() ||
			std::holds_alternative<Failure>(readNote(path)))
			continue;
		openPath(path);
		auto& page = editor();
		if (const auto usual =
			  encodings::find(entry.value("encoding").toString()))
		{
			// The user may have chosen another encoding than the likely one.
			TextFile before;
			encodings::assign(before, *usual);
			auto again = readAgain(path, before);
			if (const auto note = std::get_if<TextFile>(&again);
				note && note->text != page.saved.text)
				page.load(std::move(*note), page.path);
		}
		if (entry.value("source").toBool())
			page.view(true, focused, centered);
		page.setReadOnly(entry.value("readOnly").toBool());
		QList<int> folds;
		for (const auto& line : entry.value("folds").toArray())
			folds.append(line.toInt());
		page.setFoldedLines(folds);
		page.jump(entry.value("cursor").toInt());
		page.wantedScroll = entry.value("scroll").toInt();
		if (entry.value("preview").toBool())
			glance = &page;
		if (i == state.value("current").toInt())
			front = path;
	}
	if (!front.isEmpty())
		openPath(front);
	if (glance && preferences().previewTabs)
		glance->preview = true;
	syncView();
	for (const auto& entry : state.value("windows").toArray())
	{
		const auto child = entry.toObject();
		auto& window = newWindow();
		window.restoreGeometry(QByteArray::fromBase64(
		  child.value("geometry").toString().toLatin1()));
		window.restoreSession(child);
	}
}
void Window::saveSession()
{
	auto& owner = root();
	if (!owner.isolated && owner.sessionReady)
		QSettings().setValue(
		  "session",
		  QJsonDocument(owner.session()).toJson(QJsonDocument::Compact));
}

void Window::buildNotice()
{
	notice->setObjectName("notice");
	auto layout = new QHBoxLayout(notice);
	layout->setContentsMargins(12, 5, 12, 5);
	noticeText = new QLabel(notice);
	noticeText->setWordWrap(true);
	layout->addWidget(noticeText, 1);
	noticeReload = new QPushButton(tr("Reload From Disk"), notice);
	layout->addWidget(noticeReload);
	auto keep = new QPushButton(tr("Keep My Version"), notice);
	layout->addWidget(keep);
	connect(noticeReload,
			&QPushButton::clicked,
			this,
			[this] { resolveDisk(editor(), true); });
	connect(keep,
			&QPushButton::clicked,
			this,
			[this] { resolveDisk(editor(), false); });
	notice->hide();
	watcher = new QFileSystemWatcher(this);
	diskTimer = new QTimer(this);
	diskTimer->setSingleShot(true);
	diskTimer->setInterval(200);
	connect(diskTimer, &QTimer::timeout, this, &Window::checkDisk);
	connect(watcher,
			&QFileSystemWatcher::fileChanged,
			diskTimer,
			[this] { diskTimer->start(); });
	connect(watcher,
			&QFileSystemWatcher::directoryChanged,
			diskTimer,
			[this] { diskTimer->start(); });
}
void Window::showNotice()
{
	const auto& page = editor();
	const bool missing = page.disk == Editor::Disk::Missing;
	noticeText->setText(
	  missing
		? tr("This file was moved or deleted. Save to write it again.")
		: tr(
			"Another program changed this file. Your version has changes that are not saved."));
	noticeReload->setVisible(!missing);
	notice->setVisible(page.disk != Editor::Disk::Same);
}
void Window::watch(Editor& page)
{
	page.stamp = stampOf(page.path);
	if (page.path.isEmpty() || !QFileInfo::exists(page.path))
		return;
	if (!watcher->files().contains(page.path))
		watcher->addPath(page.path);
	// Many programs replace a file, which ends the watch on the old one.
	const auto directory = QFileInfo(page.path).absolutePath();
	if (!watcher->directories().contains(directory))
		watcher->addPath(directory);
}
void Window::checkDisk()
{
	for (const auto page : pages())
	{
		if (page->path.isEmpty() || stampOf(page->path) == page->stamp)
			continue;
		watch(*page);
		auto result = readAgain(page->path, page->saved);
		const auto disk = std::get_if<TextFile>(&result);
		if (!disk)
		{
			page->disk = Editor::Disk::Missing;
			// Closing the tab must offer to save what may be the last copy.
			page->document()->setModified(true);
		}
		else if (disk->original == page->saved.original)
			page->disk = Editor::Disk::Same;
		else if (page->document()->isModified())
			page->disk = Editor::Disk::Changed;
		else
			adopt(*page, std::move(*disk));
	}
	showNotice();
}
void Window::adopt(Editor& page, TextFile disk)
{
	page.replaceSource(disk.text);
	page.setEndings(disk.endings);
	page.saved = std::move(disk);
	page.disk = Editor::Disk::Same;
	page.document()->setModified(false);
	watch(page);
	if (&page == tabs->currentWidget())
		syncView();
}
void Window::resolveDisk(Editor& page, bool reload)
{
	auto result = readAgain(page.path, page.saved);
	const auto disk = std::get_if<TextFile>(&result);
	if (disk && reload)
		adopt(page, std::move(*disk));
	else if (disk)
		// The user has seen the conflict, so saving may replace this version.
		page.saved.original = disk->original;
	page.disk = Editor::Disk::Same;
	showNotice();
}
