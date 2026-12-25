// The Block menu, and what a right click in the text offers.
#include "window.h"

void Window::buildBlockMenu(QMenu* paragraph)
{
	blockMenu = submenu(paragraph, QT_TR_NOOP("Block"));
	const auto edit =
	  [this](const Label& name, const QString& keys, Editor::BlockOp op)
	{ editing(blockMenu, name, keys, [op](Editor& e) { e.editBlock(op); }); };
	edit(QT_TR_NOOP("Duplicate Block"),
		 "Ctrl+Shift+E",
		 Editor::BlockOp::Duplicate);
	edit(QT_TR_NOOP("New Paragraph Before"),
		 "Ctrl+Alt+Shift+Return",
		 Editor::BlockOp::SpaceBefore);
	edit(QT_TR_NOOP("New Paragraph After"),
		 "Ctrl+Shift+Return",
		 Editor::BlockOp::SpaceAfter);
	blockMenu->addSeparator();
	edit(QT_TR_NOOP("Move Block Up"), "Ctrl+Alt+Up", Editor::BlockOp::Up);
	edit(QT_TR_NOOP("Move Block Down"), "Ctrl+Alt+Down", Editor::BlockOp::Down);
	blockMenu->addSeparator();
	auto turn = submenu(blockMenu, QT_TR_NOOP("Turn Into"));
	const auto into = [&](const Label& name, md::Form form, int level = 1)
	{
		editing(turn,
				name,
				{},
				[form, level](Editor& e) { e.turnInto(form, level); });
	};
	into(QT_TR_NOOP("Paragraph"), md::Form::Paragraph);
	for (int level = 1; level <= 6; ++level)
		into(Label(QT_TR_NOOP("Heading %1")).arg(QString::number(level)),
			 md::Form::Heading,
			 level);
	turn->addSeparator();
	into(QT_TR_NOOP("Quote"), md::Form::Quote);
	into(QT_TR_NOOP("Code Block"), md::Form::Code);
	into(QT_TR_NOOP("Math Block"), md::Form::Math);
	into(QT_TR_NOOP("HTML Block"), md::Form::Html);
	turn->addSeparator();
	into(QT_TR_NOOP("Unordered List"), md::Form::Bullets);
	into(QT_TR_NOOP("Ordered List"), md::Form::Numbers);
	into(QT_TR_NOOP("Task List"), md::Form::Tasks);
	const auto copy = [this](const Label& name, Editor::CopyKind kind)
	{
		action(blockMenu,
			   name,
			   {},
			   [kind](Window& w) { w.editor().copyBlock(kind); });
	};
	blockMenu->addSeparator();
	copy(QT_TR_NOOP("Copy Block as Markdown"), Editor::CopyKind::Markdown);
	copy(QT_TR_NOOP("Copy Block as HTML Code"), Editor::CopyKind::Html);
	copy(QT_TR_NOOP("Copy Block as Rich Text"), Editor::CopyKind::Rich);
	blockMenu->addSeparator();
	edit(QT_TR_NOOP("Delete Block"), "Ctrl+Shift+D", Editor::BlockOp::Remove);
}
void Window::fillContextMenu(QMenu& menu)
{
	const bool chosen = editor().textCursor().hasSelection();
	const auto offer = [&](const QString& name, auto&& run)
	{
		auto item = menu.addAction(name);
		connect(item,
				&QAction::triggered,
				this,
				[w = QPointer(this), run]
				{
					if (w)
						run(w->editor());
				});
		return item;
	};
	const bool locked = editor().isReadOnly();
	offer(tr("Cut"), [](Editor& e) { e.cut(); })->setEnabled(chosen && !locked);
	offer(tr("Copy"), [](Editor& e) { e.copyRich(); })->setEnabled(chosen);
	if (!locked)
		offer(tr("Paste"), [](Editor& e) { e.pasteRich(); });
	menu.addSeparator();
	offer(tr("Copy as Markdown"), [](Editor& e) { e.copyStyled(false); })
	  ->setEnabled(chosen);
	offer(tr("Copy as HTML Code"), [](Editor& e) { e.copyStyled(true); })
	  ->setEnabled(chosen);
	menu.addSeparator();
	offer(tr("Select All"), [](Editor& e) { e.selectAll(); });
#ifdef Q_OS_MACOS
	offer(tr("Look Up"), [](Editor& e) { e.lookUp(); });
#endif
	if (locked)
		return;
	menu.addSeparator();
	menu.addMenu(formatMenu);
	menu.addMenu(blockMenu);
}
