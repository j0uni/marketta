#include "editing.h"
#include "preferences.h"
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QKeyEvent>
#include <QScrollBar>
#include <utility>

using md::Unit;

EditorTools::EditorTools(Editor* editor)
  : QObject(editor)
  , page(*editor)
{
	page.installEventFilter(this);
	page.viewport()->installEventFilter(this);
	// The handles in the margin follow the pointer there too.
	page.setMouseTracking(true);
	for (auto timer : { &selectionDelay, &hoverDelay, &leaveDelay })
		timer->setSingleShot(true);
	selectionDelay.setInterval(250);
	hoverDelay.setInterval(450);
	leaveDelay.setInterval(300);
	connect(&selectionDelay, &QTimer::timeout, this, &EditorTools::showFormats);
	connect(&hoverDelay, &QTimer::timeout, this, &EditorTools::showLink);
	connect(&leaveDelay,
			&QTimer::timeout,
			this,
			[this]
			{
				if (card && !card->editing() && !card->underMouse())
					card->hide();
			});
	connect(&page,
			&QTextEdit::textChanged,
			this,
			[this]
			{
				hideHandles();
				if (card)
					card->hide();
				suggest();
			});
	connect(&page,
			&QTextEdit::cursorPositionChanged,
			this,
			[this]
			{
				if (suggestions && !suggestions->isHidden())
					suggest();
			});
	connect(&page, &QTextEdit::selectionChanged, this, &EditorTools::settle);
	connect(page.verticalScrollBar(),
			&QScrollBar::valueChanged,
			this,
			[this]
			{
				if (!dragging)
					hideAll();
			});
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			&EditorTools::hideAll);
}
const md::BlockMap& EditorTools::blocks()
{
	const int now = page.document()->revision();
	if (!map || revision != now)
	{
		map.emplace(page.source());
		revision = now;
	}
	return *map;
}
void EditorTools::hideAll()
{
	closeSuggestions();
	hideHandles();
	selectionDelay.stop();
	hoverDelay.stop();
	if (formats)
		formats->hide();
	if (card && !card->editing())
		card->hide();
}
bool EditorTools::helping() const
{
	return dragging || (suggestions && !suggestions->isHidden()) ||
		   (formats && !formats->isHidden()) || (card && !card->isHidden());
}
void EditorTools::hideHandles()
{
	for (const auto& grip : { handle, rowGrip, columnGrip })
		if (grip)
		{
			grip->cancel();
			grip->hide();
		}
	if (marker)
		marker->hide();
	dragging = false;
}
bool EditorTools::eventFilter(QObject* target, QEvent* event)
{
	const bool text = target == page.viewport();
	switch (event->type())
	{
		case QEvent::ShortcutOverride:
			// Commands such as Find Next select text without asking for help.
			selecting = false;
			// The window also has a use for Escape.
			if (!text &&
				static_cast<QKeyEvent&>(*event).key() == Qt::Key_Escape &&
				helping())
			{
				event->accept();
				return true;
			}
			break;
		case QEvent::KeyPress:
			if (!text)
				return key(static_cast<QKeyEvent&>(*event));
			break;
		case QEvent::InputMethod:
			if (!text && !forwarding)
				return compose(static_cast<QInputMethodEvent&>(*event));
			break;
		case QEvent::MouseButtonPress:
			hideAll();
			typed = false;
			if (text)
				selecting = pressing = true;
			break;
		case QEvent::MouseButtonDblClick:
			if (text)
				selecting = pressing = true;
			break;
		case QEvent::MouseButtonRelease:
			if (text && std::exchange(pressing, false))
				settle();
			break;
		case QEvent::MouseMove:
		{
			const auto& move = static_cast<QMouseEvent&>(*event);
			if (move.buttons())
				break;
			hover(text ? move.position().toPoint()
					   : page.viewport()->mapFrom(&page,
												  move.position().toPoint()));
			break;
		}
		case QEvent::Leave:
			if (!text && !dragging)
			{
				hideHandles();
				hoverDelay.stop();
				leaveDelay.start();
			}
			break;
		case QEvent::FocusOut:
			if (!text)
			{
				pressing = false;
				hideAll();
			}
			break;
		case QEvent::Resize:
		case QEvent::Hide:
			hideAll();
			break;
		case QEvent::ReadOnlyChange:
			hideAll();
			break;
		default:
			break;
	}
	return QObject::eventFilter(target, event);
}
bool EditorTools::key(QKeyEvent& event)
{
	const auto code = event.key();
	const auto mods = event.modifiers();
	if (suggestions && !suggestions->isHidden())
	{
		const int step = code == Qt::Key_Down		? 1
						 : code == Qt::Key_Up		? -1
						 : code == Qt::Key_PageDown ? 8
						 : code == Qt::Key_PageUp	? -8
													: 0;
		if (step && !(mods & ~Qt::KeypadModifier))
		{
			suggestions->step(step);
			return true;
		}
		if (code == Qt::Key_Return || code == Qt::Key_Enter ||
			(code == Qt::Key_Tab && !mods))
		{
			suggestions->choose();
			return true;
		}
		if (code == Qt::Key_Escape)
		{
			const auto start = suggestions->property("start").toInt();
			closeSuggestions();
			dismissed = start;
			return true;
		}
	}
	if (code == Qt::Key_Escape && helping())
	{
		hideAll();
		return true;
	}
	if (code == Qt::Key_Shift || code == Qt::Key_Control ||
		code == Qt::Key_Meta || code == Qt::Key_Alt)
		return false;
	const auto text = event.text();
	const bool plain =
	  !text.isEmpty() && text.front().isPrint() &&
	  !(mods & (Qt::ControlModifier | Qt::MetaModifier));
	selecting = !plain && mods.testFlag(Qt::ShiftModifier);
	typed = plain || (code == Qt::Key_Backspace && !page.raw);
	if (plain || code == Qt::Key_Backspace || code == Qt::Key_Delete ||
		code == Qt::Key_Return || code == Qt::Key_Enter)
	{
		hideHandles();
		selectionDelay.stop();
		hoverDelay.stop();
		if (formats)
			formats->hide();
		if (card)
			card->hide();
	}
	if (page.raw || page.isReadOnly())
		return false;
	if (code == Qt::Key_Backspace && !(mods & ~Qt::ShiftModifier))
	{
		page.placeCellCursor();
		return page.unpair();
	}
	if (!plain || text.size() != 1)
		return false;
	page.placeCellCursor();
	return page.pairKey(text.front()) || page.dropPair(text.front());
}
bool EditorTools::compose(const QInputMethodEvent& event)
{
	const auto commit = event.commitString();
	if (page.raw || page.isReadOnly())
		return false;
	if (commit.isEmpty())
	{
		// Composing replaces the selection at once. A dead key may still ask
		// for a pair around it.
		const auto cursor = page.textCursor();
		if (!event.preeditString().isEmpty() && cursor.hasSelection())
			composedOver = { cursor.selectionStart(), cursor.selectedText() };
		return false;
	}
	const auto over = std::exchange(composedOver, { -1, {} });
	typed = true;
	hideHandles();
	if (commit.size() != 1 || event.replacementLength() ||
		!event.preeditString().isEmpty())
		return false;
	{
		// Take the unfinished character out of the line first.
		QInputMethodEvent done;
		forwarding = true;
		QCoreApplication::sendEvent(&page, &done);
		forwarding = false;
	}
	page.placeCellCursor();
	if (over.first >= 0 && page.textCursor().position() == over.first)
	{
		auto cursor = page.textCursor();
		cursor.joinPreviousEditBlock();
		cursor.insertText(over.second);
		cursor.setPosition(over.first);
		cursor.setPosition(over.first + int(over.second.size()),
						   QTextCursor::KeepAnchor);
		page.setTextCursor(cursor);
		const bool paired = page.pairKey(commit.front());
		if (!paired)
			cursor.insertText(commit);
		cursor.endEditBlock();
		return true;
	}
	return page.pairKey(commit.front()) || page.dropPair(commit.front());
}

// Completions

void EditorTools::closeSuggestions()
{
	if (suggestions)
		suggestions->hide();
}
bool EditorTools::lineTrigger(const QTextCursor& cursor)
{
	static const QRegularExpression slash(R"(^[ \t]*/[^/\t]{0,30}$)");
	return preferences().quickInsert && cursor.atBlockEnd() &&
		   slash.match(cursor.block().text()).hasMatch();
}
void EditorTools::suggest()
{
	const auto cursor = page.textCursor();
	const auto block = cursor.block();
	const auto line = block.text();
	int start = -1;
	bool emoji = false;
	QString filter;
	if (!cursor.hasSelection() && !page.isReadOnly() && page.pairable(block))
	{
		if (lineTrigger(cursor))
		{
			const auto slash = line.indexOf('/');
			start = block.position() + int(slash);
			filter = line.sliced(slash + 1);
		}
		else
		{
			// Two letters, so that :D stays a smiley.
			static const QRegularExpression name(
			  R"((?<![\w:/]):([a-z+\-][a-z0-9_+\-]{1,39})$)",
			  QRegularExpression::CaseInsensitiveOption);
			const auto match =
			  name.match(line.first(cursor.positionInBlock()));
			if (match.hasMatch() && !page.inVerbatim())
			{
				emoji = true;
				start = block.position() + int(match.capturedStart());
				filter = match.captured(1);
			}
		}
	}
	if (start < 0)
	{
		dismissed = -1;
		closeSuggestions();
		return;
	}
	const bool open = suggestions && !suggestions->isHidden();
	if (start == dismissed || (!open && !typed))
		return;
	auto choices = emoji ? emojiChoices(filter) : blockChoices(filter);
	if (choices.isEmpty())
	{
		closeSuggestions();
		return;
	}
	if (!suggestions)
		suggestions = new Suggestions(page);
	suggestions->setChoices(std::move(choices));
	suggestions->setProperty("start", start);
	const auto spot = page.caretRect(start).toAlignedRect().translated(
	  page.viewport()->pos());
	suggestions->showBeside(spot, false, false);
}
QList<Suggestions::Choice> EditorTools::emojiChoices(const QString& typedName)
{
	constexpr qsizetype most = 60;
	QList<Suggestions::Choice> first, rest;
	const auto name = typedName.toLower();
	for (const auto& [key, symbol] : md::emojis())
	{
		const auto at = key.indexOf(name);
		if (at < 0)
			continue;
		auto& found = at == 0 ? first : rest;
		found.append(
		  { symbol + "  " + key,
			{},
			[this, code = ":" + key + ":"]
			{
				auto cursor = page.textCursor();
				const auto line = cursor.block().text();
				int end = cursor.positionInBlock();
				const auto start = line.lastIndexOf(':', end - 1);
				if (start < 0 || page.isReadOnly())
					return;
				end += int(end < line.size() && line.at(end) == ':');
				const int base = cursor.block().position();
				cursor.setPosition(base + int(start));
				cursor.setPosition(base + end, QTextCursor::KeepAnchor);
				typed = false;
				cursor.insertText(code);
				page.setTextCursor(cursor);
			} });
	}
	std::stable_sort(first.begin(),
					 first.end(),
					 [](const auto& a, const auto& b)
					 { return a.label.size() < b.label.size(); });
	return (first + rest).mid(0, most);
}
QList<Suggestions::Choice> EditorTools::blockChoices(const QString& filter)
{
	using Make =
	  std::function<md::BlockMap::Result(const md::BlockMap&, const Unit&)>;
	QList<Suggestions::Choice> result;
	const auto add = [&](const Label& label,
						 const QString& detail,
						 const QString& also,
						 const Make& make,
						 bool table = false)
	{
		const auto wanted = filter.trimmed();
		if (!label.shown.contains(wanted, Qt::CaseInsensitive) &&
			!label.english.contains(wanted, Qt::CaseInsensitive) &&
			!also.startsWith(wanted, Qt::CaseInsensitive))
			return;
		result.append(
		  { label.shown,
			detail,
			[this, make, table]
			{
				if (page.isReadOnly())
					return;
				// Work on the note as it would be without the typed command.
				const auto& now = blocks();
				const int row = now.lineAt(page.textCursor().position());
				auto lines = now.lines();
				const int indent = int(lines.at(row).indexOf('/'));
				lines[row].clear();
				const md::BlockMap without(lines.join('\n'));
				typed = false;
				page.apply(make(without, { Unit::Blank, row, row, indent }));
				if (table)
					QMetaObject::invokeMethod(
					  &page, &Editor::tableWanted, Qt::QueuedConnection);
			} });
	};
	const auto turn = [](md::Form form, int level = 1) -> Make
	{
		return [=](const md::BlockMap& all, const Unit& unit)
		{ return all.turned(unit, form, level, notation()); };
	};
	const auto put =
	  [](const QStringList& lines, int line, int column = -1) -> Make
	{
		return [=](const md::BlockMap& all, const Unit& unit)
		{
			return all.replaced(
			  unit,
			  lines,
			  line,
			  column < 0 ? int(lines.at(line).size()) : column);
		};
	};
	add(QT_TR_NOOP("Paragraph"), {}, "text", turn(md::Form::Paragraph));
	for (int level = 1; level <= 6; ++level)
	{
		const auto number = QString::number(level);
		add(Label(QT_TR_NOOP("Heading %1")).arg(number),
			QString(level, '#'),
			"h" + number,
			turn(md::Form::Heading, level));
	}
	const auto style = notation();
	add(QT_TR_NOOP("Unordered List"),
		style.bullet,
		"bullet list",
		turn(md::Form::Bullets));
	add(QT_TR_NOOP("Ordered List"),
		"1" + style.delimiter,
		"numbered list",
		turn(md::Form::Numbers));
	add(QT_TR_NOOP("Task List"),
		style.bullet + " [ ]",
		"to-do list",
		turn(md::Form::Tasks));
	// The window asks for the size. Without one, use a small table.
	const bool asks = page.receivers(SIGNAL(tableWanted())) > 0;
	const QStringList small{ md::row({ "Column 1", "Column 2", "Column 3" }),
							 md::row({ "---", "---", "---" }),
							 md::row({ {}, {}, {} }),
							 md::row({ {}, {}, {} }) };
	add(QT_TR_NOOP("Table"),
		"| |",
		"grid",
		asks ? turn(md::Form::Paragraph) : put(small, 0, 2),
		asks);
	add(QT_TR_NOOP("Code Block"), "```", "fence", turn(md::Form::Code));
	add(QT_TR_NOOP("Math Block"), "$$", "formula", turn(md::Form::Math));
	add(QT_TR_NOOP("HTML Block"), "<div>", "html", turn(md::Form::Html));
	add(QT_TR_NOOP("Quote"), ">", "quote", turn(md::Form::Quote));
	for (const auto& alert : md::alerts())
	{
		const auto head = "> [!" + alert.name.toUpper() + "]";
		add(Label(QT_TR_NOOP("Alert: %1")).arg(alert.title),
			head,
			alert.title.text,
			put({ head, "> " }, 1));
	}
	add(QT_TR_NOOP("Horizontal Line"), "---", "rule", put({ "---", {} }, 1));
	add(
	  QT_TR_NOOP("Table of Contents"), "[TOC]", "toc", put({ "[TOC]", {} }, 1));
	if (!page.frontLines)
		add(QT_TR_NOOP("Front Matter"),
			frontMatter().first.section('\n', 0, 0),
			"yaml",
			[](const md::BlockMap& all, const Unit&) -> md::BlockMap::Result
			{
				const auto [text, at] = frontMatter();
				const auto before = text.first(at);
				return md::Revision{ (text + all.lines().join('\n')).split('\n'),
									 int(before.count('\n')),
									 int(before.section('\n', -1).size()) };
			});
	const auto diagram = [&](const Label& name, const QString& sample)
	{
		add(Label(QT_TR_NOOP("Diagram: %1")).arg(name),
			"mermaid",
			name.english,
			put(QStringList{ "```mermaid" } + sample.split('\n') +
				  QStringList{ "```" },
				1));
	};
	diagram(QT_TR_NOOP("Flowchart"), "flowchart LR\n  A[Start] --> B[End]");
	diagram(QT_TR_NOOP("Sequence"),
			"sequenceDiagram\n  Alice->>Bob: Hello\n  Bob-->>Alice: Hi");
	diagram(QT_TR_NOOP("Pie Chart"), "pie\n  \"One\" : 60\n  \"Two\" : 40");
	diagram(
	  QT_TR_NOOP("Gantt Chart"),
	  "gantt\n  dateFormat YYYY-MM-DD\n  section Work\n  Draft :2027-01-04, 5d");
	return result;
}

// Format bar

void EditorTools::settle()
{
	if (formats)
		formats->hide();
	selectionDelay.stop();
	if (selecting && !pressing && page.textCursor().hasSelection())
		selectionDelay.start();
}
void EditorTools::showFormats()
{
	const auto cursor = page.textCursor();
	const auto block = page.document()->findBlock(cursor.selectionStart());
	if (!preferences().formatPopup || !cursor.hasSelection() ||
		!page.hasFocus() || !page.pairable(block) ||
		page.document()->findBlock(cursor.selectionEnd()) != block ||
		cursor.selectedText().trimmed().isEmpty())
	{
		if (formats)
			formats->hide();
		return;
	}
	const auto first = page.caretRect(cursor.selectionStart());
	const auto last = page.caretRect(cursor.selectionEnd());
	QRectF around = first.united(last);
	if (qAbs(first.top() - last.top()) > first.height() / 2)
	{
		around.setLeft(0);
		around.setRight(page.viewport()->width());
	}
	if (around.bottom() < 0 || around.top() > page.viewport()->height())
		return;
	if (!formats)
	{
		formats = new FormatBar(page);
		connect(formats,
				&FormatBar::applied,
				this,
				[this]
				{
					selectionDelay.stop();
					showFormats();
				});
	}
	else if (formats->isHidden() && !selectionDelay.isActive() &&
			 sender() == &selectionDelay)
		formats->reset();
	formats->showBeside(
	  around.toAlignedRect().translated(page.viewport()->pos()), true, true);
}

// Links and footnotes

std::optional<std::pair<QTextBlock, md::InlineToken>> EditorTools::linkAt(
  QPoint point)
{
	if (page.raw || !page.viewport()->rect().contains(point))
		return std::nullopt;
	const auto cursor = page.cursorForPosition(page.snapped(QPointF(point)));
	const auto block = cursor.block();
	// A table shows its text at other places than the document has it.
	if (page.gridRow(block) || block.userState() > 0 ||
		block.previous().userState() > 0 || block.length() > 16000 ||
		block.blockNumber() < page.frontLines)
		return std::nullopt;
	const auto near = page.cursorRect(cursor);
	if (qAbs(near.left() - point.x()) > 16 * page.zoom ||
		point.y() < near.top() || point.y() > near.bottom())
		return std::nullopt;
	const int at = cursor.positionInBlock();
	for (const auto& token : page.inlineTokens(block))
		if (at >= token.start && at <= token.start + token.length &&
			(token.kind == md::Inline::Link ||
			 token.kind == md::Inline::Address ||
			 token.kind == md::Inline::Footnote))
			return std::pair{ block, token };
	return std::nullopt;
}
void EditorTools::showLink()
{
	const auto found = linkAt(pointer);
	if (!found || (card && card->editing()) ||
		(formats && !formats->isHidden()) ||
		(suggestions && !suggestions->isHidden()))
		return;
	const auto block = found->first;
	const auto token = found->second;
	const auto line = block.text();
	const auto source = line.sliced(token.start, token.length);
	HoverCard::Content content;
	const auto replace = [this, block, line, token](
						   const QString& text)
	{
		// The note may have changed while the hint was open.
		if (!block.isValid() || block.text() != line || page.isReadOnly())
			return;
		QTextCursor cursor(page.document());
		cursor.setPosition(block.position() + token.start);
		cursor.setPosition(block.position() + token.start + token.length,
						   QTextCursor::KeepAnchor);
		cursor.insertText(text);
	};
	if (token.kind == md::Inline::Footnote)
	{
		static const QRegularExpression definition(
		  R"(^ {0,3}\[\^([^\]\s]+)\]:[ \t]*)");
		constexpr int longest = 600;
		QTextBlock note;
		QString text;
		for (auto next = page.document()->begin(); next.isValid();
			 next = next.next())
		{
			const auto match = definition.match(next.text());
			if (match.captured(1) != token.target)
				continue;
			note = next;
			text = next.text().sliced(match.capturedEnd());
			for (next = next.next(); next.isValid() && text.size() < longest;
				 next = next.next())
			{
				const auto more = next.text();
				if (more.trimmed().isEmpty() ? !next.next().text().startsWith(
												 "    ")
											 : definition.match(more).hasMatch())
					break;
				text += more.trimmed().isEmpty() ? "\n" : " " + more.trimmed();
			}
			break;
		}
		text = md::withEmoji(md::plain(text.trimmed()));
		if (text.size() > longest)
			text = text.first(longest) + "…";
		content.text =
		  text.isEmpty() ? tr("This footnote has no text yet.") : text;
		content.openLabel = tr("Go to Note");
		if (note.isValid())
			content.open = [this, note]
			{
				if (note.isValid())
					page.jump(note.position() + note.length() - 1);
			};
	}
	else
	{
		const bool bare = token.kind == md::Inline::Address;
		content.text = bare && !token.left ? source : token.target;
		content.openLabel = tr("Open");
		content.open = [this, target = token.target]
		{ emit page.linkRequested(QUrl(target)); };
		if (!page.isReadOnly() && bare)
			content.edit = [replace, token](const QString& address)
			{ replace(token.left ? "<" + address + ">" : address); };
		// A link that goes on in the next line has its address there.
		else if (!page.isReadOnly() && token.left && token.right)
		{
			const auto label = source.sliced(
			  token.left, source.size() - token.left - token.right);
			content.edit = [replace, source, token, label](
							 const QString& address)
			{
				const auto opening = source.first(token.left);
				const auto closing = source.last(token.right);
				auto rest = "](" + md::linkTarget(address) + ")";
				// Keep the title of the link.
				if (closing.startsWith("]("))
				{
					auto inner = closing.sliced(2).chopped(1);
					auto old = md::address(inner);
					if (inner.contains("<" + old + ">"))
						old = "<" + old + ">";
					const auto at = inner.indexOf(old);
					if (at >= 0 && !old.isEmpty())
						rest = "](" +
								inner.replace(
								  at, old.size(), md::linkTarget(address)) +
								")";
				}
				replace(opening + label + rest);
			};
			content.remove = [replace, label] { replace(label); };
		}
	}
	if (!card)
	{
		card = new HoverCard(page);
		connect(card, &HoverCard::left, this, [this] { leaveDelay.start(); });
		connect(card,
				&HoverCard::finished,
				&page,
				qOverload<>(&QWidget::setFocus));
	}
	card->setContent(std::move(content));
	card->setProperty("start", block.position() + token.start);
	auto spot = page.caretRect(block.position() + token.start + token.left);
	const auto end =
	  page.caretRect(block.position() + token.start + token.length - token.right);
	// A link can go on to the next line. Stay clear of both.
	if (end.top() <= pointer.y())
		spot = spot.united(end);
	leaveDelay.stop();
	card->showBeside(spot.toAlignedRect().translated(page.viewport()->pos()),
					 false,
					 false);
}

// Moving blocks, rows and columns

void EditorTools::hover(QPoint point)
{
	if (dragging)
		return;
	pointer = point;
	placeHandle(point);
	placeGrips(point);
	const auto link = linkAt(point);
	const bool shown = card && !card->isHidden();
	const bool same = shown && link &&
					  card->property("start").toInt() ==
						link->first.position() + link->second.start;
	if (same)
		leaveDelay.stop();
	else if (shown && !leaveDelay.isActive())
		leaveDelay.start();
	if (link && !same)
		hoverDelay.start();
	else
		hoverDelay.stop();
}
void EditorTools::placeHandle(QPoint point)
{
	const auto block = page.blockAt(point.y());
	const auto layout = page.document()->documentLayout();
	const auto rect = layout->blockBoundingRect(block).translated(
	  0, -page.verticalScrollBar()->value());
	const int room = page.viewport()->x();
	const auto unit =
	  page.raw || page.isReadOnly() || point.y() > rect.bottom() || room < 20
		? Unit{}
		: blocks().at(blocks().lineAt(block.position()));
	if (!unit || unit.kind == Unit::Blank || unit.kind == Unit::Front)
	{
		if (handle)
			handle->hide();
		return;
	}
	if (!handle)
	{
		handle = new Grip(page, Grip::Block);
		connect(handle,
				&Grip::clicked,
				this,
				[this](QPoint at)
				{
					const auto& all = blocks();
					if (!handled || handled.last >= all.lines().size())
						return;
					const int line = all.lineAt(page.textCursor().position());
					if (line < handled.first || line > handled.last)
						page.jump(all.position(handled.first) +
								  int(all.lines().at(handled.first).size()));
					emit page.blockMenu(at);
				});
		connect(handle,
				&Grip::dragged,
				this,
				[this](QPoint at) { dragBlock(at, false); });
		connect(handle,
				&Grip::dropped,
				this,
				[this](QPoint at) { dragBlock(at, true); });
	}
	handled = unit;
	auto first = page.document()->findBlock(blocks().position(unit.first));
	if (!first.isVisible())
		first = block;
	const auto top = layout->blockBoundingRect(first).top() -
					 page.verticalScrollBar()->value();
	// Beside the first line, also when that is an image or a tall heading.
	const auto line = first.layout()->lineAt(0);
	const auto middle =
	  page.gridRow(first) || !line.isValid() || line.height() > 90 * page.zoom
		? 16 * page.zoom
		: line.y() + line.ascent() - 5 * page.zoom;
	handle->move(room - handle->width() - 5,
				 page.viewport()->y() +
				   qRound(top + middle - handle->height() / 2.0));
	handle->show();
	handle->raise();
}
void EditorTools::placeGrips(QPoint point)
{
	const auto found = page.isReadOnly() || page.raw
						 ? std::nullopt
						 : page.tablePlace(point);
	if (!found)
	{
		if (rowGrip)
			rowGrip->hide();
		if (columnGrip)
			columnGrip->hide();
		return;
	}
	place = *found;
	const auto make = [this](Grip::Shape shape)
	{
		const bool columns = shape == Grip::Column;
		auto grip = new Grip(page, shape);
		connect(grip,
				&Grip::clicked,
				this,
				[this](QPoint at)
				{
					if (const auto position =
						  page.tablePosition(place.cell.center().toPoint()))
						page.jump(*position);
					emit page.tableMenu(at);
				});
		connect(grip,
				&Grip::dragged,
				this,
				[this, columns](QPoint at) { dragTable(at, columns, false); });
		connect(grip,
				&Grip::dropped,
				this,
				[this, columns](QPoint at) { dragTable(at, columns, true); });
		return grip;
	};
	if (!rowGrip)
		rowGrip = make(Grip::Row);
	if (!columnGrip)
		columnGrip = make(Grip::Column);
	const auto origin = page.viewport()->pos();
	const auto top = page.rowRect(place.first).top();
	columnGrip->move(origin + QPoint(qRound(place.cell.center().x()) -
									   columnGrip->width() / 2,
									 qRound(top) - columnGrip->height() / 2));
	rowGrip->move(origin +
				  QPoint(-rowGrip->width() / 2,
						 qRound(place.cell.center().y()) -
						   rowGrip->height() / 2));
	columnGrip->setVisible(top > -columnGrip->height() && place.columns > 1);
	rowGrip->setVisible(place.row >= 2 && place.rows > 3);
	columnGrip->raise();
	rowGrip->raise();
}
void EditorTools::mark(QRect line)
{
	if (!marker)
	{
		marker = new QWidget(&page);
		marker->setObjectName("dropMarker");
		marker->setAttribute(Qt::WA_TransparentForMouseEvents);
		marker->setAutoFillBackground(true);
	}
	auto shade = marker->palette();
	shade.setColor(QPalette::Window, page.colors.accent);
	marker->setPalette(shade);
	marker->setGeometry(line.translated(page.viewport()->pos()));
	marker->show();
	marker->raise();
}
void EditorTools::scrollNear(QPoint point)
{
	constexpr int edge = 24;
	auto bar = page.verticalScrollBar();
	if (point.y() < edge)
		bar->setValue(bar->value() - edge);
	else if (point.y() > page.viewport()->height() - edge)
		bar->setValue(bar->value() + edge);
}
void EditorTools::dragBlock(QPoint point, bool drop)
{
	dragging = true;
	scrollNear(point);
	const auto& all = blocks();
	const auto layout = page.document()->documentLayout();
	const auto edge = [&](int line, bool bottom)
	{
		const auto rect = layout->blockBoundingRect(
		  page.document()->findBlock(all.position(line)));
		return (bottom ? rect.bottom() : rect.top()) -
			   page.verticalScrollBar()->value();
	};
	int line = all.lineAt(page.blockAt(point.y()).position());
	while (line > 0 && all.at(line).kind == Unit::Blank)
		--line;
	auto target = handled ? all.beside(all.at(line), handled) : Unit{};
	bool after = false;
	std::optional<md::Revision> result;
	if (target && target != handled && target.kind != Unit::Blank)
	{
		int first = target.first, last = target.last;
		const auto items = all.list(target);
		const bool whole =
		  target.kind == Unit::Item && handled.kind != Unit::Item;
		if (whole)
		{
			first = items.first().first;
			last = items.last().last;
		}
		after = point.y() > (edge(first, false) + edge(last, true)) / 2;
		if (whole)
			target = after ? items.last() : items.first();
		result = all.moved(handled, target, after);
		if (result && !drop)
			mark({ 0,
				   qRound(after ? edge(last, true) : edge(first, false)) - 1,
				   page.viewport()->width(),
				   3 });
	}
	if (!result && marker)
		marker->hide();
	if (!drop)
		return;
	hideHandles();
	if (result)
	{
		page.apply(result);
		page.setFocus();
	}
}
void EditorTools::dragTable(QPoint point, bool columns, bool drop)
{
	dragging = true;
	const auto top = page.rowRect(place.first);
	int from = columns ? place.column : place.row, to = from;
	const bool mirrored = columns && preferences().rightToLeft;
	if (columns)
	{
		// Count from the left while the pointer decides.
		if (mirrored)
			from = to = place.columns - 1 - from;
		const auto width = top.width() / place.columns;
		const int slot =
		  qBound(0, qRound((point.x() - top.left()) / width), place.columns);
		to = slot > from ? slot - 1 : slot;
		if (to != from && !drop)
		{
			const auto bottom = page.rowRect(page.document()->findBlockByNumber(
			  place.first.blockNumber() + place.rows - 1));
			mark({ qRound(top.left() + slot * width) - 1,
				   qRound(top.top()),
				   3,
				   qRound(bottom.bottom() - top.top()) });
		}
	}
	else
	{
		scrollNear(point);
		int slot = 2;
		qreal at = 0;
		for (int row = 2; row < place.rows; ++row)
		{
			const auto rect = page.rowRect(page.document()->findBlockByNumber(
			  place.first.blockNumber() + row));
			if (row == 2)
				at = rect.top();
			if (point.y() > rect.center().y())
			{
				slot = row + 1;
				at = rect.bottom();
			}
		}
		to = slot > from ? slot - 1 : slot;
		if (to != from && !drop)
			mark({ 0, qRound(at) - 1, page.viewport()->width(), 3 });
	}
	if (to == from && marker)
		marker->hide();
	if (!drop)
		return;
	const int start = place.first.position();
	hideHandles();
	if (to == from)
		return;
	page.jump(start);
	if (mirrored)
		page.moveTableColumn(place.columns - 1 - from, place.columns - 1 - to);
	else if (columns)
		page.moveTableColumn(from, to);
	else
		page.moveTableRow(from, to);
	page.setFocus();
}
