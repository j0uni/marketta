// The preferences window, and the parts of a window that follow it.
#include "preferencewindow.h"
#include "chrome.h"
#include "encodings.h"
#include "mermaid.h"
#include "window.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
// The name of a field, which is also the name of its control.
template<typename T>
QString nameOf(T Preferences::* field)
{
	const Preferences sample;
	QString result;
	Preferences::visit(sample,
					   [&](const char* key, const auto& value)
					   {
						   if (static_cast<const void*>(&value) ==
							   static_cast<const void*>(&(sample.*field)))
							   result = key;
					   });
	return result;
}
} // namespace

QString PreferenceWindow::widthProblem(const QString& text)
{
	return text.trimmed().isEmpty() || Preferences::width(text)
			 ? QString{}
			 : tr("Use a width such as 80ch, 900px or 70%.");
}
QString PreferenceWindow::serverProblem(const QString& text)
{
	if (text.trimmed().isEmpty())
		return {};
	const QUrl url(text.trimmed(), QUrl::StrictMode);
	return url.isValid() && !url.host().isEmpty() &&
			   (url.scheme() == "https" || url.scheme() == "http")
			 ? QString{}
			 : tr("Use an address that begins with https:// or http://.");
}
QString PreferenceWindow::folderProblem(const QString& text)
{
	return text.isEmpty() || QFileInfo(text).isDir()
			 ? QString{}
			 : tr("This folder does not exist.");
}
QString PreferenceWindow::programProblem(const QString& text)
{
	const QFileInfo file(text);
	return text.isEmpty() ||
			   (file.isAbsolute() && file.isFile() && file.isExecutable())
			 ? QString{}
			 : tr("This is not a program. Use its full path.");
}
QString PreferenceWindow::imageFolderProblem(const QString& text)
{
	return md::imageFolder(text.trimmed(), {})
			 ? QString{}
			 : tr("Choose a folder inside the folder of the note.");
}

PreferenceWindow::PreferenceWindow(Hooks actions, bool keep, QWidget* parent)
  : QDialog(parent)
  , hooks(std::move(actions))
  , persist(keep)
{
	setWindowTitle(tr("Preferences"));
	resize(840, 640);
	setMinimumSize(800, 360);
	auto layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	// Like the sidebar of a note.
	auto side = new QWidget(this);
	side->setObjectName("side");
	side->setAttribute(Qt::WA_StyledBackground);
	side->setFixedWidth(200);
	auto beside = new QVBoxLayout(side);
	beside->setContentsMargins(12, 16, 12, 12);
	beside->setSpacing(12);
	layout->addWidget(side);
	query = new QLineEdit(side);
	query->setObjectName("query");
	query->setPlaceholderText(tr("Search settings"));
	query->setAccessibleName(tr("Search settings"));
	chrome::clearable(*query);
	beside->addWidget(query);
	pages = new QListWidget(side);
	pages->setObjectName("pages");
	pages->setAccessibleName(tr("Pages"));
	pages->setFrameShape(QFrame::NoFrame);
	chrome::quiet(*pages);
	beside->addWidget(pages, 1);
	auto main = new QVBoxLayout;
	main->setContentsMargins(24, 16, 12, 12);
	main->setSpacing(12);
	layout->addLayout(main, 1);
	stack = new QStackedWidget(this);
	main->addWidget(stack, 1);
	nothing = new QLabel(tr("No setting matches your search."), this);
	nothing->setAlignment(Qt::AlignCenter);
	general();
	editing();
	markdown();
	themes();
	images();
	search();
	spelling();
	shortcuts();
	stack->addWidget(nothing);
	auto buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
	auto defaults =
	  buttons->addButton(tr("Restore Defaults…"), QDialogButtonBox::ResetRole);
	for (const auto button : buttons->buttons())
		static_cast<QPushButton*>(button)->setAutoDefault(false);
	main->addWidget(buttons);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(
	  defaults,
	  &QPushButton::clicked,
	  this,
	  [this]
	  {
		  if (
			QMessageBox::question(
			  this,
			  tr("Restore Defaults"),
			  tr(
				"Set everything in this window back to its default? Your theme, "
				"shortcuts and notes stay as they are."),
			  QMessageBox::RestoreDefaults | QMessageBox::Cancel,
			  QMessageBox::Cancel) == QMessageBox::RestoreDefaults)
			  restoreDefaults();
	  });
	connect(query, &QLineEdit::textChanged, this, &PreferenceWindow::filter);
	connect(pages,
			&QListWidget::currentRowChanged,
			this,
			[this](int row)
			{
				if (row >= 0)
					stack->setCurrentIndex(row);
			});
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			&PreferenceWindow::refresh);
	pages->setCurrentRow(0);
	refresh();
	query->setFocus();
}
void PreferenceWindow::setTheme(const Theme& theme)
{
	auto colors = palette();
	colors.setColor(QPalette::Window, theme.paper);
	colors.setColor(QPalette::Base, theme.paper);
	colors.setColor(QPalette::WindowText, theme.ink);
	colors.setColor(QPalette::Text, theme.ink);
	colors.setColor(QPalette::Highlight, theme.selected);
	colors.setColor(QPalette::HighlightedText, theme.ink);
	setPalette(colors);
	setStyleSheet(chrome::sheet(theme) + chrome::colored(R"(
#side { background:$sidebar; border-right:1px solid $rule; }
#group { font-weight:600; }
)",
														 theme));
	chrome::setTheme(*this, theme);
}
void PreferenceWindow::showEvent(QShowEvent* event)
{
	// Translations can be longer than the pages are wide, and check boxes do
	// not wrap.
	int needed = 0;
	for (const auto area : stack->findChildren<QScrollArea*>())
		needed = qMax(needed,
					  area->widget()->minimumSizeHint().width() +
						area->verticalScrollBar()->sizeHint().width());
	const auto margins = layout()->itemAt(1)->layout()->contentsMargins();
	needed += 200 + margins.left() + margins.right();
	setMinimumWidth(qBound(800, needed, 1100));
	QDialog::showEvent(event);
}
void PreferenceWindow::done(int result)
{
	// Closing the window also accepts what was typed last.
	for (const auto& row : std::as_const(rows))
		if (row.commit)
			row.commit();
	QDialog::done(result);
}
void PreferenceWindow::restoreDefaults()
{
	PreferenceStore::instance().set({}, persist);
	refresh();
}
void PreferenceWindow::refresh()
{
	for (const auto& row : std::as_const(rows))
	{
		if (row.refresh)
			row.refresh();
		if (row.matters)
			// The help stays readable, since it says what the setting does.
			for (const auto part :
				 row.box->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
				if (!qobject_cast<QLabel*>(part))
					part->setEnabled(row.matters(preferences()));
	}
}
void PreferenceWindow::filter(const QString& wanted)
{
	const auto words = wanted.simplified().split(' ', Qt::SkipEmptyParts);
	QList<bool> usedPages(pages->count()), usedSections(sections.size());
	for (const auto& row : std::as_const(rows))
	{
		const bool found = std::ranges::all_of(
		  words,
		  [&](const QString& word)
		  { return row.words.contains(word, Qt::CaseInsensitive); });
		forms.at(row.page)->setRowVisible(row.box, found);
		if (!found)
			continue;
		usedPages[row.page] = true;
		if (row.section >= 0)
			usedSections[row.section] = true;
	}
	for (int i = 0; i < sections.size(); ++i)
		forms.at(sections.at(i).page)
		  ->setRowVisible(sections.at(i).title, usedSections.at(i));
	int first = -1;
	for (int i = 0; i < pages->count(); ++i)
	{
		pages->item(i)->setHidden(!usedPages.at(i));
		if (first < 0 && usedPages.at(i))
			first = i;
	}
	if (first < 0)
	{
		stack->setCurrentWidget(nothing);
		return;
	}
	if (pages->currentRow() < 0 || !usedPages.at(pages->currentRow()))
		pages->setCurrentRow(first);
	stack->setCurrentIndex(pages->currentRow());
}
bool PreferenceWindow::eventFilter(QObject* target, QEvent* event)
{
	// Scrolling the page must not change the setting under the pointer.
	if (event->type() == QEvent::Wheel &&
		!static_cast<QWidget*>(target)->hasFocus())
	{
		event->ignore();
		return true;
	}
	return QDialog::eventFilter(target, event);
}

void PreferenceWindow::page(const Label& name)
{
	pages->addItem(name.shown);
	pageNames.append(name);
	auto area = new QScrollArea(stack);
	area->setFrameShape(QFrame::NoFrame);
	area->setWidgetResizable(true);
	area->setVerticalScrollBar(new chrome::ScrollBar(Qt::Vertical, area));
	auto content = new QWidget(area);
	content->setObjectName("scrolled");
	auto column = new QVBoxLayout(content);
	column->setContentsMargins(0, 0, 16, 0);
	form = new QFormLayout;
	column->addLayout(form);
	column->addStretch(1);
	forms.append(form);
	form->setLabelAlignment(Qt::AlignRight | Qt::AlignTop);
	form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	form->setHorizontalSpacing(12);
	form->setVerticalSpacing(6);
	area->setWidget(content);
	stack->addWidget(area);
}
void PreferenceWindow::section(const Label& name)
{
	auto title = new QLabel(name.shown, form->parentWidget());
	title->setObjectName("group");
	title->setContentsMargins(0, form->rowCount() ? 16 : 0, 0, 2);
	form->addRow(title);
	sections.append({ int(stack->count()) - 1, name, title });
}
PreferenceWindow::Row& PreferenceWindow::add(QWidget* control,
											 const QString& name,
											 const Label& label,
											 const Label& help)
{
	control->setObjectName(name);
	auto box = new QWidget(form->parentWidget());
	auto layout = new QVBoxLayout(box);
	// The style draws letters a little outside of a check box.
	layout->setContentsMargins(0, 2, 0, 3);
	layout->setSpacing(3);
	layout->addWidget(control);
	if (!help.isEmpty())
	{
		auto note = new QLabel(help.shown, box);
		note->setObjectName("note");
		note->setWordWrap(true);
		// Without this Qt keeps room for a much narrower text.
		note->setMinimumWidth(330);
		layout->addWidget(note);
		control->setAccessibleDescription(help.shown);
	}
	layout->addStretch(1);
	Row row;
	row.page = int(stack->count()) - 1;
	if (!sections.isEmpty() && sections.last().page == row.page)
		row.section = int(sections.size()) - 1;
	row.box = box;
	row.words = pageNames.at(row.page).words() + ' ' +
				(row.section < 0 ? QString{} : sections.last().name.words()) +
				' ' + label.words() + ' ' + help.words();
	if (qobject_cast<QCheckBox*>(control))
		form->addRow(QString{}, box);
	else
	{
		auto text = new QLabel(label.shown, form->parentWidget());
		text->setBuddy(control);
		control->setAccessibleName(label.shown);
		form->addRow(text, box);
	}
	rows.append(std::move(row));
	return rows.last();
}
template<typename T>
void PreferenceWindow::change(T Preferences::* field, const T& value)
{
	auto next = preferences();
	next.*field = value;
	PreferenceStore::instance().set(next, persist);
}
PreferenceWindow::Row& PreferenceWindow::toggle(bool Preferences::* field,
												const Label& label,
												const Label& help)
{
	auto box = new QCheckBox(label.shown, this);
	connect(box,
			&QCheckBox::toggled,
			this,
			[this, field](bool wanted) { change(field, wanted); });
	auto& row = add(box, nameOf(field), label, help);
	row.refresh = [box, field]
	{
		const QSignalBlocker quiet(box);
		box->setChecked(preferences().*field);
	};
	return row;
}
PreferenceWindow::Row& PreferenceWindow::number(int Preferences::* field,
												const Label& label,
												int low,
												int high,
												const Label& unit,
												const Label& help)
{
	auto box = new QSpinBox(this);
	box->setRange(low, high);
	chrome::setUnit(*box, unit.shown);
	box->setKeyboardTracking(false);
	box->setFocusPolicy(Qt::StrongFocus);
	box->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	box->installEventFilter(this);
	connect(box,
			&QSpinBox::valueChanged,
			this,
			[this, field](int value) { change(field, value); });
	auto& row = add(box, nameOf(field), label, help);
	row.refresh = [box, field]
	{
		const QSignalBlocker quiet(box);
		box->setValue(preferences().*field);
	};
	row.commit = [box] { box->interpretText(); };
	return row;
}
template<typename T>
PreferenceWindow::Row& PreferenceWindow::choice(
  T Preferences::* field,
  const Label& label,
  const QList<std::pair<T, Label>>& choices,
  const Label& help)
{
	auto box = new QComboBox(this);
	box->setFocusPolicy(Qt::StrongFocus);
	box->setSizeAdjustPolicy(QComboBox::AdjustToContents);
	box->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
	box->installEventFilter(this);
	QString words;
	for (const auto& [value, name] : choices)
	{
		box->addItem(name.shown, value);
		words += ' ' + name.words();
	}
	connect(box,
			&QComboBox::currentIndexChanged,
			this,
			[this, box, field](int index)
			{
				if (index >= 0)
					change(field, box->itemData(index).template value<T>());
			});
	auto& row = add(box, nameOf(field), label, help);
	row.words += words;
	row.refresh = [box, field]
	{
		const QSignalBlocker quiet(box);
		const auto value = preferences().*field;
		int index = box->findData(value);
		if (index < 0)
		{
			// A value from another version stays until the user changes it.
			box->addItem(QVariant(value).toString(), value);
			index = box->count() - 1;
		}
		box->setCurrentIndex(index);
	};
	return row;
}
PreferenceWindow::Row& PreferenceWindow::font(QString Preferences::* field,
											  const Label& label,
											  const Label& usual)
{
	Choices choices{ { QString{}, usual } };
	for (const auto& family : QFontDatabase::families())
		if (!QFontDatabase::isPrivateFamily(family) &&
			(field != &Preferences::codeFontFamily ||
			 QFontDatabase::isFixedPitch(family)))
			choices.append({ family, Label::name(family) });
	auto& row = choice(field, label, choices);
	auto box = row.box->findChild<QComboBox*>();
	box->setMaxVisibleItems(20);
	box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	box->setMinimumContentsLength(24);
	return row;
}
PreferenceWindow::Row& PreferenceWindow::text(QString Preferences::* field,
											  const Label& label,
											  const Label& hint,
											  Check check,
											  const Label& help,
											  const Label& browse)
{
	auto line = new QLineEdit(this);
	line->setPlaceholderText(hint.shown);
	auto& row = add(line, nameOf(field), label, help);
	auto problem = new QLabel(row.box);
	problem->setObjectName("problem");
	problem->setWordWrap(true);
	problem->hide();
	auto layout = static_cast<QVBoxLayout*>(row.box->layout());
	layout->insertWidget(1, problem);
	const auto commit = [this, line, problem, check, field]
	{
		if (!line->isModified())
			return;
		const auto value = line->text().trimmed();
		const auto issue = check(value);
		problem->setText(issue);
		problem->setVisible(!issue.isEmpty());
		if (!issue.isEmpty())
			return;
		line->setModified(false);
		change(field, value);
	};
	// An address or path is used only when it is complete, not while typing.
	connect(line, &QLineEdit::editingFinished, this, commit);
	row.commit = commit;
	row.refresh = [line, problem, field]
	{
		if (line->isModified() && line->text() != preferences().*field)
			return;
		line->setText(preferences().*field);
		problem->hide();
	};
	if (browse.isEmpty())
		return row;
	auto choose = new QPushButton(browse.shown, row.box);
	choose->setAutoDefault(false);
	auto beside = new QHBoxLayout;
	beside->setSpacing(chrome::gap);
	layout->removeWidget(line);
	beside->addWidget(line, 1);
	beside->addWidget(choose);
	layout->insertLayout(0, beside);
	const bool folder = field == &Preferences::startFolder;
	connect(choose,
			&QPushButton::clicked,
			this,
			[this, line, commit, folder]
			{
				const auto path =
				  folder ? QFileDialog::getExistingDirectory(
							 this, tr("Choose a folder"), line->text())
						 : QFileDialog::getOpenFileName(
							 this, tr("Choose a program"), line->text());
				if (path.isEmpty())
					return;
				line->setText(path);
				line->setModified(true);
				commit();
			});
	return row;
}
PreferenceWindow::Row& PreferenceWindow::names(QStringList Preferences::* field,
											   const Label& label,
											   const Label& help)
{
	auto line = new QLineEdit(this);
	line->setPlaceholderText(tr("None"));
	auto& row = add(line, nameOf(field), label, help);
	const auto commit = [this, line, field]
	{
		if (!line->isModified())
			return;
		line->setModified(false);
		QStringList list;
		for (const auto& part : line->text().split(','))
			if (const auto name = part.trimmed();
				!name.isEmpty() && !list.contains(name))
				list.append(name);
		change(field, list);
		line->setText((preferences().*field).join(", "));
	};
	connect(line, &QLineEdit::editingFinished, this, commit);
	row.commit = commit;
	row.refresh = [line, field]
	{
		if (!line->isModified())
			line->setText((preferences().*field).join(", "));
	};
	return row;
}

void PreferenceWindow::general()
{
	using P = Preferences;
	page(QT_TR_NOOP("General"));
	section(QT_TR_NOOP("Saving"));
	toggle(&P::autoSave,
		   QT_TR_NOOP("Save automatically"),
		   QT_TR_NOOP(
			 "Saves notes that already have a file. New notes need one save by "
			 "you first."));
	number(&P::autoSaveSeconds,
		   QT_TR_NOOP("Save after"),
		   1,
		   P::maxSaveSeconds,
		   QT_TR_NOOP("%1 s"),
		   QT_TR_NOOP("Time without changes before a note is saved."))
	  .matters = [](const P& p) { return p.autoSave; };
	section(QT_TR_NOOP("Startup"));
	choice(
	  &P::startUp,
	  QT_TR_NOOP("At startup"),
	  Choices{ { "restore", QT_TR_NOOP("Restore the last windows and tabs") },
			   { "lastFolder", QT_TR_NOOP("Open the last folder") },
			   { "folder", QT_TR_NOOP("Open a certain folder") },
			   { "blank", QT_TR_NOOP("Start with an empty note") } });
	text(&P::startFolder,
		 QT_TR_NOOP("Folder"),
		 QT_TR_NOOP("No folder"),
		 &folderProblem,
		 {},
		 QT_TR_NOOP("Choose…"))
	  .matters = [](const P& p) { return p.startUp == "folder"; };
	section(QT_TR_NOOP("Opening files"));
	choice(&P::openMode,
		   QT_TR_NOOP("Open notes for"),
		   Choices{ { "edit", QT_TR_NOOP("Editing") },
					{ "read", QT_TR_NOOP("Reading only") } });
	toggle(&P::filesInNewWindow, QT_TR_NOOP("Open files in a new window"));
	toggle(&P::foldersInNewWindow, QT_TR_NOOP("Open folders in a new window"));
	toggle(&P::previewTabs,
		   QT_TR_NOOP("Preview files from the sidebar in one tab"),
		   QT_TR_NOOP(
			 "The tab stays open once you edit the note or double-click the "
			 "file."));
	toggle(&P::showTabBar, QT_TR_NOOP("Show the tab bar"));
	section(QT_TR_NOOP("Sidebar"));
	toggle(&P::openedFilesInSidebar,
		   QT_TR_NOOP("Show open files above the folders"));
	toggle(&P::revealInSidebar,
		   QT_TR_NOOP("Show the current note in the file tree"));
	choice(&P::sortBy,
		   QT_TR_NOOP("Sort files by"),
		   Choices{ { "title", QT_TR_NOOP("Name") },
					{ "created", QT_TR_NOOP("Date created") },
					{ "modified", QT_TR_NOOP("Date changed") } });
	toggle(&P::sortDescending, QT_TR_NOOP("Sort in descending order"));
	names(
	  &P::treeExclusions,
	  QT_TR_NOOP("Hide in file tree"),
	  QT_TR_NOOP(
		"Names or patterns, separated by commas. For example: build, *.tmp"));
	choice(&P::outlineSide,
		   //: Label before a choice of "Left" or "Right"
		   QT_TR_NOOP("Outline on the"),
		   Choices{ { "left", QT_TRANSLATE_NOOP3("", "Left", "side") },
					{ "right", QT_TRANSLATE_NOOP3("", "Right", "side") } });
	toggle(&P::wrapOutline, QT_TR_NOOP("Wrap long headings in the outline"));
	section(QT_TR_NOOP("Other"));
	number(&P::wordsPerMinute,
		   QT_TR_NOOP("Reading speed"),
		   1,
		   P::maxReadingSpeed,
		   QT_TR_NOOP("%1 words per minute"));
	Choices known{ { QString{}, QT_TR_NOOP("System language") } };
	for (const auto& language : translation::languages())
		known.append({ language.code, Label::name(language.name) });
	choice(&P::language,
		   QT_TR_NOOP("Language"),
		   known,
		   QT_TR_NOOP("The window uses it when Marketta starts again."));
	toggle(&P::pandoc,
		   QT_TR_NOOP("Show Pandoc import and export"),
		   QT_TR_NOOP("Needs the Pandoc program on this computer."));
}
void PreferenceWindow::editing()
{
	using P = Preferences;
	page(QT_TR_NOOP("Editor"));
	section(QT_TR_NOOP("Text"));
	font(&P::fontFamily, QT_TR_NOOP("Font"), QT_TR_NOOP("Font of the theme"));
	number(&P::fontSize,
		   QT_TR_NOOP("Text size"),
		   P::minText,
		   P::maxText,
		   QT_TR_NOOP("%1 px"));
	auto height = new QDoubleSpinBox(this);
	height->setRange(P::minLineHeight, P::maxLineHeight);
	height->setSingleStep(0.05);
	height->setDecimals(2);
	height->setKeyboardTracking(false);
	height->setFocusPolicy(Qt::StrongFocus);
	height->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	height->installEventFilter(this);
	connect(height,
			&QDoubleSpinBox::valueChanged,
			this,
			[this](double value) { change(&Preferences::lineHeight, value); });
	auto& tall =
	  add(height, nameOf(&P::lineHeight), QT_TR_NOOP("Line height"), {});
	tall.refresh = [height]
	{
		const QSignalBlocker quiet(height);
		height->setValue(preferences().lineHeight);
	};
	tall.commit = [height] { height->interpretText(); };
	text(&P::lineWidth,
		 QT_TR_NOOP("Line width"),
		 QT_TRANSLATE_NOOP3("", "Automatic", "line width"),
		 &widthProblem,
		 QT_TR_NOOP("For example 80ch for 80 characters, 900px or 70%."));
	toggle(&P::rightToLeft,
		   QT_TR_NOOP("Write from right to left"),
		   QT_TR_NOOP("Code blocks keep their direction."));
	toggle(&P::hideScrollBar, QT_TR_NOOP("Hide the scroll bar"));
	section(QT_TR_NOOP("Code"));
	font(&P::codeFontFamily,
		 QT_TR_NOOP("Code font"),
		 QT_TR_NOOP("Usual code font"));
	number(&P::codeFontSize,
		   QT_TR_NOOP("Code size"),
		   P::minText,
		   P::maxCodeText,
		   QT_TR_NOOP("%1 px"));
	toggle(&P::codeLineNumbers,
		   QT_TR_NOOP("Show line numbers beside code blocks"));
	toggle(&P::sourceLineNumbers,
		   QT_TR_NOOP("Show line numbers in source code mode"));
	toggle(
	  &P::trimCodeBlocks,
	  QT_TR_NOOP("Remove empty lines at the start and end of code blocks"));
	section(QT_TR_NOOP("Typing"));
	number(&P::tabWidth,
		   QT_TR_NOOP("Tab width"),
		   1,
		   P::maxTabWidth,
		   QT_TR_NOOP("%1 spaces"),
		   QT_TR_NOOP(
			 "The Tab key inserts this many spaces. List items always move by "
			 "two."));
	toggle(&P::pairBrackets, QT_TR_NOOP("Close brackets"));
	toggle(&P::pairQuotes, QT_TR_NOOP("Close quotes"));
	toggle(&P::pairMarkdown,
		   QT_TR_NOOP("Close Markdown marks such as * and `"));
	toggle(&P::quickInsert,
		   QT_TR_NOOP("Offer blocks to insert after typing /"));
	toggle(&P::formatPopup,
		   QT_TR_NOOP("Show formatting buttons over selected text"));
	toggle(&P::autoCheckTasks, QT_TR_NOOP("Check related tasks together"));
	section(QT_TR_NOOP("Files"));
	Choices codecs;
	for (const auto& entry : encodings::available())
		codecs.append({ entry.id, encodings::title(entry) });
	choice(&P::defaultEncoding, QT_TR_NOOP("Encoding of new notes"), codecs);
	toggle(&P::guessEncoding, QT_TR_NOOP("Detect the encoding of files"));
	choice(&P::defaultLineEnding,
		   QT_TR_NOOP("Line endings of new notes"),
		   Choices{ { "lf", QT_TR_NOOP("LF (macOS and Linux)") },
					{ "crlf", QT_TR_NOOP("CRLF (Windows)") } });
	choice(
	  &P::trailingNewline,
	  QT_TR_NOOP("End of file"),
	  QList<std::pair<int, Label>>{ { 2, QT_TR_NOOP("Keep as typed") },
									{ 1, QT_TR_NOOP("End with one new line") },
									{ 0, QT_TR_NOOP("Remove empty lines") } });
}
void PreferenceWindow::markdown()
{
	using P = Preferences;
	page(QT_TR_NOOP("Markdown"));
	section(QT_TR_NOOP("Writing"));
	choice(&P::bulletMarker,
		   QT_TR_NOOP("Bullets"),
		   Choices{ { "-", QT_TR_NOOP("- Item") },
					{ "*", QT_TR_NOOP("* Item") },
					{ "+", QT_TR_NOOP("+ Item") } });
	choice(&P::orderedDelimiter,
		   QT_TR_NOOP("Numbers"),
		   Choices{ { ".", QT_TR_NOOP("1. Item") },
					{ ")", QT_TR_NOOP("1) Item") } });
	choice(
	  &P::headingStyle,
	  QT_TR_NOOP("Headings"),
	  Choices{ { "atx", QT_TR_NOOP("# Heading") },
			   { "setext", QT_TR_NOOP("Underlined, for levels 1 and 2") } });
	choice(&P::frontMatterType,
		   QT_TR_NOOP("Front matter"),
		   Choices{ { "-", QT_TR_NOOP("YAML between ---") },
					{ "+", QT_TR_NOOP("TOML between +++") },
					{ ";", QT_TR_NOOP("JSON between ;;;") },
					{ "{", QT_TR_NOOP("JSON between braces") } });
	toggle(&P::looseLists,
		   QT_TR_NOOP("Put an empty line between new list items"));
	section(QT_TR_NOOP("Syntax"));
	toggle(&P::superSubScript,
		   QT_TR_NOOP("Superscript x^2^ and subscript H~2~O"));
	toggle(&P::footnotes, QT_TR_NOOP("Footnotes [^1]"));
	toggle(&P::highlight, QT_TR_NOOP("Highlight ==text=="));
	toggle(&P::alerts, QT_TR_NOOP("Alerts > [!NOTE]"));
	toggle(&P::renderHtml, QT_TR_NOOP("Show HTML as formatted text"));
	toggle(
	  &P::cjkEmphasis,
	  QT_TR_NOOP("Emphasis next to Chinese, Japanese and Korean punctuation"));
	toggle(&P::softBreakAsSpace,
		   QT_TR_NOOP("Show a single line break as a space"),
		   QT_TR_NOOP("The line break stays in the file."));
	toggle(&P::fancyLists, QT_TR_NOOP("Letters and Roman numerals in lists"));
	toggle(&P::inlineDiff, QT_TR_NOOP("Changes {+added+} and [-removed-]"));
	toggle(&P::multilineQuotes, QT_TR_NOOP("Quotes between >>> lines"));
	section(QT_TR_NOOP("Math"));
	toggle(&P::mathDollars, QT_TR_NOOP("Between dollar signs $x$"));
	toggle(&P::mathGfm, QT_TR_NOOP("As on GitHub $`x`$ and ```math"));
	toggle(
	  &P::mathSingleBackslash,
	  QT_TR_NOOP("Between \\( and \\)"),
	  QT_TR_NOOP("Escaped brackets such as \\[TODO\\] then become formulas."));
	toggle(&P::mathDoubleBackslash, QT_TR_NOOP("Between \\\\( and \\\\)"));
	section(QT_TR_NOOP("Diagrams"));
	Choices looks;
	for (const auto& name : Mermaid::themes())
	{
		auto label = QString(name).replace('-', ' ');
		label[0] = label.at(0).toUpper();
		looks.append({ name, Label::name(label) });
	}
	choice(&P::mermaidLight, QT_TR_NOOP("Mermaid in light themes"), looks);
	choice(&P::mermaidDark, QT_TR_NOOP("Mermaid in dark themes"), looks);
	text(
	  &P::plantumlServer,
	  QT_TR_NOOP("PlantUML server"),
	  QT_TR_NOOP("None"),
	  &serverProblem,
	  QT_TR_NOOP(
		"Privacy: the text of your PlantUML diagrams is sent to this server, "
		"which draws them. Leave it empty to send nothing."));
}
void PreferenceWindow::themes()
{
	using P = Preferences;
	page(QT_TR_NOOP("Theme"));
	auto box = new QComboBox(this);
	box->setFocusPolicy(Qt::StrongFocus);
	box->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
	box->installEventFilter(this);
	QString words;
	for (const auto& item : std::as_const(hooks.themes))
	{
		box->addItem(item ? item->text() : QString{});
		words += ' ' + box->itemText(box->count() - 1);
	}
	connect(box,
			&QComboBox::activated,
			this,
			[this](int index)
			{
				if (const auto item = hooks.themes.value(index))
					item->trigger();
			});
	auto& row = add(box, "theme", QT_TR_NOOP("Theme"), {});
	row.words += words;
	row.refresh = [this, box]
	{
		for (int i = 0; i < hooks.themes.size(); ++i)
			if (hooks.themes.at(i) && hooks.themes.at(i)->isChecked())
				box->setCurrentIndex(i);
	};
	for (const auto& item : std::as_const(hooks.themes))
		if (item)
			connect(item, &QAction::toggled, this, row.refresh);
	toggle(&P::followSystemTheme,
		   QT_TR_NOOP("Follow the light and dark mode of the system"));
	Choices all;
	for (const auto& theme : ::themes())
		all.append({ theme.name, Label::name(theme.name) });
	const auto matters = [](const P& p) { return p.followSystemTheme; };
	choice(&P::lightTheme, QT_TR_NOOP("In light mode"), all).matters = matters;
	choice(&P::darkTheme, QT_TR_NOOP("In dark mode"), all).matters = matters;
}
void PreferenceWindow::images()
{
	using P = Preferences;
	page(QT_TR_NOOP("Images"));
	choice(&P::imageAction,
		   QT_TR_NOOP("When you add an image"),
		   Choices{ { "path", QT_TR_NOOP("Link to the file where it is") },
					{ "folder", QT_TR_NOOP("Copy it to the image folder") },
					{ "upload", QT_TR_NOOP("Upload it") } },
		   QT_TR_NOOP(
			 "Images you paste are always stored, since they have no file."));
	text(&P::imageFolder,
		 QT_TR_NOOP("Image folder"),
		 Label::name("assets"),
		 &imageFolderProblem,
		 QT_TR_NOOP(
		   "A folder beside the note. ${filename} stands for the name of the "
		   "note."));
	text(
	  &P::uploader,
	  QT_TR_NOOP("Upload program"),
	  QT_TR_NOOP("Path of PicGo"),
	  &programProblem,
	  QT_TR_NOOP(
		"Privacy: this program sends your images to the service it is set up "
		"for. Others may be able to see them there. Marketta runs it only "
		"to upload images you add."),
	  QT_TR_NOOP("Choose…"))
	  .matters = [](const P& p) { return p.imageAction == "upload"; };
	toggle(&P::remoteImages,
		   QT_TR_NOOP("Load images from the web"),
		   QT_TR_NOOP(
			 "Privacy: opening a note then contacts the servers of its images. "
			 "They learn your network address and when you read the note."));
}
void PreferenceWindow::search()
{
	using P = Preferences;
	page(QT_TR_NOOP("Search"));
	names(&P::searchExclusions,
		  //: Label of a field: files that the search skips
		  QT_TR_NOOP("Skip"),
		  QT_TR_NOOP(
			"Names or patterns of files and folders, separated by commas."));
	number(&P::searchMaxMegabytes,
		   QT_TR_NOOP("Largest file"),
		   1,
		   1024,
		   QT_TR_NOOP("%1 MB"));
	toggle(&P::searchHidden, QT_TR_NOOP("Search hidden files and folders"));
	toggle(&P::searchIgnoreFiles,
		   QT_TR_NOOP("Search files that .gitignore excludes"));
	toggle(&P::searchFollowLinks, QT_TR_NOOP("Follow symbolic links"));
}
void PreferenceWindow::spelling()
{
	page(QT_TR_NOOP("Spelling"));
	const bool available = systemSpellChecker() != nullptr;
	toggle(
	  &Preferences::spelling,
	  QT_TR_NOOP("Check spelling while you type"),
	  available
		? QT_TR_NOOP(
			"Uses the checker and the dictionaries of macOS. Right-click a "
			"marked word for suggestions.")
		: QT_TR_NOOP("Not available on this system."))
	  .matters = [available](const Preferences&) { return available; };
}
void PreferenceWindow::shortcuts()
{
	page(QT_TR_NOOP("Shortcuts"));
	auto button = new QPushButton(tr("Edit Shortcuts…"), this);
	button->setAutoDefault(false);
	button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
	add(button,
		"shortcuts",
		QT_TR_NOOP("Keyboard shortcuts"),
		QT_TR_NOOP(
		  "Change the keys of any command, or give keys to a command without "
		  "them."));
	connect(button,
			&QPushButton::clicked,
			this,
			[this]
			{
				if (hooks.shortcuts)
					hooks.shortcuts();
			});
}

PreferenceWindow& Window::showPreferences()
{
	if (!preferenceWindow)
	{
		// Without a parent it does not stay in front of the note, so a change
		// can be seen there.
		preferenceWindow = new PreferenceWindow(
		  { themeActions, [this] { editShortcuts(); } }, !isolated);
		preferenceWindow->setAttribute(Qt::WA_DeleteOnClose);
		preferenceWindow->setTheme(theme());
		connect(this,
				&QObject::destroyed,
				preferenceWindow,
				[panel = preferenceWindow] { delete panel; });
	}
	preferenceWindow->show();
	preferenceWindow->raise();
	preferenceWindow->activateWindow();
	return *preferenceWindow;
}
QAction* Window::option(QMenu* menu,
						const Label& label,
						bool Preferences::* field)
{
	const auto command = item(menu, label);
	command->setCheckable(true);
	command->setChecked(preferences().*field);
	connect(command,
			&QAction::toggled,
			this,
			[this, field](bool wanted)
			{
				auto next = preferences();
				next.*field = wanted;
				PreferenceStore::instance().set(next, !isolated);
			});
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			command,
			[command, field] { command->setChecked(preferences().*field); });
	return command;
}
void Window::followPreferences()
{
	const auto useImages = []
	{
		const auto& now = preferences();
		Editor::images.copy = now.imageAction == "folder";
		if (md::imageFolder(now.imageFolder, {}))
			Editor::images.folder = now.imageFolder;
	};
	const auto syncMenus = [this]
	{
		readingSpeed = preferences().wordsPerMinute;
		resumeAction->setChecked(preferences().startUp == "restore");
		copyAction->setChecked(preferences().imageAction == "folder");
	};
	syncMenus();
	if (!isolated)
		useImages();
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			[this, syncMenus, useImages](const Preferences& before)
			{
				const auto& now = preferences();
				syncMenus();
				if (now.imageAction != before.imageAction ||
					now.imageFolder != before.imageFolder)
					useImages();
				if (now.wordsPerMinute != before.wordsPerMinute)
					updateInfo();
				if (now.autoSave != before.autoSave ||
					now.autoSaveSeconds != before.autoSaveSeconds)
					emit autoSaveChanged();
			});
}
void Window::saveLater(Editor& page)
{
	// The delay starts again at each change of the text. Moving the cursor
	// changes only formats, which the revision tells apart.
	auto timer = new QTimer(&page);
	timer->setSingleShot(true);
	timer->setObjectName("autoSave");
	connect(timer, &QTimer::timeout, this, [this, &page] { autoSave(page); });
	const auto start = [timer, &page]
	{
		if (preferences().autoSave && page.document()->isModified())
			timer->start(1000 * preferences().autoSaveSeconds);
		else
			timer->stop();
	};
	connect(this, &Window::autoSaveChanged, timer, start);
	connect(page.document(), &QTextDocument::modificationChanged, timer, start);
	connect(page.document(),
			&QTextDocument::contentsChanged,
			timer,
			[start, &page, seen = page.document()->revision()]() mutable
			{
				if (std::exchange(seen, page.document()->revision()) !=
					page.document()->revision())
					start();
			});
}
void Window::autoSave(Editor& page)
{
	if (isolated || !preferences().autoSave || !page.document()->isModified() ||
		page.path.isEmpty() || page.isReadOnly())
		return;
	write(page, false, true);
}
