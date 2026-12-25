#include "fileui.h"
#include "mediatools.h"
#include "openwith.h"
#include "preferences.h"
#include "window.h"
#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>

namespace
{
void identify(QAction& action, const Label& label)
{
	action.setProperty("english", label.english);
	// macOS moves commands that begin with words such as "Options" into the
	// application menu. Other languages can have such a word anywhere. Only the
	// commands for the clipboard need this, for the system's own dialogs.
	static const QStringList known{ "Cut", "Copy", "Paste", "Select All" };
	if (label.shown != label.english && !known.contains(label.english))
		action.setMenuRole(QAction::NoRole);
}
} // namespace

QMenu* Window::submenu(QMenuBar* bar, const Label& label)
{
	const auto menu = bar->addMenu(label.shown);
	identify(*menu->menuAction(), label);
	return menu;
}
QMenu* Window::submenu(QMenu* parent, const Label& label)
{
	const auto menu = parent->addMenu(label.shown);
	identify(*menu->menuAction(), label);
	return menu;
}
QAction* Window::item(QMenu* menu, const Label& label)
{
	const auto action = menu->addAction(label.shown);
	identify(*action, label);
	return action;
}
QAction* Window::action(QMenu* menu,
						const Label& label,
						const QString& shortcut,
						const Operation& fn)
{
	const auto command = item(menu, label);
	if (!shortcut.isEmpty())
		command->setShortcut(
		  QKeySequence::fromString(shortcut, QKeySequence::PortableText));
	connect(command,
			&QAction::triggered,
			this,
			[w = QPointer(this), fn]
			{
				if (w)
					fn(*w);
			});
	return command;
}
QAction* Window::editing(QMenu* menu,
						 const Label& label,
						 const QString& key,
						 const EditAction& fn)
{
	return action(menu,
				  label,
				  key,
				  [fn](Window& w)
				  {
					  auto& e = w.editor();
					  e.setFocus();
					  if (!e.isReadOnly())
						  fn(e);
				  });
}
void Window::buildMenus()
{
#ifdef Q_OS_MACOS
	// The menus are in the system's bar. Without one, as in tests, their
	// shortcuts must still work, and those need a bar that is not hidden.
	if (QGuiApplication::platformName() != "cocoa")
		menuBar()->setFixedHeight(0);
#endif
	auto file = submenu(menuBar(), QT_TR_NOOP("&File"));
	//: Menu command: makes an empty note
	auto fresh =
	  action(file, QT_TR_NOOP("New"), "Ctrl+N", &Window::newDocument);
	fresh->setShortcuts({ QKeySequence("Ctrl+N"), QKeySequence("Ctrl+T") });
	action(file, QT_TR_NOOP("New Window"), "Ctrl+Shift+N", &Window::newWindow);
	auto open =
	  action(file, QT_TR_NOOP("Open…"), "Ctrl+O", &Window::chooseFile);
	auto quick = action(
	  file, QT_TR_NOOP("Open Quickly…"), "Ctrl+Shift+O", &Window::quickOpen);
	auto openDir = action(file,
						  QT_TR_NOOP("Open Folder…"),
						  "Ctrl+Shift+Alt+O",
						  [](Window& w) { w.chooseFolder(); });
	action(file,
		   QT_TR_NOOP("Add Folder to Window…"),
		   {},
		   [](Window& w) { w.chooseFolder(true); });
	recentItems = submenu(file, QT_TR_NOOP("Open Recent"));
	connect(recentItems, &QMenu::aboutToShow, this, &Window::recentMenu);
	action(file, QT_TR_NOOP("Clear Recent"), {}, &Window::clearRecent);
	file->addSeparator();
	auto saveItem = action(file, QT_TR_NOOP("Save"), "Ctrl+S", &Window::save);
	auto saveCopy =
	  action(file, QT_TR_NOOP("Save As…"), "Ctrl+Shift+S", &Window::saveAs);
	action(file,
		   QT_TR_NOOP("Save All"),
		   "Ctrl+Alt+S",
		   [](Window& w)
		   {
			   for (int i = 0; i < w.tabs->count(); ++i)
			   {
				   auto page = static_cast<Editor*>(w.tabs->widget(i));
				   if (page->document()->isModified() && !w.write(*page, false))
					   break;
			   }
		   });
	file->addSeparator();
	saveTimer = option(file, QT_TR_NOOP("Auto Save"), &Preferences::autoSave);
	action(file,
		   QT_TR_NOOP("Auto Save Delay…"),
		   {},
		   [](Window& w)
		   {
			   bool ok = false;
			   const int seconds =
				 QInputDialog::getInt(&w,
									  tr("Auto Save Delay"),
									  tr("Seconds from the last change"),
									  preferences().autoSaveSeconds,
									  1,
									  Preferences::maxSaveSeconds,
									  1,
									  &ok);
			   if (!ok)
				   return;
			   auto next = preferences();
			   next.autoSaveSeconds = seconds;
			   PreferenceStore::instance().set(next, !w.isolated);
		   });
	auto resume = item(file, QT_TR_NOOP("Restore Windows at Startup"));
	resume->setCheckable(true);
	resumeAction = resume;
	connect(resume,
			&QAction::triggered,
			this,
			[this](bool wanted)
			{
				auto next = preferences();
				if (wanted != (next.startUp == "restore"))
					next.startUp = wanted ? "restore" : "blank";
				PreferenceStore::instance().set(next, !isolated);
			});
	if (MarkdownHandler::instance().available())
		action(file,
			   QT_TR_NOOP("Make Default for Markdown Files"),
			   {},
			   [](Window& w) { w.useForMarkdown(); });
	file->addSeparator();
	buildFileItems(*file);
	auto publish = submenu(file, QT_TR_NOOP("Export"));
	action(publish,
		   QT_TR_NOOP("PDF…"),
		   {},
		   [](Window& w) { w.exportTo(Output::Pdf); });
	action(publish,
		   QT_TR_NOOP("HTML…"),
		   {},
		   [](Window& w) { w.exportTo(Output::Html); });
	action(publish,
		   QT_TR_NOOP("HTML Without Styles…"),
		   {},
		   [](Window& w) { w.exportTo(Output::Bare); });
	action(publish,
		   QT_TR_NOOP("Plain Text…"),
		   {},
		   [](Window& w) { w.exportTo(Output::Text); });
	publish->addSeparator();
	action(
	  publish, QT_TR_NOOP("Export Options…"), {}, &Window::chooseExportOptions);
	action(
	  publish, QT_TR_NOOP("Custom Style Sheet…"), {}, &Window::chooseStyle);
	action(publish,
		   QT_TR_NOOP("Open Export Themes Folder"),
		   {},
		   &Window::openExportThemes);
	action(file, QT_TR_NOOP("Print…"), "Ctrl+P", &Window::print);
	file->addSeparator();
	action(file, QT_TR_NOOP("Preferences…"), "Ctrl+,", &Window::showPreferences)
	  ->setMenuRole(QAction::PreferencesRole);
	file->addSeparator();
	action(file,
		   QT_TR_NOOP("Close"),
		   "Ctrl+W",
		   [](Window& w) { w.closeTab(w.tabs->currentIndex()); });
	action(file, QT_TR_NOOP("Quit"), "Ctrl+Q", [](Window& w) { w.close(); })
	  ->setMenuRole(QAction::QuitRole);

	auto edit = submenu(menuBar(), QT_TR_NOOP("&Edit"));
	action(edit,
		   QT_TR_NOOP("Undo"),
		   "Ctrl+Z",
		   [](Window& w)
		   {
			   if (auto line =
					 qobject_cast<QLineEdit*>(QApplication::focusWidget()))
				   line->undo();
			   else
				   w.editor().undo();
		   });
	action(edit,
		   QT_TR_NOOP("Redo"),
		   "Ctrl+Shift+Z",
		   [](Window& w)
		   {
			   if (auto line =
					 qobject_cast<QLineEdit*>(QApplication::focusWidget()))
				   line->redo();
			   else
				   w.editor().redo();
		   });
	edit->addSeparator();
	action(edit,
		   QT_TR_NOOP("Cut"),
		   "Ctrl+X",
		   [](Window& w)
		   {
			   if (auto line =
					 qobject_cast<QLineEdit*>(QApplication::focusWidget()))
				   line->cut();
			   else
				   w.editor().cut();
		   });
	action(edit,
		   QT_TR_NOOP("Copy"),
		   "Ctrl+C",
		   [](Window& w)
		   {
			   if (auto line =
					 qobject_cast<QLineEdit*>(QApplication::focusWidget()))
				   line->copy();
			   else
				   w.editor().copyRich();
		   });
	action(edit,
		   QT_TR_NOOP("Paste"),
		   "Ctrl+V",
		   [](Window& w)
		   {
			   if (auto line =
					 qobject_cast<QLineEdit*>(QApplication::focusWidget()))
				   line->paste();
			   else
				   w.editor().pasteRich();
		   });
	editing(edit,
			QT_TR_NOOP("Paste as Plain Text"),
			"Ctrl+Shift+V",
			[](Editor& e) { e.pasteText(QApplication::clipboard()->text()); });
	edit->addSeparator();
	action(edit,
		   QT_TR_NOOP("Copy as Markdown"),
		   "Ctrl+Shift+C",
		   [](Window& w) { w.editor().copyStyled(false); });
	action(edit,
		   QT_TR_NOOP("Copy as Plain Text"),
		   {},
		   [](Window& w) { w.editor().copyPlain(); });
	action(edit,
		   QT_TR_NOOP("Copy as HTML Code"),
		   {},
		   [](Window& w) { w.editor().copyStyled(true); });
	edit->addSeparator();
	action(edit,
		   QT_TR_NOOP("Select All"),
		   "Ctrl+A",
		   [](Window& w)
		   {
			   if (auto line =
					 qobject_cast<QLineEdit*>(QApplication::focusWidget()))
				   line->selectAll();
			   else
				   w.editor().selectAll();
		   });
	action(edit,
		   QT_TR_NOOP("Select Word"),
		   "Ctrl+D",
		   [](Window& w)
		   {
			   auto c = w.editor().textCursor();
			   c.select(QTextCursor::WordUnderCursor);
			   w.editor().setTextCursor(c);
		   });
	action(edit,
		   QT_TR_NOOP("Select Line"),
		   "Ctrl+L",
		   [](Window& w)
		   {
			   auto c = w.editor().textCursor();
			   c.select(QTextCursor::LineUnderCursor);
			   w.editor().setTextCursor(c);
		   });
	edit->addSeparator();
	auto findItem = action(edit,
						   QT_TR_NOOP("Find…"),
						   "Ctrl+F",
						   [](Window& w) { w.showFind(false); });
	action(edit,
		   QT_TR_NOOP("Find and Replace…"),
		   "Ctrl+Alt+F",
		   [](Window& w) { w.showFind(true); });
	action(
	  edit, QT_TR_NOOP("Find Next"), "Ctrl+G", [](Window& w) { w.findText(); });
	action(edit,
		   QT_TR_NOOP("Find Previous"),
		   "Ctrl+Shift+G",
		   [](Window& w) { w.findText(true); });
	action(edit,
		   QT_TR_NOOP("Search Files"),
		   "Ctrl+Shift+F",
		   [](Window& w) { w.searchFiles(); });
	edit->addSeparator();
	if (auto checker = spellingAllowed ? systemSpellChecker() : nullptr)
	{
		auto spelling =
		  option(edit, QT_TR_NOOP("Check Spelling"), &Preferences::spelling);
		const auto check = [this, checker](bool wanted)
		{
			Editor::setSpelling(wanted ? checker : nullptr);
			if (tabs && tabs->currentWidget())
				editor().viewport()->update();
		};
		connect(spelling, &QAction::toggled, this, check);
		check(spelling->isChecked());
	}
	crlfAction = action(edit,
						QT_TR_NOOP("Windows Line Endings"),
						{},
						[](Window& w)
						{
							w.editor().setEndings({});
							w.editor().saved.crlf = w.crlfAction->isChecked();
							w.editor().document()->setModified(true);
							w.updateInfo();
						});
	crlfAction->setCheckable(true);
	finalNewlineAction = action(edit,
								QT_TR_NOOP("Insert Final New Line on Save"),
								{},
								[](Window& w)
								{
									w.editor().saved.finalNewline =
									  w.finalNewlineAction->isChecked();
									w.editor().document()->setModified(true);
									w.updateInfo();
								});
	finalNewlineAction->setCheckable(true);
	auto paragraph = submenu(menuBar(), QT_TR_NOOP("&Paragraph"));
	for (int i = 1; i <= 6; ++i)
	{
		const auto n = QString::number(i);
		editing(paragraph,
				Label(QT_TR_NOOP("Heading %1")).arg(n),
				"Ctrl+" + n,
				[i](Editor& e) { e.makeHeading(i); });
	}
	editing(paragraph,
			QT_TR_NOOP("Paragraph"),
			"Ctrl+0",
			[](Editor& e) { e.makeHeading(0); });
	for (int step : { -1, 1 })
	{
		editing(paragraph,
				step < 0 ? QT_TR_NOOP("Decrease Heading Level")
						 : QT_TR_NOOP("Increase Heading Level"),
				step < 0 ? "Ctrl+-" : "Ctrl+=",
				[step](Editor& e) { e.shiftHeading(step); });
	}
	paragraph->addSeparator();
	table = submenu(paragraph, QT_TR_NOOP("Table"));
	action(
	  table, QT_TR_NOOP("Insert Table…"), "Ctrl+Alt+T", &Window::tableDialog);
	auto command = [w = QPointer(this)](
					 const Label& name, const QString& shortcut, TableOp op)
	{
		if (w)
			w->editing(
			  w->table, name, shortcut, [op](Editor& e) { e.editTable(op); });
	};
	table->addSeparator();
	command(QT_TR_NOOP("Add Row Above"), {}, TableOp::AddRowBefore);
	command(QT_TR_NOOP("Add Row Below"), "Ctrl+Return", TableOp::AddRow);
	command(
	  QT_TR_NOOP("Remove Row"), "Ctrl+Shift+Backspace", TableOp::RemoveRow);
	table->addSeparator();
	command(QT_TR_NOOP("Add Column Before"), {}, TableOp::AddColumnBefore);
	command(QT_TR_NOOP("Add Column After"), {}, TableOp::AddColumn);
	command(QT_TR_NOOP("Remove Column"), {}, TableOp::RemoveColumn);
	table->addSeparator();
	command(QT_TR_NOOP("Move Row Up"), "Ctrl+Meta+Up", TableOp::Up);
	command(QT_TR_NOOP("Move Row Down"), "Ctrl+Meta+Down", TableOp::Down);
	command(
	  QT_TR_NOOP("Move Column Left"), "Ctrl+Meta+Left", TableOp::ShiftLeft);
	command(
	  QT_TR_NOOP("Move Column Right"), "Ctrl+Meta+Right", TableOp::ShiftRight);
	table->addSeparator();
	command(QT_TR_NOOP("Align Left"), {}, TableOp::Left);
	command(QT_TR_NOOP("Align Center"), {}, TableOp::Center);
	command(QT_TR_NOOP("Align Right"), {}, TableOp::Right);
	auto lists = submenu(paragraph, QT_TR_NOOP("List"));
	editing(lists,
			QT_TR_NOOP("Ordered List"),
			"Ctrl+Alt+O",
			[](Editor& e) { e.makeList(md::Form::Numbers); });
	editing(lists,
			QT_TR_NOOP("Unordered List"),
			"Ctrl+Alt+U",
			[](Editor& e) { e.makeList(md::Form::Bullets); });
	editing(lists,
			QT_TR_NOOP("Task List"),
			"Ctrl+Alt+X",
			[](Editor& e) { e.makeList(md::Form::Tasks); });
	lists->addSeparator();
	editing(
	  lists, QT_TR_NOOP("Loose List Item"), "Ctrl+Alt+L", &Editor::toggleLoose);
	editing(
	  lists, QT_TR_NOOP("Toggle Task Status"), "Meta+X", &Editor::toggleTask);
	lists->addSeparator();
	editing(lists,
			QT_TR_NOOP("Indent"),
			"Ctrl+]",
			[](Editor& e) { e.indent(false); });
	editing(lists,
			QT_TR_NOOP("Outdent"),
			"Ctrl+[",
			[](Editor& e) { e.indent(true); });
	editing(paragraph,
			QT_TR_NOOP("Quote"),
			"Ctrl+Alt+Q",
			[](Editor& e) { e.prefix("> "); });
	auto alerts = submenu(paragraph, QT_TR_NOOP("Alert"));
	for (const auto& alert : md::alerts())
		editing(alerts,
				alert.title,
				{},
				[name = alert.name.toUpper()](Editor& e)
				{ e.insertBlock("> [!" + name + "]\n> "); });
	paragraph->addSeparator();
	editing(paragraph,
			QT_TR_NOOP("Code Fences"),
			"Ctrl+Alt+C",
			[](Editor& e) { e.wrap("```\n", "\n```"); });
	editing(paragraph,
			QT_TR_NOOP("Math Block"),
			"Ctrl+Alt+B",
			[](Editor& e) { e.wrap("$$\n", "\n$$"); });
	editing(
	  paragraph, QT_TR_NOOP("HTML Block"), "Ctrl+Alt+J", &Editor::insertHtml);
#ifdef Q_OS_MACOS
	auto diagrams = submenu(paragraph, QT_TR_NOOP("Mermaid Diagram"));
	const auto starter =
	  [this, diagrams](const Label& name, const QString& sample)
	{
		editing(diagrams,
				name,
				{},
				[sample](Editor& e)
				{
					const auto body = e.textCursor().selectedText().replace(
					  QChar::ParagraphSeparator, '\n');
					e.insertBlock("```mermaid\n" +
								  (body.isEmpty() ? sample : body) + "\n```\n");
				});
	};
	starter(
	  QT_TR_NOOP("Flowchart"),
	  "flowchart LR\n  A[Plan] --> B{Ready?}\n  B -->|Yes| C[Publish]\n  B -->|No| A");
	starter(
	  QT_TR_NOOP("Sequence Diagram"),
	  "sequenceDiagram\n  Alice->>Bob: Ready to go?\n  Bob-->>Alice: Yes!");
	starter(
	  QT_TR_NOOP("Pie Chart"),
	  "pie title Time spent\n  \"Planning\" : 15\n  \"Writing\" : 60\n  \"Editing\" : 25");
	starter(
	  QT_TR_NOOP("Bar Chart"),
	  "xychart-beta\n  title \"Visitors\"\n  x-axis [Mon, Tue, Wed, Thu, Fri]\n  bar [25, 40, 35, 55, 62]");
	starter(
	  QT_TR_NOOP("Line Chart"),
	  "xychart-beta\n  title \"Temperature\"\n  x-axis [Mon, Tue, Wed, Thu, Fri]\n  line "
	  "[18, 19, 22, 21, 17]");
	starter(
	  QT_TR_NOOP("Gantt Chart"),
	  "gantt\n  title Book project\n  dateFormat YYYY-MM-DD\n  section Draft\n  Outline "
	  ":a1, 2027-01-04, 3d\n  Write :after a1, 5d");
	starter(
	  QT_TR_NOOP("Mind Map"),
	  "mindmap\n  root((Travel))\n    Train\n      Tickets\n    Hotel\n      Check-in");
	starter(
	  QT_TR_NOOP("State Diagram"),
	  "stateDiagram-v2\n  [*] --> Draft\n  Draft --> Published\n  Published --> [*]");
	starter(QT_TR_NOOP("Class Diagram"),
			"classDiagram\n  Vehicle <|-- Bicycle\n  Vehicle <|-- Car");
	starter(
	  QT_TR_NOOP("Entity Relationship Diagram"),
	  "erDiagram\n  CUSTOMER ||--o{ ORDER : places\n  ORDER ||--|{ ITEM : contains");
#endif
	auto moreDiagrams = submenu(paragraph, QT_TR_NOOP("Other Diagram"));
	const auto fence =
	  [&](const Label& name, const QString& kind, const QString& sample)
	{
		return editing(moreDiagrams,
					   name,
					   {},
					   [kind, sample](Editor& e)
					   {
						   const auto body = e.textCursor().selectedText().replace(
							 QChar::ParagraphSeparator, '\n');
						   e.insertBlock("```" + kind + "\n" +
										 (body.isEmpty() ? sample : body) +
										 "\n```\n");
					   });
	};
#ifdef Q_OS_MACOS
	fence(QT_TR_NOOP("Flowchart (flowchart.js)"),
		  "flowchart",
		  "st=>start: Start\nready=>condition: Ready?\nwork=>operation: "
		  "Prepare\ne=>end: Publish\n\nst->ready\nready(yes)->e\nready(no)->"
		  "work->ready");
	fence(QT_TR_NOOP("Sequence (js-sequence-diagrams)"),
		  "sequence",
		  "Alice->Bob: Ready to go?\nNote right of Bob: Checks the list\n"
		  "Bob-->Alice: Yes!");
	fence(QT_TR_NOOP("Vega-Lite Chart"),
		  "vega-lite",
		  "{\n  \"data\": {\"values\": [\n"
		  "    {\"day\": \"Mon\", \"visitors\": 25},\n"
		  "    {\"day\": \"Tue\", \"visitors\": 40},\n"
		  "    {\"day\": \"Wed\", \"visitors\": 35}\n  ]},\n"
		  "  \"mark\": \"bar\",\n  \"encoding\": {\n"
		  "    \"x\": {\"field\": \"day\", \"type\": \"nominal\", \"sort\": "
		  "null},\n"
		  "    \"y\": {\"field\": \"visitors\", \"type\": \"quantitative\"}\n"
		  "  }\n}");
#endif
	auto plantuml = fence(Label::name("PlantUML"),
						  "plantuml",
						  "@startuml\nAlice -> Bob: Ready to go?\n"
						  "Bob --> Alice: Yes!\n@enduml");
	const auto showPlantuml = [plantuml, moreDiagrams]
	{
		const bool wanted = !preferences().plantumlServer.trimmed().isEmpty();
		plantuml->setVisible(wanted);
		plantuml->setEnabled(wanted);
#ifndef Q_OS_MACOS
		moreDiagrams->menuAction()->setVisible(wanted);
#else
		Q_UNUSED(moreDiagrams)
#endif
	};
	showPlantuml();
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			plantuml,
			showPlantuml);
	action(paragraph,
		   QT_TR_NOOP("View Diagram"),
		   {},
		   [](Window& w) { w.editor().media->run(MediaTools::Op::View); });
	paragraph->addSeparator();
	editing(paragraph,
			QT_TR_NOOP("Footnote"),
			{},
			[](Editor& e) { e.insertFootnote(); });
	editing(paragraph,
			QT_TR_NOOP("Front Matter"),
			"Ctrl+Alt+Y",
			&Editor::insertFrontMatter);
	editing(paragraph,
			QT_TR_NOOP("Horizontal Line"),
			"Ctrl+Alt+-",
			[](Editor& e) { e.insertBlock("---\n"); });
	editing(paragraph,
			QT_TR_NOOP("Table of Contents"),
			{},
			[](Editor& e) { e.insertBlock("[TOC]\n"); });
	paragraph->addSeparator();
	buildBlockMenu(paragraph);
	auto format = submenu(menuBar(), QT_TR_NOOP("F&ormat"));
	formatMenu = format;
	auto mark = [w = QPointer(this), f = QPointer(format)](
				  const Label& name, const QString& key, const QString& token)
	{
		if (w && f)
			w->editing(
			  f, name, key, [token](Editor& e) { e.wrap(token, token); });
	};
	mark(QT_TR_NOOP("Strong"), "Ctrl+B", "**");
	mark(QT_TR_NOOP("Emphasis"), "Ctrl+I", "*");
	editing(format,
			QT_TR_NOOP("Underline"),
			"Ctrl+U",
			[](Editor& e) { e.wrap("<u>", "</u>"); });
	mark(QT_TR_NOOP("Strike"), "Meta+Shift+`", "~~");
	mark(QT_TR_NOOP("Highlight"), "Ctrl+Shift+H", "==");
	format->addSeparator();
	mark(QT_TR_NOOP("Code"), "Meta+`", "`");
	mark(QT_TR_NOOP("Inline Math"), "Meta+M", "$");
	editing(
	  //: Menu command: formats the text as a key on the keyboard
	  format,
	  QT_TR_NOOP("Keyboard"),
	  {},
	  [](Editor& e) { e.wrap("<kbd>", "</kbd>"); });
	mark(QT_TR_NOOP("Superscript"), {}, "^");
	mark(QT_TR_NOOP("Subscript"), {}, "~");
	format->addSeparator();
	action(format, QT_TR_NOOP("Hyperlink…"), "Ctrl+K", &Window::insertLink);
	auto picture = submenu(format, QT_TR_NOOP("Image"));
	action(
	  picture,
	  QT_TR_NOOP("Insert Image…"),
	  "Ctrl+Meta+I",
	  [](Window& w)
	  {
		  const auto path = QFileDialog::getOpenFileName(
			&w,
			tr("Insert image"),
			w.folder,
			fileFilter(tr("Images"), "*.jpg *.jpeg *.png *.gif *.webp *.bmp"));
		  if (!path.isEmpty() && !w.editor().isReadOnly())
			  w.editor().dropImage(path);
	  });
	picture->addSeparator();
	const auto media =
	  [&](const Label& name, const QString& shortcut, MediaTools::Op op)
	{
		action(picture,
			   name,
			   shortcut,
			   [op](Window& w) { w.editor().media->run(op); });
	};
	media(QT_TR_NOOP("View Image"), {}, MediaTools::Op::View);
	media(QT_TR_NOOP("Edit Image…"), {}, MediaTools::Op::Edit);
	picture->addSeparator();
	media(QT_TR_NOOP("No Alignment"), {}, MediaTools::Op::Inline);
	media(QT_TR_NOOP("Align Left"), {}, MediaTools::Op::Left);
	media(QT_TR_NOOP("Align Center"), {}, MediaTools::Op::Center);
	media(QT_TR_NOOP("Align Right"), {}, MediaTools::Op::Right);
	picture->addSeparator();
	media(QT_TR_NOOP("Upload Image"), {}, MediaTools::Op::Upload);
	media(QT_TR_NOOP("Remove Image"), {}, MediaTools::Op::Remove);
	action(picture,
		   QT_TR_NOOP("Reload Images"),
		   {},
		   [](Window& w) { w.editor().media->reload(); });
	picture->addSeparator();
	auto copyImages =
	  item(picture, QT_TR_NOOP("Copy Images Into Image Folder"));
	copyImages->setToolTip(
	  tr("Copies images you drop or insert. Pasted images are always stored."));
	copyImages->setCheckable(true);
	copyAction = copyImages;
	connect(copyImages,
			&QAction::toggled,
			this,
			[this](bool wanted)
			{
				auto next = preferences();
				if (wanted != (next.imageAction == "folder"))
					next.imageAction = wanted ? "folder" : "path";
				PreferenceStore::instance().set(next, !isolated);
			});
	action(
	  picture,
	  QT_TR_NOOP("Image Folder…"),
	  {},
	  [](Window& w)
	  {
		  bool ok = false;
		  const auto place = QInputDialog::getText(
			&w,
			tr("Image Folder"),
			tr(
			  "Folder beside the note. ${filename} stands for the name of the note."),
			QLineEdit::Normal,
			Editor::images.folder,
			&ok);
		  if (!ok)
			  return;
		  if (!md::imageFolder(place, {}))
		  {
			  w.error(tr("Choose a folder inside the folder of the note."));
			  return;
		  }
		  auto next = preferences();
		  next.imageFolder = place.trimmed();
		  PreferenceStore::instance().set(next, !w.isolated);
	  });
	editing(format,
			QT_TR_NOOP("Emoji…"),
			"Ctrl+Alt+E",
			[](Editor& e) { e.showEmojiPicker(); });
	format->addSeparator();
	editing(format, QT_TR_NOOP("Clear Format"), "Ctrl+\\", &Editor::clearStyle);

	viewMenu = submenu(menuBar(), QT_TR_NOOP("&View"));
	action(viewMenu,
		   QT_TR_NOOP("Command Palette…"),
		   "Ctrl+Shift+P",
		   &Window::showCommands);
	viewMenu->addSeparator();
	action(viewMenu,
		   QT_TR_NOOP("Toggle Sidebar"),
		   "Ctrl+Shift+L",
		   &Window::togglePanel);
	action(viewMenu,
		   QT_TR_NOOP("Outline"),
		   "Ctrl+Meta+1",
		   [](Window& w) { w.togglePane(Pane::Outline); });
	action(viewMenu,
		   QT_TR_NOOP("Files"),
		   "Ctrl+Meta+2",
		   [](Window& w) { w.togglePane(Pane::Files); });
	action(viewMenu,
		   QT_TR_NOOP("File Tree"),
		   "Ctrl+Meta+3",
		   [](Window& w) { w.togglePane(Pane::Tree); });
	buildViewItems();
	viewMenu->addSeparator();
	action(viewMenu, QT_TR_NOOP("Word Count"), {}, &Window::wordDetails);
	alwaysShowCount =
	  action(viewMenu,
			 QT_TR_NOOP("Always Show Word Count"),
			 {},
			 [](Window& w)
			 {
				 if (!w.isolated)
					 QSettings().setValue("alwaysShowCount",
										  w.alwaysShowCount->isChecked());
				 w.updateCountVisibility();
			 });
	alwaysShowCount->setCheckable(true);
	alwaysShowCount->setChecked(
	  !isolated && QSettings().value("alwaysShowCount", false).toBool());
	action(viewMenu,
		   QT_TR_NOOP("Reading Speed…"),
		   {},
		   [](Window& w)
		   {
			   bool ok = false;
			   const int speed = QInputDialog::getInt(&w,
													  tr("Reading Speed"),
													  tr("Words per minute"),
													  w.readingSpeed,
													  1,
													  999,
													  1,
													  &ok);
			   if (ok)
			   {
				   auto next = preferences();
				   next.wordsPerMinute = speed;
				   PreferenceStore::instance().set(next, !w.isolated);
			   }
		   });
	viewMenu->addSeparator();
	action(viewMenu,
		   QT_TR_NOOP("Fold Section"),
		   "Ctrl+Alt+[",
		   [](Window& w) { w.editor().toggleFold(); });
	action(viewMenu,
		   QT_TR_NOOP("Fold All Sections"),
		   {},
		   [](Window& w) { w.editor().foldAll(true); });
	action(viewMenu,
		   QT_TR_NOOP("Unfold All Sections"),
		   {},
		   [](Window& w) { w.editor().foldAll(false); });
	viewMenu->addSeparator();
	sourceAction = action(viewMenu,
						  QT_TR_NOOP("Source Code Mode"),
						  "Ctrl+/",
						  [](Window& w) { w.setSource(!w.editor().raw); });
	focusAction =
	  action(viewMenu, QT_TR_NOOP("Focus Mode"), "F8", &Window::setFocusMode);
	typeAction = action(
	  viewMenu, QT_TR_NOOP("Typewriter Mode"), "F9", &Window::toggleTyping);
	lockAction =
	  action(viewMenu,
			 QT_TR_NOOP("Read Only"),
			 "Ctrl+Meta+R",
			 [](Window& w) { w.setReadOnly(!w.editor().isReadOnly()); });
	for (const auto& a : { sourceAction, focusAction, typeAction, lockAction })
		a->setCheckable(true);
	focusAction->setChecked(focused);
	typeAction->setChecked(centered);
	viewMenu->addSeparator();
	action(viewMenu,
		   QT_TR_NOOP("Zoom In"),
		   "Ctrl+Shift+=",
		   [](Window& w) { w.changeZoom(1); });
	action(viewMenu,
		   QT_TR_NOOP("Zoom Out"),
		   "Ctrl+Shift+-",
		   [](Window& w) { w.changeZoom(-1); });
	action(viewMenu,
		   QT_TR_NOOP("Actual Size"),
		   "Ctrl+Shift+0",
		   [](Window& w) { w.changeZoom(0); });
	viewMenu->addSeparator();
	action(viewMenu,
		   QT_TR_NOOP("Full Screen"),
		   "Ctrl+Meta+F",
		   [](Window& w)
		   {
			   if (w.isFullScreen())
				   w.showNormal();
			   else
				   w.showFullScreen();
		   });
	buildThemes();
	buildWindowMenu();
	auto help = submenu(menuBar(), QT_TR_NOOP("&Help"));
	auto sample =
	  action(help, QT_TR_NOOP("Example Document"), {}, &Window::showExample);
	action(help, QT_TR_NOOP("Keyboard Shortcuts…"), {}, &Window::editShortcuts);
	auto guide = action(
	  help,
	  QT_TR_NOOP("Writing Guide"),
	  {},
	  [](Window& w)
	  {
		  QMessageBox::information(
			&w,
			tr("Writing with Markdown"),
			tr(
			  "Start a heading with # and a space. Wrap text in ** for bold or * for emphasis. "
			  "Use - [ ] for a task, > for a quote and three backticks for code.\n\n"
			  "Click a table cell to edit it. Use Tab and Shift+Tab to move between cells. "
			  "Click a picture to edit its source. Use Command-click on a link to follow it. "
			  "Choose View > Source Code Mode to see the Markdown text.\n\n"
			  "For more actions, use the Paragraph and Format menus. Open a folder to browse your notes."));
	  });
	help->addSeparator();
	action(
	  help,
	  QT_TR_NOOP("About Marketta"),
	  {},
	  [](Window& w)
	  {
		  QMessageBox::about(
			&w,
			tr("About Marketta"),
			tr(
			  "Marketta 1.0\nA local Markdown editor built with Qt 6.\nOpen source under the MIT license."));
	  })
	  ->setMenuRole(QAction::AboutRole);
	more = new QMenu(this);
	for (auto a : { fresh, open, quick, openDir, saveItem, saveCopy })
		more->addAction(a);
	more->addMenu(publish);
	more->addSeparator();
	more->addAction(findItem);
	more->addMenu(paragraph);
	more->addMenu(format);
	more->addMenu(viewMenu);
	more->addMenu(appearance);
	more->addSeparator();
	more->addAction(sample);
	more->addAction(guide);
}
