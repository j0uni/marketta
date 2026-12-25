#include "foldertree.h"
#include "chrome.h"
#include "fileactions.h"
#include "preferences.h"
#include "reveal.h"
#include <QApplication>
#include <QClipboard>
#include <QCollator>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDir>
#include <QDropEvent>
#include <QFileDialog>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <algorithm>
#include <utility>

namespace
{
constexpr int pathRole = Qt::UserRole;
constexpr int folderRole = Qt::UserRole + 1;
constexpr int filledRole = Qt::UserRole + 2;
constexpr int maxEntries = 5000;
// Entries to paste, for all windows.
struct Kept
{
	QStringList paths;
	bool cut = false;
} clipped;
void arrange(QFileInfoList& entries)
{
	QCollator names;
	names.setCaseSensitivity(Qt::CaseInsensitive);
	names.setNumericMode(true);
	const auto by = preferences().sortBy;
	const bool down = preferences().sortDescending;
	const auto stamp = [&](const QFileInfo& info)
	{
		const auto time =
		  by == "created" ? info.birthTime() : info.lastModified();
		return time.isValid() ? time.toMSecsSinceEpoch() : 0;
	};
	std::stable_sort(
	  entries.begin(),
	  entries.end(),
	  [&](const QFileInfo& a, const QFileInfo& b)
	  {
		  if (a.isDir() != b.isDir())
			  return a.isDir();
		  // Dates of folders say little, so folders go by name.
		  if (by == "title" || a.isDir())
		  {
			  const int order = names.compare(a.fileName(), b.fileName());
			  return down && by == "title" ? order > 0 : order < 0;
		  }
		  const auto one = stamp(a), two = stamp(b);
		  return down ? one > two : one < two;
	  });
}
} // namespace

FolderTree::FolderTree(QWidget* parent)
  : QTreeWidget(parent)
{
	setHeaderHidden(true);
	setFrameShape(QFrame::NoFrame);
	setIndentation(16);
	setAccessibleName(tr("Folder tree"));
	setSelectionMode(QAbstractItemView::ExtendedSelection);
	setDragDropMode(QAbstractItemView::InternalMove);
	setUniformRowHeights(true);
	connect(this,
			&QTreeWidget::itemExpanded,
			this,
			[this](QTreeWidgetItem* item) { fill(item); });
	connect(this,
			&QTreeWidget::itemDoubleClicked,
			this,
			[this](QTreeWidgetItem* item)
			{
				if (!isFolder(item))
					emit opened(pathOf(item));
			});
	connect(this,
			&QTreeWidget::itemClicked,
			this,
			[this](QTreeWidgetItem* item)
			{
				if (!isFolder(item) && selectedItems().size() == 1)
					emit previewed(pathOf(item));
			});
	settle.setSingleShot(true);
	settle.setInterval(150);
	connect(&watcher,
			&QFileSystemWatcher::directoryChanged,
			this,
			[this](const QString& path)
			{
				changed.insert(path);
				settle.start();
			});
	connect(&settle,
			&QTimer::timeout,
			this,
			[this]
			{
				for (const auto& path : std::exchange(changed, {}))
					reload(path);
			});
}
QString FolderTree::pathOf(const QTreeWidgetItem* item)
{
	return item ? item->data(0, pathRole).toString() : QString{};
}
bool FolderTree::isFolder(const QTreeWidgetItem* item)
{
	return item && item->data(0, folderRole).toBool();
}
QStringList FolderTree::folders() const
{
	QStringList paths;
	for (int i = 0; i < topLevelItemCount(); ++i)
		paths.append(pathOf(topLevelItem(i)));
	return paths;
}
QTreeWidgetItem* FolderTree::entry(QTreeWidgetItem* parent,
								   const QString& path,
								   bool directory)
{
	auto item = new QTreeWidgetItem;
	item->setText(0, QFileInfo(path).fileName());
	item->setToolTip(0, QDir::toNativeSeparators(path));
	item->setData(0, pathRole, path);
	item->setData(0, folderRole, directory);
	item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable |
				   (parent ? Qt::ItemIsDragEnabled : Qt::NoItemFlags) |
				   (directory ? Qt::ItemIsDropEnabled : Qt::NoItemFlags));
	if (directory)
		item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
	return item;
}
void FolderTree::setFolders(const QStringList& paths)
{
	QStringList kept;
	for (const auto& path : paths)
		if (!kept.contains(path) && QFileInfo(path).isDir())
			kept.append(path);
	if (kept == folders())
		return;
	clear();
	if (const auto old = watcher.directories(); !old.isEmpty())
		watcher.removePaths(old);
	for (const auto& path : std::as_const(kept))
	{
		auto item = entry(nullptr, path, true);
		addTopLevelItem(item);
		item->setExpanded(true);
	}
	emit foldersChanged();
}
void FolderTree::fill(QTreeWidgetItem* item)
{
	if (!isFolder(item) || item->data(0, filledRole).toBool())
		return;
	item->setData(0, filledRole, true);
	const auto path = pathOf(item);
	watcher.addPath(path);
	auto list = QDir(path).entryInfoList(
	  { "*.md", "*.markdown", "*.mdown", "*.mdx", "*.txt" },
	  QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot,
	  QDir::Name | QDir::DirsFirst | QDir::IgnoreCase | QDir::LocaleAware);
	arrange(list);
	const Globs hidden(preferences().treeExclusions);
	auto top = item;
	while (top->parent())
		top = top->parent();
	const auto prefix = pathOf(top).size() + int(!pathOf(top).endsWith('/'));
	list.removeIf(
	  [&](const QFileInfo& info)
	  { return hidden.match(info.absoluteFilePath().sliced(prefix)); });
	QList<QTreeWidgetItem*> children;
	for (const auto& info :
		 list.first(qMin(qsizetype(maxEntries), list.size())))
		children.append(entry(item, info.absoluteFilePath(), info.isDir()));
	item->addChildren(children);
}
QTreeWidgetItem* FolderTree::find(const QString& path) const
{
	QList<QTreeWidgetItem*> waiting;
	for (int i = 0; i < topLevelItemCount(); ++i)
		waiting.append(topLevelItem(i));
	while (!waiting.isEmpty())
	{
		const auto item = waiting.takeLast();
		const auto here = pathOf(item);
		if (here == path)
			return item;
		if (path.startsWith(here + "/"))
			for (int i = 0; i < item->childCount(); ++i)
				waiting.append(item->child(i));
	}
	return nullptr;
}
void FolderTree::reload(const QString& directory)
{
	const auto item = find(directory);
	if (!item || !item->data(0, filledRole).toBool())
		return;
	if (!QFileInfo(directory).isDir())
	{
		if (!item->parent())
		{
			auto rest = folders();
			rest.removeAll(directory);
			setFolders(rest);
		}
		return;
	}
	QStringList open, chosen;
	QList<QTreeWidgetItem*> waiting{ item };
	while (!waiting.isEmpty())
	{
		const auto next = waiting.takeLast();
		for (int i = 0; i < next->childCount(); ++i)
		{
			if (next->child(i)->isExpanded())
				open.append(pathOf(next->child(i)));
			if (next->child(i)->isSelected())
				chosen.append(pathOf(next->child(i)));
			waiting.append(next->child(i));
		}
	}
	qDeleteAll(item->takeChildren());
	item->setData(0, filledRole, false);
	fill(item);
	// Parents come before their children when sorted by length.
	std::sort(open.begin(),
			  open.end(),
			  [](const QString& a, const QString& b)
			  { return a.size() < b.size(); });
	for (const auto& path : std::as_const(open))
		if (auto again = find(path))
			again->setExpanded(true);
	for (const auto& path : std::as_const(chosen))
		if (auto again = find(path))
			again->setSelected(true);
}
void FolderTree::refresh()
{
	QStringList open;
	QList<QTreeWidgetItem*> waiting;
	for (int i = 0; i < topLevelItemCount(); ++i)
		waiting.append(topLevelItem(i));
	while (!waiting.isEmpty())
	{
		const auto item = waiting.takeFirst();
		if (item->data(0, filledRole).toBool())
			open.append(pathOf(item));
		for (int i = 0; i < item->childCount(); ++i)
			waiting.append(item->child(i));
	}
	// Folders come before the folders in them.
	for (const auto& path : std::as_const(open))
		reload(path);
}
bool FolderTree::contains(const QString& path) const
{
	const auto all = folders();
	return std::any_of(all.cbegin(),
					   all.cend(),
					   [&](const QString& folder) {
						   return path.startsWith(
							 folder.endsWith('/') ? folder : folder + "/");
					   });
}
bool FolderTree::reveal(const QString& path)
{
	for (int i = 0; i < topLevelItemCount(); ++i)
	{
		auto item = topLevelItem(i);
		while (item && pathOf(item) != path)
		{
			const auto here = pathOf(item);
			if (!path.startsWith(here.endsWith('/') ? here : here + "/"))
			{
				item = nullptr;
				break;
			}
			item->setExpanded(true);
			fill(item);
			QTreeWidgetItem* next = nullptr;
			for (int j = 0; j < item->childCount() && !next; ++j)
				if (const auto entry = pathOf(item->child(j));
					path == entry || path.startsWith(entry + "/"))
					next = item->child(j);
			item = next;
		}
		if (item)
		{
			setCurrentItem(item);
			scrollToItem(item);
			return true;
		}
	}
	return false;
}
void FolderTree::keep(const QStringList& paths, bool cut)
{
	clipped = { paths, cut };
}
void FolderTree::paste(const QString& directory)
{
	if (clipped.cut)
	{
		// Entries that did not move stay where they are.
		moveInto(std::exchange(clipped, {}).paths, directory);
		return;
	}
	for (const auto& path : std::as_const(clipped.paths))
	{
		const auto result = fileactions::copy(path, directory);
		if (const auto failure = std::get_if<Failure>(&result))
		{
			emit problem(failure->reason);
			break;
		}
	}
	reload(directory);
}
void FolderTree::keyPressEvent(QKeyEvent* event)
{
	const auto item = currentItem();
	if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
		item)
	{
		if (isFolder(item))
			item->setExpanded(!item->isExpanded());
		else
			emit opened(pathOf(item));
		return;
	}
	QTreeWidget::keyPressEvent(event);
}
void FolderTree::moveInto(const QStringList& paths, const QString& directory)
{
	for (const auto& path : paths)
	{
		const auto result = fileactions::move(path, directory);
		if (const auto failure = std::get_if<Failure>(&result))
		{
			emit problem(failure->reason);
			break;
		}
		if (const auto& to = std::get<QString>(result); to != path)
			emit moved(path, to);
		reload(QFileInfo(path).absolutePath());
	}
	reload(directory);
}
void FolderTree::drawBranches(QPainter* painter,
							  const QRect& rect,
							  const QModelIndex& index) const
{
	chrome::paintBranch(*painter, *this, rect, index);
}
void FolderTree::dropEvent(QDropEvent* event)
{
	// Move the files. The tree follows when it reads the folders again.
	if (event->source() == this)
	{
		auto target = itemAt(event->position().toPoint());
		if (target && !isFolder(target))
			target = target->parent();
		QStringList paths;
		for (const auto item : selectedItems())
			if (item->parent())
				paths.append(pathOf(item));
		if (target)
			moveInto(paths, pathOf(target));
	}
	event->setDropAction(Qt::IgnoreAction);
	event->accept();
	setState(NoState);
}
QString FolderTree::askName(const QString& title, const QString& initial)
{
	bool ok = false;
	const auto name = QInputDialog::getText(
	  this, title, tr("Name"), QLineEdit::Normal, initial, &ok);
	return ok ? name.trimmed() : QString{};
}
void FolderTree::contextMenuEvent(QContextMenuEvent* event)
{
	const auto item = itemAt(event->pos());
	if (!item)
		return;
	const auto path = pathOf(item);
	const bool top = !item->parent();
	const auto directory =
	  isFolder(item) ? path : QFileInfo(path).absolutePath();
	QMenu menu(this);
	const auto report = [this](const fileactions::Outcome& result)
	{
		const auto failure = std::get_if<Failure>(&result);
		if (failure)
			emit problem(failure->reason);
		return !failure;
	};
	menu.addAction(tr("New Note…"),
				   this,
				   [&]
				   {
					   const auto name =
						 askName(tr("New Note"), tr("Untitled") + ".md");
					   if (name.isEmpty())
						   return;
					   const auto result =
						 fileactions::createNote(directory, name);
					   if (report(result))
					   {
						   reload(directory);
						   emit opened(std::get<QString>(result));
					   }
				   });
	menu.addAction(tr("New Folder…"),
				   this,
				   [&]
				   {
					   const auto name =
						 askName(tr("New Folder"), tr("New folder"));
					   if (!name.isEmpty() &&
						   report(fileactions::createFolder(directory, name)))
						   reload(directory);
				   });
	menu.addSeparator();
	// A click on the selection is about all of it.
	QStringList chosen{ path };
	if (item->isSelected())
	{
		chosen.clear();
		for (const auto entry : selectedItems())
			if (entry->parent())
				chosen.append(pathOf(entry));
	}
	menu.addAction(tr("Copy Path"),
				   this,
				   [&]
				   {
					   QStringList names;
					   for (const auto& entry : top ? QStringList{ path } : chosen)
						   names.append(QDir::toNativeSeparators(entry));
					   QApplication::clipboard()->setText(names.join('\n'));
				   });
	if (!top)
	{
		menu.addAction(tr("Copy"), this, [&] { keep(chosen, false); });
		menu.addAction(tr("Cut"), this, [&] { keep(chosen, true); });
	}
	menu.addAction(tr("Paste"), this, [&] { paste(directory); })
	  ->setEnabled(!clipped.paths.isEmpty());
	menu.addSeparator();
	if (!top)
	{
		menu.addAction(tr("Rename…"),
					   this,
					   [&]
					   {
						   const auto name =
							 askName(tr("Rename"), QFileInfo(path).fileName());
						   if (name.isEmpty() ||
							   name == QFileInfo(path).fileName())
							   return;
						   const auto result = fileactions::rename(path, name);
						   if (report(result))
						   {
							   emit moved(path, std::get<QString>(result));
							   reload(QFileInfo(path).absolutePath());
						   }
					   });
		menu.addAction(tr("Move To…"),
					   this,
					   [&]
					   {
						   const auto target =
							 QFileDialog::getExistingDirectory(
							   this, tr("Move to folder"), directory);
						   if (!target.isEmpty())
							   moveInto({ path }, target);
					   });
		menu.addAction(tr("Move to Trash"),
					   this,
					   [&]
					   {
						   if (report(fileactions::trash(path)))
						   {
							   emit trashed(path);
							   reload(QFileInfo(path).absolutePath());
						   }
					   });
		menu.addSeparator();
	}
	menu.addAction(
	  tr("Show in File Manager"), this, [&] { revealInFileManager(path); });
	if (top)
		menu.addAction(tr("Remove Folder From Window"),
					   this,
					   [&]
					   {
						   auto rest = folders();
						   rest.removeAll(path);
						   setFolders(rest);
					   });
	menu.exec(event->globalPos());
}
