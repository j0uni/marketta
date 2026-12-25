#include "encodings.h"
#include "fileactions.h"
#include "structure.h"
#include "preferencewindow.h"
#include "fileui.h"
#include "log.h"
#include "preferences.h"
#include "window.h"
#include <QApplication>
#include <QBuffer>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPdfWriter>
#include <QPrintDialog>
#include <QPrinter>
#include <QProgressDialog>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QUrl>
#include <utility>

namespace
{
class TablePicker final : public QWidget
{
  public:
	TablePicker(QWidget* parent, QSpinBox* columns, QSpinBox* rows)
	  : QWidget(parent)
	  , cols(columns)
	  , lines(rows)
	{
		setFixedSize(6 * 24, 10 * 24);
		setMouseTracking(true);
		setAccessibleName(tr("Table size grid"));
		connect(cols,
				&QSpinBox::valueChanged,
				this,
				qOverload<>(&TablePicker::update));
		connect(lines,
				&QSpinBox::valueChanged,
				this,
				qOverload<>(&TablePicker::update));
	}

  protected:
	void mouseMoveEvent(QMouseEvent* event) override
	{
		if (!cols || !lines || !rect().contains(event->position().toPoint()))
			return;
		cols->setValue(int(event->position().x() / 24) + 1);
		lines->setValue(int(event->position().y() / 24) + 1);
	}
	void mousePressEvent(QMouseEvent* event) override
	{
		if (event->button() != Qt::LeftButton)
			return;
		mouseMoveEvent(event);
		if (auto dialog = qobject_cast<QDialog*>(window()))
			dialog->accept();
	}
	void paintEvent(QPaintEvent*) override
	{
		if (!cols || !lines)
			return;
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		for (int y = 0; y < 10; ++y)
			for (int x = 0; x < 6; ++x)
			{
				const bool chosen = x < cols->value() && y < lines->value();
				const auto& look = chrome::theme(*this);
				p.setPen(chosen ? look.accent : look.border);
				p.setBrush(chosen ? look.active : look.paper);
				p.drawRoundedRect(QRectF(24 * x + 2, 24 * y + 2, 20, 20), 2, 2);
			}
	}

  private:
	QPointer<QSpinBox> cols, lines;
};

QString noteFilter()
{
	return fileFilter("Markdown", "*.md *.markdown *.mdown *.mdx *.txt", true);
}
} // namespace
QString fileFilter(const QString& name, const QString& patterns, bool others)
{
	return name + " (" + patterns + ")" +
		   (others ? ";;" + tr("All files") + " (*)" : QString{});
}
std::optional<QString> destination(QWidget* owner,
								   const QString& title,
								   const QString& initial,
								   const QString& filter,
								   const QString& suffix)
{
	QFileDialog picker(owner, title, QFileInfo(initial).absolutePath(), filter);
	picker.setAcceptMode(QFileDialog::AcceptSave);
	picker.setDefaultSuffix(suffix);
	picker.selectFile(QFileInfo(initial).fileName());
	if (picker.exec() != QDialog::Accepted || picker.selectedFiles().isEmpty())
		return std::nullopt;
	const auto selected = picker.selectedFiles().first();
	if (selected.isEmpty())
		return std::nullopt;
	return selected;
}
QString absoluteName(const QString& path)
{
	const QFileInfo info(path);
	const auto canonical = info.canonicalFilePath();
	return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}
void Window::addDocument(TextFile note, const QString& path, bool sample)
{
	auto page = new Editor(tabs);
	page->load(std::move(note), path, sample);
	page->apply(theme(), zoomFactor);
	saveLater(*page);
	connect(page,
			&Editor::textChanged,
			this,
			[w = QPointer(this)]
			{
				if (!w)
					return;
				w->refresh->start(115);
				if (w->recovery && !w->rescue->isActive())
					w->rescue->start();
			});
	connect(page, &Editor::cursorPositionChanged, this, &Window::activeHeading);
	connect(page,
			&Editor::selectionChanged,
			this,
			[w = QPointer(this)]
			{
				if (w)
					w->refresh->start(50);
			});
	connect(page->document(),
			&QTextDocument::modificationChanged,
			this,
			[w = QPointer(this), page = QPointer(page)](bool modified)
			{
				if (!w)
					return;
				if (modified && page)
					w->keepTab(*page);
				w->syncTitle();
				if (!modified)
					w->rescueNow();
			});
	watch(*page);
	connect(page, &Editor::fileDropped, this, &Window::openPath);
	connect(page, &Editor::problem, this, &Window::error);
	connect(page, &Editor::linkRequested, this, &Window::followLink);
	connect(page,
			&Editor::tableMenu,
			this,
			[w = QPointer(this)](QPoint at)
			{
				if (!w)
					return;
				auto menu = new QMenu(w);
				menu->setAttribute(Qt::WA_DeleteOnClose);
				w->fillContextMenu(*menu);
				menu->addMenu(w->table);
				menu->popup(at);
			});
	connect(page,
			&Editor::contextMenu,
			this,
			[w = QPointer(this)](QMenu* menu)
			{
				if (!w)
					return;
				menu->clear();
				w->fillContextMenu(*menu);
			});
	connect(page,
			&Editor::blockMenu,
			this,
			[w = QPointer(this)](QPoint at)
			{
				if (w)
					w->blockMenu->popup(at);
			});
	connect(page, &Editor::tableWanted, this, &Window::tableDialog);
	const bool reuse =
	  tabs->count() == 1 && !editor().document()->isModified() &&
	  (editor().example ||
	   (editor().path.isEmpty() && editor().draftName.isEmpty() &&
		editor().toPlainText().isEmpty()));
	auto previous =
	  reuse ? QPointer(tabs->currentWidget()) : QPointer<QWidget>{};
	tabs->addTab(page, page->title());
	tabs->setCurrentWidget(page);
	if (previous)
	{
		tabs->removeTab(tabs->indexOf(previous));
		previous->deleteLater();
	}
	syncView();
	// Before it is shown, a page is too small to have the right position.
	page->verticalScrollBar()->setValue(0);
}
void Window::newDocument()
{
	addDocument(blankNote(), {});
}
Window& Window::newWindow()
{
	auto child = new Window(isolated, std::ref(*this));
	child->setAttribute(Qt::WA_DeleteOnClose);
	child->show();
	return *child;
}
void Window::showExample()
{
	for (int i = 0; i < tabs->count(); ++i)
		if (static_cast<Editor*>(tabs->widget(i))->example)
		{
			tabs->setCurrentIndex(i);
			return;
		}
	TextFile note;
	note.text = md::example();
	addDocument(std::move(note), {}, true);
}
void Window::chooseFile()
{
	const auto path = QFileDialog::getOpenFileName(
	  this, tr("Open document"), folder, noteFilter());
	openOutside(path);
}
void Window::chooseFolder(bool add)
{
	const auto path = QFileDialog::getExistingDirectory(
	  this, add ? tr("Add folder") : tr("Open folder"), folder);
	if (path.isEmpty())
		return;
	if (add)
		addFolder(path);
	else
		openOutside(path);
}
void Window::openFolder(const QString& path)
{
	if (!QFileInfo(path).isDir())
	{
		error(tr("This folder is unavailable."));
		return;
	}
	browser->setFolders({ absoluteName(path) });
	selectPane(Pane::Tree);
}
void Window::addFolder(const QString& path)
{
	if (!QFileInfo(path).isDir())
	{
		error(tr("This folder is unavailable."));
		return;
	}
	browser->setFolders(browser->folders() << absoluteName(path));
	selectPane(Pane::Tree);
}
void Window::syncFolders()
{
	const auto all = browser->folders();
	folder = all.value(0);
	const auto label = all.isEmpty() ? " " + tr("Open Folder…")
					   : all.size() == 1
						 ? QDir(folder).dirName()
						 : tr("%n folder(s)", nullptr, int(all.size()));
	folderButton->setText(
	  fontMetrics().elidedText(label, Qt::ElideMiddle, 125));
	folderButton->setToolTip(all.isEmpty() ? tr("Open folder")
										   : all.join('\n'));
	if (all.isEmpty() && pane == Pane::Tree)
		selectPane(Pane::Files);
	if (pane == Pane::Search)
		searchPane->restart();
	sessionTimer->start();
}
void Window::relocate(const QString& from, const QString& to)
{
	auto& first = root();
	QList<Window*> windows = first.findChildren<Window*>();
	windows.append(&first);
	for (const auto window : windows)
	{
		for (const auto page : window->pages())
			if (const auto path = fileactions::relocated(page->path, from, to))
			{
				page->path = *path;
				window->watch(*page);
			}
		for (auto& path : window->recent)
			path = fileactions::relocated(path, from, to).value_or(path);
		window->syncTitle();
		window->refreshFiles();
	}
	if (!isolated)
		QSettings().setValue("recent", recent);
	sessionTimer->start();
}
void Window::leaveTrashed(const QString& path)
{
	auto& first = root();
	QList<Window*> windows = first.findChildren<Window*>();
	windows.append(&first);
	for (const auto window : windows)
	{
		window->recent.removeIf(
		  [&](const QString& entry)
		  { return fileactions::relocated(entry, path, {}).has_value(); });
		for (const auto page : window->pages())
		{
			// Unsaved changes stay open, with a notice from checkDisk.
			if (!fileactions::relocated(page->path, path, {}) ||
				page->document()->isModified())
				continue;
			// An empty note takes the place of the last tab.
			if (window->tabs->count() == 1)
				window->newDocument();
			if (const int index = window->tabs->indexOf(page); index >= 0)
				window->closeTab(index);
		}
		window->checkDisk();
	}
	if (!isolated)
		QSettings().setValue("recent", recent);
}
void Window::openPath(const QString& path)
{
	if (path.isEmpty())
		return;
	if (QFileInfo(path).isDir())
	{
		openFolder(path);
		return;
	}
	const auto name = absoluteName(path);
	for (int i = 0; i < tabs->count(); ++i)
	{
		if (static_cast<Editor*>(tabs->widget(i))->path == name)
		{
			tabs->setCurrentIndex(i);
			keepTab(editor());
			editor().setFocus();
			return;
		}
	}
	auto result = readNote(name);
	if (auto issue = std::get_if<Failure>(&result))
	{
		error(issue->reason);
		return;
	}
	rememberFile(name);
	addDocument(std::get<TextFile>(std::move(result)), name);
	qCDebug(activity).noquote()
	  << "Opened" << name << "as" << encodings::of(editor().saved).label;
	if (preferences().openMode == "read")
		setReadOnly(true);
}
void Window::rememberFile(const QString& path)
{
	recent.removeAll(path);
	recent.prepend(path);
	while (recent.size() > 15)
		recent.removeLast();
	if (!isolated)
		QSettings().setValue("recent", recent);
}
void Window::recentMenu()
{
	recentItems->clear();
	for (const auto& path : recent)
	{
		auto a = action(recentItems,
						Label::name(QFileInfo(path).fileName()),
						{},
						[path](Window& w) { w.openOutside(path); });
		a->setToolTip(path);
	}
	recentItems->addSeparator();
	action(recentItems, QT_TR_NOOP("Clear Menu"), {}, &Window::clearRecent);
}
void Window::clearRecent()
{
	recent.clear();
	if (!isolated)
		QSettings().remove("recent");
	refreshFiles();
}
void Window::refreshFiles()
{
	if (pane != Pane::Files || !tabs->currentWidget())
		return;
	list->clear();
	const auto search = filter->text().trimmed();
	QStringList seen;
	for (int i = 0; i < tabs->count(); ++i)
	{
		const auto page = static_cast<Editor*>(tabs->widget(i));
		seen.append(page->path);
		if (!page->title().contains(search, Qt::CaseInsensitive))
			continue;
		auto item = new QListWidgetItem(
		  symbol(Icon::Page, theme().muted), page->title(), list);
		item->setData(Qt::UserRole + 1, i);
		if (i == tabs->currentIndex())
			list->setCurrentItem(item);
	}
	QStringList candidates = recent;
	auto places = browser->folders();
	if (places.isEmpty() && !editor().path.isEmpty())
		places.append(QFileInfo(editor().path).absolutePath());
	constexpr int limit = 3000;
	for (const auto& place : std::as_const(places))
		for (const auto& file : QDir(place).entryInfoList(
			   { "*.md", "*.markdown", "*.mdown", "*.mdx", "*.txt" },
			   QDir::Files | QDir::Readable,
			   QDir::Name))
			if (candidates.size() < limit)
				candidates.append(file.absoluteFilePath());
	candidates.removeDuplicates();
	for (const auto& path : candidates)
	{
		if (seen.contains(path))
			continue;
		const QFileInfo file(path);
		if (!file.fileName().contains(search, Qt::CaseInsensitive))
			continue;
		auto item = new QListWidgetItem(
		  symbol(Icon::Page, theme().muted), file.fileName(), list);
		item->setToolTip(path);
		item->setData(Qt::UserRole, path);
	}
}
void Window::followLink(const QUrl& link)
{
	if (link.isRelative() && link.path().isEmpty() && link.hasFragment())
	{
		const int at = md::anchorPosition(
		  editor().source(), link.fragment(QUrl::FullyDecoded));
		if (at >= 0)
			editor().jump(at);
	}
	else if (link.scheme() == "https" || link.scheme() == "http" ||
			 link.scheme() == "mailto")
	{
		if (QMessageBox::question(this,
								  tr("Open external link"),
								  tr("Open in the default application?\n%1")
									.arg(link.toDisplayString())) ==
			QMessageBox::Yes)
			if (!QDesktopServices::openUrl(link))
				error(tr("Could not open the link."));
	}
	else if (link.isRelative() && !editor().path.isEmpty() &&
			 link.host().isEmpty())
		openPath(
		  QFileInfo(editor().path).absoluteDir().absoluteFilePath(link.path()));
}
void Window::error(const QString& message)
{
	if (isolated)
	{
		qWarning().noquote() << message;
		return;
	}
	QMessageBox::warning(this, "Marketta", message);
}
void Window::save()
{
	write(editor(), false);
}
void Window::saveAs()
{
	write(editor(), true);
}
bool Window::write(Editor& page, bool choose, bool automatic)
{
	auto path = page.path;
	if (!choose && !automatic && path.isEmpty() && !page.intended.isEmpty() &&
		!QFileInfo::exists(page.intended) &&
		QFileInfo(QFileInfo(page.intended).absolutePath()).isDir())
		path = page.intended;
	else if (choose || path.isEmpty())
	{
		if (automatic)
			return false;
		const auto start = path.isEmpty()
							 ? QDir(folder).filePath(page.draftName.isEmpty()
													   ? page.title() + ".md"
													   : page.draftName)
							 : path;
		auto target =
		  destination(this, tr("Save document"), start, noteFilter(), "md");
		if (!target)
			return false;
		path = absoluteName(*target);
	}
	for (int i = 0; i < tabs->count(); ++i)
	{
		const auto other = static_cast<Editor*>(tabs->widget(i));
		if (other != &page && other->path == path)
		{
			error(tr("This document is already open in another tab."));
			return false;
		}
	}
	if (path == page.path)
	{
		const auto disk = readAgain(path, page.saved);
		const auto diskText = std::get_if<TextFile>(&disk);
		if (!diskText || diskText->original != page.saved.original)
		{
			if (automatic)
			{
				page.disk = QFileInfo::exists(path) ? Editor::Disk::Changed
													: Editor::Disk::Missing;
				showNotice();
				return false;
			}
			if (
			  QMessageBox::warning(
				this,
				tr("File changed"),
				tr(
				  "This file changed on disk or was moved. Overwrite it with the editor contents?"),
				QMessageBox::Save | QMessageBox::Cancel,
				QMessageBox::Cancel) != QMessageBox::Save)
				return false;
		}
	}
	if (!page.pending.isEmpty() && !page.storePending(path))
		return false;
	page.trimCode();
	auto next = page.file();
	fitTrailingLines(next);
	if (!next.encodable())
	{
		if (
		  automatic ||
		  QMessageBox::question(
			this,
			tr("Change encoding"),
			tr(
			  "The encoding of this file has no code for some of the characters you added. Save the file as UTF-8?"),
			QMessageBox::Save | QMessageBox::Cancel,
			QMessageBox::Cancel) != QMessageBox::Save)
			return false;
		encodings::assign(next, encodings::available().first());
	}
	const auto entered = next.text;
	if (page.example && next.text.contains("](coastal-trail.png)"))
	{
		const auto imagePath =
		  QFileInfo(path).absoluteDir().filePath("coastal-trail.png");
		QByteArray bytes;
		QBuffer image(&bytes);
		if (!image.open(QIODevice::WriteOnly) ||
			!coastline().save(&image, "PNG"))
		{
			error(tr("Could not encode the illustration."));
			return false;
		}
		if (
		  !QFileInfo::exists(imagePath) &&
		  QMessageBox::question(
			this,
			tr("Save sample picture"),
			tr(
			  "Save the illustration beside this document as coastal-trail.png?")) ==
			QMessageBox::Yes)
		{
			QFile target(imagePath);
			if (!target.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
				target.write(bytes) != bytes.size() || !target.flush())
			{
				error(tr("Could not save the illustration."));
				return false;
			}
		}
		else
		{
			next.text.replace("](coastal-trail.png)",
							  "](data:image/png;base64," +
								QString::fromLatin1(bytes.toBase64()) + ")");
		}
	}
	next.original = next.encoded();
	if (auto failure = writeBytes(path, next.original))
	{
		error(failure->reason);
		return false;
	}
	if (next.text != entered)
		page.load(std::move(next), path);
	else
	{
		page.path = path;
		page.saved = std::move(next);
		page.example = false;
		page.document()->setModified(false);
	}
	page.disk = Editor::Disk::Same;
	qCDebug(activity).noquote() << "Saved" << path;
	watch(page);
	showNotice();
	rememberFile(path);
	syncTitle();
	refreshFiles();
	sessionTimer->start();
	return true;
}
bool Window::allowClose(Editor& page)
{
	if (!page.document()->isModified())
		return true;
	const auto answer = QMessageBox::question(
	  this,
	  tr("Unsaved document"),
	  tr("Save changes to %1?").arg(page.title()),
	  QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
	  QMessageBox::Save);
	return answer == QMessageBox::Discard ||
		   (answer == QMessageBox::Save && write(page, false));
}
void Window::closeTab(int index)
{
	if (index < 0 || index >= tabs->count())
		return;
	if (tabs->count() == 1)
	{
		close();
		return;
	}
	auto page = static_cast<Editor*>(tabs->widget(index));
	if (!allowClose(*page))
		return;
	dropTab(*page);
	syncTitle();
	refreshFiles();
}
void Window::closeEvent(QCloseEvent* event)
{
	const bool first = !parentWidget();
	// Closing the first window closes the others, so look at them now.
	const auto state = first ? session() : QJsonObject{};
	for (auto child : findChildren<Window*>(Qt::FindDirectChildrenOnly))
	{
		if (child->isVisible() && !child->close())
		{
			event->ignore();
			return;
		}
	}
	for (int i = 0; i < tabs->count(); ++i)
		if (!allowClose(*static_cast<Editor*>(tabs->widget(i))))
		{
			event->ignore();
			return;
		}
	for (const auto page : pages())
		forgetDraft(*page);
	if (!isolated && first)
	{
		QSettings settings;
		if (std::exchange(sessionReady, false))
			settings.setValue(
			  "session", QJsonDocument(state).toJson(QJsonDocument::Compact));
		settings.setValue("sidebar", panelWanted);
		settings.setValue("sidebarWidth", panelWidth);
		settings.setValue("sidebarTab",
						  pane == Pane::Outline ? "outline" : "file-list");
		if (!isFullScreen())
			settings.setValue("geometry", saveGeometry());
		settings.setValue("focus", focused);
		settings.setValue("typewriter", centered);
	}
	if (preferenceWindow)
		preferenceWindow->close();
	event->accept();
}
bool Window::deferForDiagrams(const Operation& operation)
{
	auto& page = editor();
	page.requestExportDiagrams();
	if (!page.diagramsPending())
		return false;
	auto progress =
	  new QProgressDialog(tr("Drawing diagrams…"), tr("Cancel"), 0, 0, this);
	progress->setWindowModality(Qt::WindowModal);
	progress->setAttribute(Qt::WA_DeleteOnClose);
	auto timer = new QTimer(progress);
	connect(
	  progress, &QProgressDialog::canceled, progress, &QObject::deleteLater);
	connect(timer,
			&QTimer::timeout,
			progress,
			[this, progress, timer, target = QPointer(&page), operation]
			{
				if (!target || target != &editor() || progress->wasCanceled())
				{
					progress->deleteLater();
					return;
				}
				if (!target->diagramsPending())
				{
					timer->stop();
					progress->accept();
					operation(*this);
				}
			});
	timer->start(60);
	progress->show();
	return true;
}
void Window::setReadOnly(bool wanted)
{
	editor().setReadOnly(wanted);
	syncView();
}
void Window::chooseStyle()
{
	if (!Editor::exportStyle.isEmpty())
	{
		QMessageBox box(QMessageBox::Question,
						tr("Custom Style Sheet"),
						tr("Styled exports use your style sheet."),
						QMessageBox::Cancel,
						this);
		const auto other =
		  box.addButton(tr("Choose Another…"), QMessageBox::AcceptRole);
		const auto stop =
		  box.addButton(tr("Stop Using It"), QMessageBox::ResetRole);
		box.exec();
		if (box.clickedButton() == stop)
		{
			Editor::exportStyle.clear();
			if (!isolated)
				QSettings().remove("exportStyle");
		}
		if (box.clickedButton() != other)
			return;
	}
	const auto path = QFileDialog::getOpenFileName(
	  this, tr("Choose a style sheet"), folder, fileFilter("CSS", "*.css"));
	if (path.isEmpty())
		return;
	QFile file(path);
	constexpr qint64 limit = 256 * 1024;
	if (file.size() > limit || !file.open(QIODevice::ReadOnly))
	{
		error(tr("Choose a style sheet of at most 256 KB."));
		return;
	}
	Editor::exportStyle = QString::fromUtf8(file.readAll());
	// Keep the text, so exports still work when the file moves.
	if (!isolated)
		QSettings().setValue("exportStyle", Editor::exportStyle);
}
void Window::exportTo(Output type)
{
	if (type != Output::Text &&
		deferForDiagrams([type](Window& w) { w.exportTo(type); }))
		return;
	const auto job = exportJob();
	if (!job)
		return;
	auto& page = editor();
	const QString suffix = type == Output::Pdf	  ? "pdf"
						   : type == Output::Text ? "txt"
												  : "html";
	const auto dir =
	  page.path.isEmpty() ? QDir(folder) : QFileInfo(page.path).absoluteDir();
	const auto initial =
	  dir.filePath(QFileInfo(page.name()).completeBaseName() + "." + suffix);
	const auto target = destination(this,
									tr("Export"),
									initial,
									fileFilter(suffix.toUpper(), "*." + suffix),
									suffix);
	if (!target)
		return;
	const auto path = *target;
	for (int i = 0; i < tabs->count(); ++i)
		if (absoluteName(path) == static_cast<Editor*>(tabs->widget(i))->path)
		{
			error(tr("Choose a different file for the export."));
			return;
		}
	if (type == Output::Pdf)
	{
		QBuffer buffer;
		buffer.open(QIODevice::WriteOnly);
		{
			QPdfWriter pdf(&buffer);
			pdf.setResolution(96);
			if (!job->options.page().apply(pdf))
			{
				error(tr("The PDF page size or margins could not be applied."));
				return;
			}
			pdf.setTitle(job->title);
			if (!printNote(page, pdf, *job))
			{
				error(tr("The PDF could not be made."));
				return;
			}
		}
		if (buffer.size() < 100)
			error(tr("The PDF could not be saved."));
		else if (const auto issue = writeBytes(path, buffer.data()))
			error(issue->reason);
	}
	else
	{
		QByteArray bytes;
		if (type == Output::Text)
		{
			PrintDocument doc(this);
			page.preparePrint(doc, false);
			bytes = doc.toPlainText().toUtf8();
		}
		else
			bytes = page.html(type == Output::Html, *job).toUtf8();
		if (auto issue = writeBytes(path, bytes))
			error(issue->reason);
	}
}
void Window::print()
{
	if (deferForDiagrams(&Window::print))
		return;
	const auto job = exportJob();
	if (!job)
		return;
	QPrinter printer(QPrinter::HighResolution);
	const auto settings = job->options.page();
	// Without a choice the printer decides on the paper.
	if (!job->options.paper.isEmpty())
		printer.setPageSize(settings.pageSize());
	printer.setPageOrientation(settings.landscape ? QPageLayout::Landscape
												  : QPageLayout::Portrait);
	if (!printer.setPageMargins(settings.marginsPt(), QPageLayout::Point))
		qWarning("Using the printer's own margins.");
	QPrintDialog dialog(&printer, this);
	if (dialog.exec() != QDialog::Accepted)
		return;
	printer.setDocName(job->title);
	if (!printNote(editor(), printer, *job))
		error(tr("The document could not be printed."));
}
void Window::insertLink()
{
	auto& page = editor();
	if (page.isReadOnly())
		return;
	const auto url =
	  QInputDialog::getText(this, tr("Insert link"), tr("Address or #heading"));
	if (url.isEmpty())
		return;
	auto c = page.textCursor();
	QString label = c.selectedText();
	if (label.isEmpty())
		label = url;
	c.insertText("[" + label + "](" + url + ")");
}
void Window::tableDialog()
{
	if (editor().isReadOnly())
		return;
	QDialog panelDialog(this);
	panelDialog.setWindowTitle(tr("Insert table"));
	auto layout = new QFormLayout(&panelDialog);
	auto columns = new QSpinBox(&panelDialog);
	auto rows = new QSpinBox(&panelDialog);
	columns->setRange(1, md::maxTableColumns);
	columns->setValue(3);
	rows->setRange(1, Editor::maxTableRows);
	rows->setValue(2);
	auto grid = new TablePicker(&panelDialog, columns, rows);
	layout->addRow(grid);
	layout->setAlignment(grid, Qt::AlignCenter);
	layout->addRow(tr("Columns"), columns);
	layout->addRow(tr("Body rows"), rows);
	auto buttons = new QDialogButtonBox(
	  QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &panelDialog);
	layout->addRow(buttons);
	connect(
	  buttons, &QDialogButtonBox::accepted, &panelDialog, &QDialog::accept);
	connect(
	  buttons, &QDialogButtonBox::rejected, &panelDialog, &QDialog::reject);
	if (panelDialog.exec() == QDialog::Accepted)
		editor().insertTable(rows->value(), columns->value());
}
