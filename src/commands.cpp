// Commands by name, their shortcuts, and opening notes by name.
#include "picker.h"
#include "window.h"
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>

namespace
{
// The name of a menu or command as the user sees it and in English.
Label labelOf(const QAction& action)
{
	const auto plain = [](QString text)
	{
		// Chinese, Japanese and Korean put the letter in brackets at the end.
		static const QRegularExpression letter(R"(\s*\(&\w\))");
		return text.remove(letter).remove('&').remove(u'…');
	};
	Label result;
	result.shown = plain(action.text());
	const auto english = action.property("english");
	result.english =
	  english.isValid() ? plain(english.toString()) : result.shown;
	return result;
}
const Label step = Label::name("%1 › %2");
void collect(const QMenu* menu,
			 const Label& path,
			 const QMenu* skipped,
			 QList<QAction*>& result)
{
	for (const auto action : menu->actions())
	{
		if (action->isSeparator())
			continue;
		const auto name = step.arg(path).arg(labelOf(*action));
		if (const auto inner = action->menu())
		{
			if (inner != skipped)
				collect(inner, name, skipped, result);
			continue;
		}
		// Settings and lookups use the English name, whatever the language.
		action->setProperty("command", name.english);
		action->setProperty("title", name.shown);
		result.append(action);
	}
}
// Text without a shortcut would give a list with an empty one.
QList<QKeySequence> shortcutsFrom(const QString& text)
{
	auto keys = QKeySequence::listFromString(text, QKeySequence::PortableText);
	keys.removeIf([](const QKeySequence& entry) { return entry.isEmpty(); });
	return keys;
}
} // namespace

QList<QAction*> Window::commands() const
{
	QList<QAction*> result;
	for (const auto top : menuBar()->actions())
		if (const auto menu = top->menu())
			collect(menu, labelOf(*top), recentItems, result);
	return result;
}
void Window::showCommands()
{
	QList<Picker::Item> items;
	for (const auto action : commands())
		if (action->isEnabled())
			items.append(
			  { action->property("title").toString(),
				action->shortcut().toString(QKeySequence::NativeText),
				[action = QPointer(action)]
				{
					if (action)
						action->trigger();
				},
				action->property("command").toString() });
	(new Picker(this, tr("Run a command"), std::move(items)))->show();
}

void Window::loadShortcuts()
{
	for (const auto action : commands())
	{
		const auto name = action->property("command").toString();
		if (!action->property("usual").isValid())
			action->setProperty(
			  "usual",
			  QKeySequence::listToString(action->shortcuts(),
										 QKeySequence::PortableText));
		const auto usual = action->property("usual").toString();
		const auto wanted =
		  isolated || !ownShortcuts
			? usual
				   : QSettings().value("shortcuts/" + name, usual).toString();
		action->setShortcuts(shortcutsFrom(wanted));
	}
}
QAction* Window::shortcutOwner(const QKeySequence& keys,
							   const QAction* except) const
{
	if (keys.isEmpty())
		return nullptr;
	for (const auto action : commands())
		if (action != except)
			for (const auto& other : action->shortcuts())
				// A shortcut that begins another one makes both ambiguous.
				if (other.matches(keys) != QKeySequence::NoMatch ||
					keys.matches(other) != QKeySequence::NoMatch)
					return action;
	return nullptr;
}
void Window::setShortcut(QAction& action, const QList<QKeySequence>& keys)
{
	action.setShortcuts(keys);
	if (isolated)
		return;
	const auto name = "shortcuts/" + action.property("command").toString();
	const auto text =
	  QKeySequence::listToString(keys, QKeySequence::PortableText);
	if (text == action.property("usual").toString())
		QSettings().remove(name);
	else
		QSettings().setValue(name, text);
	auto& first = root();
	QList<Window*> others = first.findChildren<Window*>();
	others.append(&first);
	for (const auto window : others)
		if (window != this)
			window->loadShortcuts();
}
void Window::editShortcuts()
{
	QDialog dialog(this);
	dialog.setWindowTitle(tr("Keyboard Shortcuts"));
	dialog.resize(620, 520);
	auto layout = new QVBoxLayout(&dialog);
	auto filterBox = new QLineEdit(&dialog);
	filterBox->setPlaceholderText(tr("Filter commands or shortcuts"));
	chrome::clearable(*filterBox);
	layout->addWidget(filterBox);
	const auto all = commands();
	auto grid = new QTableWidget(int(all.size()), 2, &dialog);
	grid->setHorizontalHeaderLabels({ tr("Command"), tr("Shortcut") });
	grid->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	grid->setColumnWidth(1, 190);
	grid->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft |
												  Qt::AlignVCenter);
	grid->horizontalHeader()->setHighlightSections(false);
	grid->verticalHeader()->hide();
	grid->verticalHeader()->setDefaultSectionSize(chrome::rowHeight);
	grid->setShowGrid(false);
	grid->setVerticalScrollBar(new chrome::ScrollBar(Qt::Vertical, grid));
	grid->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	grid->setEditTriggers(QAbstractItemView::NoEditTriggers);
	grid->setSelectionBehavior(QAbstractItemView::SelectRows);
	grid->setSelectionMode(QAbstractItemView::SingleSelection);
	const auto show = [grid, &all](int row)
	{
		QStringList names;
		for (const auto& keys : all.at(row)->shortcuts())
			names.append(keys.toString(QKeySequence::NativeText));
		grid->item(row, 1)->setText(names.join(", "));
	};
	for (int row = 0; row < all.size(); ++row)
	{
		grid->setItem(
		  row,
		  0,
		  new QTableWidgetItem(all.at(row)->property("title").toString()));
		grid->setItem(row, 1, new QTableWidgetItem);
		show(row);
	}
	layout->addWidget(grid);
	connect(filterBox,
			&QLineEdit::textChanged,
			grid,
			[grid, &all](const QString& text)
			{
				for (int row = 0; row < grid->rowCount(); ++row)
					grid->setRowHidden(
					  row,
					  !grid->item(row, 0)->text().contains(
						text, Qt::CaseInsensitive) &&
						!all.at(row)->property("command").toString().contains(
						  text, Qt::CaseInsensitive) &&
						!grid->item(row, 1)->text().contains(
						  text, Qt::CaseInsensitive));
			});
	auto editors = new QHBoxLayout;
	auto keysBox = new QKeySequenceEdit(&dialog);
	if (const auto field = keysBox->findChild<QLineEdit*>())
		chrome::clearable(*field);
	auto assign = new QPushButton(tr("Assign"), &dialog);
	auto clear = new QPushButton(tr("Remove"), &dialog);
	auto reset = new QPushButton(tr("Use Default"), &dialog);
	editors->addWidget(keysBox, 1);
	for (const auto button : { assign, clear, reset })
	{
		button->setAutoDefault(false);
		editors->addWidget(button);
	}
	layout->addLayout(editors);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	layout->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	const auto change = [&, this](const QList<QKeySequence>& wanted)
	{
		const int row = grid->currentRow();
		if (row < 0)
			return;
		auto& action = *all.at(row);
		for (const auto& keys : wanted)
			while (const auto owner = shortcutOwner(keys, &action))
			{
				if (QMessageBox::question(
					  &dialog,
					  tr("Shortcut in use"),
					  tr("%1 belongs to “%2”. Remove it there and use it here?")
						.arg(keys.toString(QKeySequence::NativeText),
							 owner->property("title").toString()),
					  QMessageBox::Yes | QMessageBox::Cancel,
					  QMessageBox::Cancel) != QMessageBox::Yes)
					return;
				auto rest = owner->shortcuts();
				rest.removeIf(
				  [&](const QKeySequence& other)
				  {
					  return other.matches(keys) != QKeySequence::NoMatch ||
							 keys.matches(other) != QKeySequence::NoMatch;
				  });
				setShortcut(*owner, rest);
				if (const auto at = all.indexOf(owner); at >= 0)
					show(int(at));
			}
		setShortcut(action, wanted);
		show(row);
		keysBox->clear();
	};
	connect(assign,
			&QPushButton::clicked,
			&dialog,
			[&]
			{
				if (!keysBox->keySequence().isEmpty())
					change({ keysBox->keySequence() });
			});
	connect(clear, &QPushButton::clicked, &dialog, [&] { change({}); });
	connect(
	  reset,
	  &QPushButton::clicked,
	  &dialog,
	  [&]
	  {
		  if (grid->currentRow() >= 0)
			  change(shortcutsFrom(
				all.at(grid->currentRow())->property("usual").toString()));
	  });
	dialog.exec();
}

QStringList Window::notesIn(const QStringList& folders, int limit)
{
	QStringList result;
	QElapsedTimer timer;
	timer.start();
	QStringList waiting = folders;
	// Nearby notes come first, so walk level by level.
	for (qsizetype i = 0;
		 i < waiting.size() && result.size() < limit && timer.elapsed() < 1500;
		 ++i)
	{
		const auto entries =
		  QDir(waiting.at(i))
			.entryInfoList(
			  { "*.md", "*.markdown", "*.mdown", "*.mdx", "*.txt" },
			  QDir::Files | QDir::AllDirs | QDir::NoDotAndDotDot |
				QDir::Readable | QDir::NoSymLinks,
			  QDir::Name | QDir::IgnoreCase);
		for (const auto& entry : entries)
		{
			// With NoSymLinks, Qt 6.10 on macOS lists hidden entries as well.
			if (entry.isHidden() || entry.fileName().startsWith('.'))
				continue;
			if (!entry.isDir())
				result.append(entry.absoluteFilePath());
			else if (entry.fileName() != "node_modules" &&
					 waiting.size() < 20000)
				waiting.append(entry.absoluteFilePath());
		}
	}
	return result.mid(0, limit);
}
void Window::quickOpen()
{
	QStringList paths;
	QList<Picker::Item> items;
	const auto add = [&](const QString& path, const QString& label)
	{
		if (path.isEmpty() || paths.contains(path))
			return;
		items.append({ label,
					   QDir::toNativeSeparators(path),
					   [w = QPointer(this), path]
					   {
						   if (w)
							   w->openPath(path);
					   } });
	};
	for (const auto page : pages())
	{
		add(page->path, page->title());
		paths.append(page->path);
	}
	for (const auto& path : std::as_const(recent))
	{
		add(path, QFileInfo(path).fileName());
		paths.append(path);
	}
	auto places = browser->folders();
	if (places.isEmpty() && !editor().path.isEmpty())
		places.append(QFileInfo(editor().path).absolutePath());
	for (const auto& path : notesIn(places, 20000))
		add(path, QFileInfo(path).fileName());
	(new Picker(this, tr("Open a note by name"), std::move(items)))->show();
}
