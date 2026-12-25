// What happens to notes as files: names, places, encodings, conversion, where
// they open and what a start brings back.
#include "encodings.h"
#include "fileactions.h"
#include "fileui.h"
#include "pandoc.h"
#include "picker.h"
#include "preferences.h"
#include "reveal.h"
#include "window.h"
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMessageBox>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <memory>
#include <utility>

namespace
{
void change(const std::function<void(Preferences&)>& edit, bool persist)
{
	auto next = preferences();
	edit(next);
	PreferenceStore::instance().set(next, persist);
}
} // namespace

TextFile Window::blankNote()
{
	TextFile note;
	if (const auto choice = encodings::find(preferences().defaultEncoding))
		encodings::assign(note, *choice);
	note.crlf = preferences().defaultLineEnding == "crlf";
	return note;
}
void Window::fitTrailingLines(TextFile& note)
{
	const int wanted = preferences().trailingNewline;
	if (wanted != 0 && wanted != 1)
		return;
	auto size = note.text.size();
	while (size > 0 && note.text.at(size - 1) == '\n')
		--size;
	note.text.truncate(size);
	note.finalNewline = wanted == 1 && size > 0;
}

void Window::buildFileItems(QMenu& file)
{
	action(&file,
		   QT_TR_NOOP("Rename…"),
		   {},
		   [](Window& w) { w.renameNote(w.editor()); });
	action(&file, QT_TR_NOOP("Move To…"), {}, &Window::moveNote);
	action(&file,
		   QT_TR_NOOP("Copy Path"),
		   {},
		   [](Window& w)
		   {
			   if (!w.editor().path.isEmpty())
				   QApplication::clipboard()->setText(
					 QDir::toNativeSeparators(w.editor().path));
		   });
	action(&file,
		   QT_TR_NOOP("Show in File Manager"),
		   {},
		   [](Window& w)
		   {
			   if (!w.editor().path.isEmpty())
				   revealInFileManager(w.editor().path);
		   });
	action(&file,
		   QT_TR_NOOP("Show in Sidebar"),
		   {},
		   [](Window& w) { w.showInSidebar(w.editor().path); });
	file.addSeparator();
	action(&file,
		   QT_TR_NOOP("Reopen with Encoding…"),
		   {},
		   [](Window& w) { w.chooseEncoding(false); });
	action(&file,
		   QT_TR_NOOP("Save with Encoding…"),
		   {},
		   [](Window& w) { w.chooseEncoding(true); });
	file.addSeparator();
	pandocItems.append(action(
	  &file, QT_TR_NOOP("Import…"), {}, [](Window& w) { w.importNote(); }));
	auto targets = submenu(&file, QT_TR_NOOP("Convert with Pandoc"));
	for (const auto& format : pandoc::formats())
		action(targets,
			   Label::name(format.label + "…"),
			   {},
			   [format](Window& w) { w.convertNote(format); });
	pandocItems.append(targets->menuAction());
	connect(&file, &QMenu::aboutToShow, this, &Window::applyPandoc);
}
void Window::buildViewItems()
{
	auto sorting = submenu(viewMenu, QT_TR_NOOP("Sort Files"));
	auto group = new QActionGroup(this);
	for (const auto& [label, name] :
		 { std::pair{ QT_TR_NOOP("By Name"), "title" },
		   std::pair{ QT_TR_NOOP("By Date Created"), "created" },
		   std::pair{ QT_TR_NOOP("By Date Modified"), "modified" } })
	{
		auto item = action(
		  sorting,
		  label,
		  {},
		  [key = QString(name)](Window& w)
		  { change([&](Preferences& p) { p.sortBy = key; }, !w.isolated); });
		item->setCheckable(true);
		item->setData(name);
		group->addAction(item);
		sortActions.append(item);
	}
	sorting->addSeparator();
	auto down = action(sorting,
					   QT_TR_NOOP("Descending"),
					   {},
					   [](Window& w)
					   {
						   change([](Preferences& p)
								  { p.sortDescending = !p.sortDescending; },
								  !w.isolated);
					   });
	down->setCheckable(true);
	down->setData("down");
	sortActions.append(down);
	tabBarAction =
	  action(viewMenu,
			 QT_TR_NOOP("Show Tab Bar"),
			 {},
			 [](Window& w)
			 {
				 change([&](Preferences& p)
						{ p.showTabBar = w.tabBarAction->isChecked(); },
						!w.isolated);
			 });
	tabBarAction->setCheckable(true);
	viewMenu->addSeparator();
	action(viewMenu, QT_TR_NOOP("Expand Outline"), {}, &Window::expandOutline);
	action(
	  viewMenu, QT_TR_NOOP("Collapse Outline"), {}, &Window::collapseOutline);
	outlineSideAction =
	  action(viewMenu,
			 QT_TR_NOOP("Outline on the Right"),
			 {},
			 [](Window& w)
			 {
				 const bool right = w.outlineSideAction->isChecked();
				 change([&](Preferences& p)
						{ p.outlineSide = right ? "right" : "left"; },
						!w.isolated);
			 });
	outlineSideAction->setCheckable(true);
}
void Window::applyPandoc()
{
	const bool usable = preferences().pandoc && !pandoc::program().isEmpty();
	for (const auto& item : std::as_const(pandocItems))
	{
		item->setVisible(usable);
		item->setEnabled(usable);
		if (const auto menu = item->menu())
			for (const auto entry : menu->actions())
				entry->setEnabled(usable);
	}
}
void Window::applyFilePreferences(const Preferences& before)
{
	const auto& p = preferences();
	applyTabBar();
	applyOutline();
	applyPandoc();
	tabBarAction->setChecked(p.showTabBar);
	outlineSideAction->setChecked(p.outlineSide == "right");
	resumeAction->setChecked(p.startUp == "restore");
	for (const auto& item : std::as_const(sortActions))
		item->setChecked(item->data() == "down" ? p.sortDescending
												: item->data() == p.sortBy);
	if (p.sortBy != before.sortBy || p.sortDescending != before.sortDescending ||
		p.treeExclusions != before.treeExclusions)
		browser->refresh();
	titlePane();
	revealActive();
}

void Window::revealActive()
{
	if (pane == Pane::Tree && preferences().revealInSidebar &&
		!editor().path.isEmpty())
		browser->reveal(editor().path);
}
void Window::showInSidebar(const QString& path)
{
	if (path.isEmpty())
		return;
	if (browser->folders().isEmpty())
		addFolder(QFileInfo(path).absolutePath());
	else
		selectPane(Pane::Tree);
	if (!browser->reveal(path))
		error(tr("This note is not in the folders of this window."));
}
void Window::renameNote(Editor& page)
{
	if (page.path.isEmpty())
	{
		write(page, true);
		return;
	}
	bool ok = false;
	const auto before = QFileInfo(page.path).fileName();
	const auto name =
	  QInputDialog::getText(
		this, tr("Rename"), tr("Name"), QLineEdit::Normal, before, &ok)
		.trimmed();
	if (ok && !name.isEmpty() && name != before)
		follow(page.path, fileactions::rename(page.path, name));
}
void Window::moveNote()
{
	auto& page = editor();
	if (page.path.isEmpty())
	{
		write(page, true);
		return;
	}
	const auto place = QFileDialog::getExistingDirectory(
	  this, tr("Move to folder"), QFileInfo(page.path).absolutePath());
	if (!place.isEmpty())
		follow(page.path, fileactions::move(page.path, place));
}
void Window::follow(const QString& from,
					const std::variant<QString, Failure>& result)
{
	if (const auto failure = std::get_if<Failure>(&result))
	{
		error(failure->reason);
		return;
	}
	const auto& to = std::get<QString>(result);
	if (to == from)
		return;
	relocate(from, to);
	browser->reload(QFileInfo(from).absolutePath());
	browser->reload(QFileInfo(to).absolutePath());
}

void Window::chooseEncoding(bool save)
{
	if (!save && editor().path.isEmpty())
	{
		error(tr("This note has no file yet."));
		return;
	}
	const auto current = encodings::of(editor().saved).id;
	QList<Picker::Item> items;
	for (const auto& choice : encodings::available())
		items.append({ encodings::title(choice).shown,
					   choice.id == current ? tr("In use") : QString{},
					   [w = QPointer(this), id = choice.id, save]
					   {
						   if (!w)
							   return;
						   if (save)
							   w->saveEncoded(id);
						   else
							   w->reopen(id);
					   },
					   choice.label });
	(new Picker(this,
				save ? tr("Save with encoding") : tr("Reopen with encoding"),
				std::move(items)))
	  ->show();
}
bool Window::reopen(const QString& encoding)
{
	auto& page = editor();
	if (page.path.isEmpty())
		return false;
	auto result = readNote(page.path, encoding);
	if (const auto failure = std::get_if<Failure>(&result))
	{
		error(failure->reason);
		return false;
	}
	if (page.document()->isModified() &&
		QMessageBox::question(
		  this,
		  tr("Reopen document"),
		  tr("Reopen %1 and lose the changes that are not saved?")
			.arg(page.title()),
		  QMessageBox::Discard | QMessageBox::Cancel,
		  QMessageBox::Cancel) != QMessageBox::Discard)
		return false;
	const auto path = page.path;
	page.load(std::get<TextFile>(std::move(result)), path);
	page.disk = Editor::Disk::Same;
	watch(page);
	rescueNow();
	syncView();
	return true;
}
bool Window::saveEncoded(const QString& encoding)
{
	const auto choice = encodings::find(encoding);
	if (!choice)
		return false;
	auto& page = editor();
	auto wanted = page.file();
	encodings::assign(wanted, *choice);
	if (!wanted.encodable())
	{
		error(tr(
		  "This encoding has no code for some of the characters in the note."));
		return false;
	}
	const auto before = page.saved;
	encodings::assign(page.saved, *choice);
	if (write(page, false))
		return true;
	page.saved.encoding = before.encoding;
	page.saved.codec = before.codec;
	page.saved.bom = before.bom;
	return false;
}

void Window::openOutside(const QString& path)
{
	if (path.isEmpty())
		return;
	const bool folderPath = QFileInfo(path).isDir();
	const auto name = absoluteName(path);
	const auto& page = editor();
	const bool blank = tabs->count() == 1 && page.path.isEmpty() &&
					   page.draftName.isEmpty() &&
					   !page.document()->isModified() &&
					   page.document()->isEmpty();
	bool elsewhere = folderPath ? preferences().foldersInNewWindow &&
									!browser->folders().isEmpty()
								: preferences().filesInNewWindow && !blank;
	for (const auto open : pages())
		if (open->path == name)
			elsewhere = false;
	if (!elsewhere)
	{
		openPath(path);
		return;
	}
	if (!folderPath)
	{
		const auto result = readNote(name);
		if (const auto failure = std::get_if<Failure>(&result))
		{
			error(failure->reason);
			return;
		}
	}
	newWindow().openPath(path);
	if (!folderPath)
		rememberFile(name);
}
void Window::openNamed(const QString& path)
{
	if (QFileInfo::exists(path))
	{
		openOutside(path);
		return;
	}
	const auto name = QFileInfo(path).absoluteFilePath();
	for (const auto page : pages())
		if (page->intended == name)
			return;
	addDocument(blankNote(), {});
	auto& page = editor();
	page.draftName = QFileInfo(name).fileName();
	page.intended = name;
	syncTitle();
}
void Window::startUp()
{
	if (isolated)
		return;
	startUp(QJsonDocument::fromJson(QSettings().value("session").toByteArray())
			  .object());
}
void Window::startUp(const QJsonObject& last)
{
	const auto& wanted = preferences().startUp;
	if (wanted == "restore")
		restoreSession(last);
	else if (wanted == "folder")
	{
		if (QFileInfo(preferences().startFolder).isDir())
			openFolder(preferences().startFolder);
	}
	else if (wanted == "lastFolder")
	{
		QStringList places;
		for (const auto& place : last.value("folders").toArray())
			places.append(place.toString());
		browser->setFolders(places);
		if (!browser->folders().isEmpty())
			selectPane(Pane::Tree);
	}
}
void Window::placeScroll(Editor& page)
{
	if (page.wantedScroll < 0)
		return;
	// The height is known once the page has been laid out in the window.
	QTimer::singleShot(
	  0,
	  &page,
	  [this, &page]
	  {
		  if (page.wantedScroll < 0 || !page.isVisible())
			  return;
		  const int wanted = std::exchange(page.wantedScroll, -1);
		  page.verticalScrollBar()->setValue(wanted);
		  sessionTimer->start();
	  });
}

void Window::importNote(const QString& chosen)
{
	const auto path =
	  chosen.isEmpty()
		? QFileDialog::getOpenFileName(
			this,
			tr("Import document"),
			folder,
			fileFilter(tr("Documents"),
					   "*.docx *.odt *.rtf *.epub *.html *.htm *.tex *.rst "
					   "*.org *.wiki *.mediawiki *.textile *.opml *.ipynb "
					   "*.fb2 *.docbook *.typ *.csv *.tsv",
					   true))
		: chosen;
	if (path.isEmpty())
		return;
	const auto name = QFileInfo(path).absoluteFilePath();
	pandoc::run(this,
				tr("Importing %1…").arg(QFileInfo(path).fileName()),
				{ pandoc::program(),
				  pandoc::importArguments(name),
				  {},
				  QFileInfo(name).absolutePath() },
				[this, name](const pandoc::Result& result)
				{
					if (!result.problem.isEmpty())
					{
						error(result.problem);
						return;
					}
					auto note = blankNote();
					note.text =
					  QString::fromUtf8(result.output).replace("\r\n", "\n");
					addDocument(std::move(note), {});
					auto& page = editor();
					page.draftName = QFileInfo(name).completeBaseName() + ".md";
					// It is in no file yet, so closing must ask.
					page.document()->setModified(true);
					rescue->start();
					syncTitle();
				});
}
void Window::convertNote(const pandoc::Format& format, const QString& chosen)
{
	auto& page = editor();
	const auto place = page.path.isEmpty()
						 ? QDir(folder).absolutePath()
						 : QFileInfo(page.path).absolutePath();
	const auto target =
	  chosen.isEmpty()
		? destination(
			this,
			tr("Convert to %1").arg(format.label),
			QDir(place).filePath(QFileInfo(page.name()).completeBaseName() +
								 "." + format.suffix),
			fileFilter(format.label, "*." + format.suffix),
			format.suffix)
		: std::optional(chosen);
	if (!target)
		return;
	for (const auto open : pages())
		if (open->path == absoluteName(*target))
		{
			error(tr("Choose a different file for the conversion."));
			return;
		}
	// Pandoc writes here. The result takes its place only when it is complete.
	auto work = std::make_shared<QTemporaryDir>();
	const auto draft = work->filePath("result." + format.suffix);
	QString rules;
	if (!preferences().remoteImages)
	{
		rules = work->filePath("local.lua");
		if (!work->isValid() || writeBytes(rules, pandoc::localFilter()))
		{
			error(tr("The conversion could not be prepared."));
			return;
		}
	}
	pandoc::run(
	  this,
	  tr("Converting to %1…").arg(format.label),
	  { pandoc::program(),
		pandoc::exportArguments(
		  format, draft, rules, page.path.isEmpty() ? QString{} : place),
		page.source().toUtf8(),
		place },
	  [this, work, draft, to = *target](const pandoc::Result& result)
	  {
		  if (!result.problem.isEmpty())
		  {
			  error(result.problem);
			  return;
		  }
		  QFile file(draft);
		  if (!file.open(QIODevice::ReadOnly))
		  {
			  error(tr("Pandoc did not write a document."));
			  return;
		  }
		  if (const auto failure = writeBytes(to, file.readAll()))
			  error(failure->reason);
	  });
}

void Window::addStatistics(QMenu& menu)
{
	const auto details = md::details(editor().source());
	const auto add = [&](const QString& text)
	{ menu.addAction(text)->setEnabled(false); };
	menu.addSeparator();
	add(tr("%n paragraph(s)", nullptr, details.paragraphs));
	add(tr("%n character(s) without spaces", nullptr, details.solid));
	const QFileInfo file(editor().path);
	if (editor().path.isEmpty() || !file.exists())
		return;
	menu.addSeparator();
	for (const auto& [label, time] :
		 { std::pair{ tr("Created %1"), file.birthTime() },
		   std::pair{ tr("Modified %1"), file.lastModified() } })
		if (time.isValid())
			add(label.arg(
			  QLocale().toString(time.toLocalTime(), QLocale::ShortFormat)));
}
md::Details md::details(const QString& source)
{
	Details result;
	for (const auto c : source)
		result.solid += int(!c.isSpace());
	auto lines = QStringView(source).split('\n');
	if (const auto front = frontMatter(source); front > 0)
		lines.remove(0, qMin(front, lines.size()));
	int state = 0;
	bool inside = false;
	for (const auto line : std::as_const(lines))
	{
		const bool open = state > 0;
		state = nextState(state, line, marker.matchView(line));
		// Blank lines in code or a formula do not end it.
		const bool solid = open || !line.trimmed().isEmpty();
		result.paragraphs += int(solid && !inside);
		inside = solid;
	}
	return result;
}
