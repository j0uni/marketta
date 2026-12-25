#include "picker.h"
#include "chrome.h"
#include <QKeyEvent>
#include <QVBoxLayout>
#include <algorithm>

Picker::Picker(QWidget* parent, const QString& hint, QList<Item> choices)
  : QDialog(parent, Qt::Popup)
  , items(std::move(choices))
{
	setAttribute(Qt::WA_DeleteOnClose);
	setObjectName("picker");
	chrome::frame(*this);
	resize(qBound(320, parent->width() * 2 / 3, 600) + 2 * chrome::shadow,
		   400 + 2 * chrome::shadow);
	auto layout = new QVBoxLayout(this);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);
	query = new QLineEdit(this);
	query->setPlaceholderText(hint);
	query->setAccessibleName(hint);
	query->installEventFilter(this);
	// The frame around it is border enough.
	query->setStyleSheet("border:none; font-size:15px; padding:6px 8px;");
	layout->addWidget(query);
	list = new QListWidget(this);
	list->setFrameShape(QFrame::NoFrame);
	list->setAccessibleName(tr("Results"));
	list->setFocusPolicy(Qt::NoFocus);
	list->setUniformItemSizes(true);
	chrome::quiet(*list);
	layout->addWidget(list);
	connect(query, &QLineEdit::textChanged, this, &Picker::refresh);
	connect(list, &QListWidget::itemClicked, this, &Picker::choose);
	refresh();
	query->setFocus();
	const auto corner =
	  parent->mapToGlobal(QPoint((parent->width() - width()) / 2, 44));
	move(corner);
}
int Picker::score(const QString& text, const QString& typed)
{
	if (typed.isEmpty())
		return 0;
	const auto whole = text.indexOf(typed, 0, Qt::CaseInsensitive);
	if (whole >= 0)
		// Prefer matches at the start of a word, and short names.
		return 10000 +
			   (whole == 0 || !text.at(whole - 1).isLetterOrNumber() ? 1000
																	 : 0) -
			   int(qMin(text.size(), qsizetype(900)));
	int result = 5000;
	qsizetype at = 0, last = -1;
	for (const auto c : typed)
	{
		if (c.isSpace())
			continue;
		at = text.indexOf(c, at, Qt::CaseInsensitive);
		if (at < 0)
			return -1;
		result -= last < 0 ? 0 : int(qMin(at - last - 1, qsizetype(50)));
		last = at++;
	}
	return qMax(0, result);
}
void Picker::refresh()
{
	constexpr qsizetype maxShown = 200;
	const auto typed = query->text().trimmed();
	QList<std::pair<int, int>> found;
	for (int i = 0; i < items.size(); ++i)
	{
		const auto& item = items.at(i);
		auto points = score(item.label, typed);
		if (points < 0 && !item.also.isEmpty())
			points = score(item.also, typed);
		if (points < 0 && !item.detail.isEmpty())
			points = score(item.detail, typed) / 2 - 1;
		if (points >= 0)
			found.append({ -points, i });
	}
	std::stable_sort(found.begin(), found.end());
	list->clear();
	for (const auto& [points, index] :
		 found.first(qMin(maxShown, found.size())))
	{
		const auto& item = items.at(index);
		auto row = new QListWidgetItem(item.label, list);
		row->setData(chrome::detailRole, item.detail);
		row->setData(Qt::UserRole, index);
		row->setToolTip(item.detail);
	}
	list->setCurrentRow(0);
}
void Picker::choose()
{
	const auto row = list->currentItem();
	if (!row)
		return;
	const auto run = items.at(row->data(Qt::UserRole).toInt()).run;
	// The command may open a dialog, so leave first.
	close();
	run();
}
bool Picker::eventFilter(QObject* target, QEvent* event)
{
	if (event->type() == QEvent::KeyPress)
	{
		const auto key = static_cast<QKeyEvent*>(event)->key();
		const int step = key == Qt::Key_Down	   ? 1
						 : key == Qt::Key_Up	   ? -1
						 : key == Qt::Key_PageDown ? 8
						 : key == Qt::Key_PageUp   ? -8
												   : 0;
		if (step)
		{
			list->setCurrentRow(
			  qBound(0, list->currentRow() + step, list->count() - 1));
			return true;
		}
		if (key == Qt::Key_Return || key == Qt::Key_Enter)
		{
			choose();
			return true;
		}
	}
	return QDialog::eventFilter(target, event);
}
