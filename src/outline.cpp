// The outline: beside the files in the sidebar, or in a column of its own on
// the right.
#include "preferences.h"
#include "window.h"
#include <QApplication>
#include <QHBoxLayout>
#include <QResizeEvent>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace
{
// Gives a long heading as many lines as it needs.
class HeadingDelegate final : public chrome::Rows
{
  public:
	explicit HeadingDelegate(QTreeWidget* owner)
	  : Rows(owner)
	  , tree(owner)
	{
		tree->installEventFilter(this);
	}
	bool wrap = false;

	QSize sizeHint(const QStyleOptionViewItem& option,
				   const QModelIndex& index) const override
	{
		auto size = Rows::sizeHint(option, index);
		if (!wrap || !tree)
			return size;
		int depth = 1;
		for (auto up = index.parent(); up.isValid(); up = up.parent())
			++depth;
		// The viewport gets narrower when a scroll bar appears, which could
		// go back and forth. This always leaves room for the bar.
		const int room =
		  qMax(60, tree->width() - depth * tree->indentation() - 44);
		const QFontMetrics metrics(index.data(Qt::FontRole).value<QFont>());
		const auto text =
		  metrics.boundingRect(QRect(0, 0, room, 4000),
							   Qt::TextWordWrap | Qt::AlignLeft,
							   index.data().toString());
		return { size.width(), qMax(size.height(), text.height() + 14) };
	}

  protected:
	bool eventFilter(QObject* watched, QEvent* event) override
	{
		// The base class expects only editors here.
		if (!tree || watched != tree)
			return Rows::eventFilter(watched, event);
		if (wrap && event->type() == QEvent::Resize)
		{
			const auto resize = static_cast<QResizeEvent*>(event);
			if (resize->size().width() != resize->oldSize().width())
				emit sizeHintChanged({});
		}
		return false;
	}

  private:
	QPointer<QTreeWidget> tree;
};
} // namespace

void Window::buildOutline()
{
	outlineColumn = new QWidget(splitter);
	outlineColumn->setObjectName("outlineColumn");
	outlineColumn->setMinimumWidth(160);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
	outlineColumn->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea, false);
#endif
	auto layout = new QVBoxLayout(outlineColumn);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	auto head = new QWidget(outlineColumn);
	head->setFixedHeight(32);
	auto line = new QHBoxLayout(head);
	line->setContentsMargins(36, 0, 8, 0);
	//: Title of the sidebar, in capitals where the language has them
	auto label = new QLabel(tr("OUTLINE"), head);
	label->setObjectName("sectionTitle");
	label->setAlignment(Qt::AlignCenter);
	line->addWidget(label, 1);
	line->addWidget(tool(head,
						 Icon::Close,
						 tr("Close outline"),
						 [](Window& w) { w.setOutlineColumn(false); }));
	layout->addWidget(head);
	splitter->setStretchFactor(2, 0);
	outlineColumn->hide();
	tree->setItemDelegate(new HeadingDelegate(tree));
	tree->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(tree,
			&QWidget::customContextMenuRequested,
			this,
			[this](QPoint at)
			{
				auto menu = new QMenu(this);
				connect(menu, &QMenu::aboutToHide, menu, &QObject::deleteLater);
				action(
				  menu, QT_TR_NOOP("Expand All"), {}, &Window::expandOutline);
				action(menu,
					   QT_TR_NOOP("Collapse All"),
					   {},
					   &Window::collapseOutline);
				menu->popup(tree->viewport()->mapToGlobal(at));
			});
}
bool Window::outlineRight() const
{
	return preferences().outlineSide == "right";
}
void Window::applyOutline()
{
	const bool right = outlineRight();
	const auto host = right ? outlineColumn : outlinePage;
	if (tree->parentWidget() != host)
	{
		host->layout()->addWidget(tree);
		tree->show();
		if (right && pane == Pane::Outline)
		{
			// The outline was in view, so it stays in view.
			outlineWanted = true;
			pane = Pane::Files;
			selectPane(pane);
		}
	}
	for (const auto& [button, target] : std::as_const(paneButtons))
		if (target == Pane::Outline)
			button->setVisible(!right);
	const bool wrap = preferences().wrapOutline;
	const auto delegate = static_cast<HeadingDelegate*>(tree->itemDelegate());
	delegate->wrap = wrap;
	tree->setWordWrap(wrap);
	tree->setUniformRowHeights(!wrap);
	tree->setTextElideMode(wrap ? Qt::ElideNone : Qt::ElideRight);
	emit delegate->sizeHintChanged({});
	layoutColumns();
}
void Window::setOutlineColumn(bool visible)
{
	outlineWanted = visible;
	if (!isolated)
		QSettings().setValue("outlineColumn", visible);
	layoutColumns();
}
void Window::layoutColumns()
{
	if (!splitter || !panel || !outlineColumn || !tabs->currentWidget())
		return;
	const bool right = outlineWanted && outlineRight() && !editor().raw;
	outlineColumn->setVisible(right);
	const bool left = !panel->isHidden();
	const int second = right ? qMin(outlineWidth, width() - 380) : 0;
	const int first = left ? qMin(panelWidth, width() - 220 - second) : 0;
	splitter->setSizes({ first, width() - first - second - 1, second });
}
void Window::columnMoved(int x, int handle)
{
	if (handle == 2)
	{
		outlineWidth = qMax(160, width() - x);
		if (splitter->sizes().value(2) == 0)
			setOutlineColumn(false);
	}
	else if (x < 100)
		setPanel(false);
	else
		panelWidth = qMax(160, x);
}
void Window::collapseOutline()
{
	tree->collapseAll();
	selectHeading(tree->currentItem());
}
void Window::expandOutline()
{
	tree->expandAll();
	activeHeading();
}
// Selecting an item opens its parents, so a closed one stands for its children.
void Window::selectHeading(QTreeWidgetItem* item)
{
	if (!item)
		return;
	for (auto up = item->parent(); up; up = up->parent())
		if (!up->isExpanded())
			item = up;
	if (tree->currentItem() != item)
		tree->setCurrentItem(item);
}
QSet<QString> Window::closedHeadings() const
{
	QSet<QString> closed;
	for (const auto item : headingItems)
		if (item->childCount() && !item->isExpanded())
			closed.insert(item->toolTip(0));
	return closed;
}
void Window::closeHeadings(const QSet<QString>& closed)
{
	for (const auto item : std::as_const(headingItems))
		if (item->childCount() && closed.contains(item->toolTip(0)))
			item->setExpanded(false);
}
