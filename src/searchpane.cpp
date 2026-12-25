#include "searchpane.h"
#include "chrome.h"
#include "model.h"
#include "preferences.h"
#include <QDir>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <utility>

namespace
{
constexpr int fileRole = Qt::UserRole;
constexpr int lineRole = Qt::UserRole + 1;

class ResultDelegate final : public QStyledItemDelegate
{
  public:
	explicit ResultDelegate(QTreeWidget* view)
	  : QStyledItemDelegate(view)
	{
	}
	QColor ink, muted;

	QSize sizeHint(const QStyleOptionViewItem& option,
				   const QModelIndex&) const override
	{
		return { 60, option.fontMetrics.height() + 12 };
	}
	void paint(QPainter* painter,
			   const QStyleOptionViewItem& option,
			   const QModelIndex& index) const override
	{
		auto look = option;
		initStyleOption(&look, index);
		if (look.widget)
			chrome::paintRow(*painter, look);
		painter->save();
		const auto area = option.rect.adjusted(4, 0, -6, 0);
		painter->setClipRect(option.rect);
		const auto line = index.data(lineRole);
		if (line.isValid())
			paintLine(*painter, area, option.font, line.value<LineHit>());
		else
			paintFile(*painter, area, option.font, index);
		painter->restore();
	}

  private:
	void paintFile(QPainter& painter,
				   QRect area,
				   QFont face,
				   const QModelIndex& index) const
	{
		const auto file = index.data(fileRole).value<FileHits>();
		const QFontMetrics small(face);
		if (!file.lines.isEmpty())
		{
			const auto count = QString::number(file.lines.size()) +
							   (file.more ? QStringLiteral("+") : QString{});
			painter.setPen(muted);
			painter.setFont(face);
			painter.drawText(area, Qt::AlignRight | Qt::AlignVCenter, count);
			area.setRight(area.right() - small.horizontalAdvance(count) - 8);
		}
		face.setWeight(QFont::DemiBold);
		const QFontMetrics metrics(face);
		const auto name =
		  metrics.elidedText(file.name, Qt::ElideMiddle, area.width());
		painter.setPen(ink);
		painter.setFont(face);
		painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, name);
		area.setLeft(area.left() + metrics.horizontalAdvance(name) + 8);
		if (file.path.isEmpty() || area.width() < 30)
			return;
		painter.setPen(muted);
		face.setWeight(QFont::Normal);
		painter.setFont(face);
		painter.drawText(area,
						 Qt::AlignLeft | Qt::AlignVCenter,
						 small.elidedText(QFileInfo(file.path).dir().dirName(),
										  Qt::ElideRight,
										  area.width()));
	}
	void paintLine(QPainter& painter,
				   QRect area,
				   const QFont& face,
				   const LineHit& line) const
	{
		const QFontMetrics metrics(face);
		const auto number = QString::number(line.line);
		painter.setFont(face);
		painter.setPen(muted);
		painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, number);
		area.setLeft(area.left() +
					 qMax(metrics.horizontalAdvance("000"),
						  metrics.horizontalAdvance(number)) +
					 8);
		auto before = line.excerpt.left(line.from);
		const auto match = line.excerpt.mid(line.from, line.length);
		const auto after = line.excerpt.mid(line.from + line.length);
		// Shorten the text before the match first, so that the match shows.
		const int spare =
		  area.width() - metrics.horizontalAdvance(match) -
		  qMin(area.width() / 4, metrics.horizontalAdvance(after));
		before = metrics.elidedText(
		  before, Qt::ElideLeft, qMax(spare, area.width() / 6));
		const auto text = metrics.elidedText(
		  before + match + after, Qt::ElideRight, area.width());
		QTextLayout layout(text, face);
		QTextOption option;
		option.setWrapMode(QTextOption::NoWrap);
		layout.setTextOption(option);
		QTextLayout::FormatRange mark;
		mark.start = int(before.size());
		mark.length =
		  int(qBound(qsizetype(0), text.size() - before.size(), match.size()));
		mark.format.setBackground(QColor(246, 199, 61, 125));
		layout.setFormats({ mark });
		layout.beginLayout();
		auto row = layout.createLine();
		if (row.isValid())
			row.setLineWidth(area.width());
		layout.endLayout();
		painter.setPen(ink);
		layout.draw(&painter,
					QPointF(area.left(),
							area.top() + (area.height() - row.height()) / 2));
	}
};
} // namespace

SearchPane::SearchPane(QWidget* parent, Sources from)
  : QWidget(parent)
  , sources(std::move(from))
  , search(this)
{
	auto layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(6);
	auto top = new QWidget(this);
	auto fields = new QVBoxLayout(top);
	fields->setContentsMargins(12, 2, 12, 4);
	fields->setSpacing(8);
	input = new QLineEdit(top);
	input->setObjectName("searchQuery");
	input->setAccessibleName(tr("Search files and contents"));
	input->setPlaceholderText(tr("Search files and contents"));
	chrome::clearable(*input);
	input->installEventFilter(this);
	fields->addWidget(input);
	auto options = new QHBoxLayout;
	options->setSpacing(12);
	auto more = new QHBoxLayout;
	const auto box = [&](const QString& label, const QString& hint)
	{
		auto check = new QCheckBox(label, top);
		check->setToolTip(hint);
		check->setAccessibleName(hint);
		chrome::alignBox(*check);
		options->addWidget(check);
		connect(check, &QCheckBox::toggled, this, &SearchPane::restart);
		return check;
	};
	caseBox = box("Aa", tr("Match case"));
	wholeBox = box(tr("Words"), tr("Whole words only"));
	regexBox = box(tr("Regex"), tr("Regular expression"));
	// Longer names than the English ones get a second line.
	if (options->sizeHint().width() > 210)
	{
		options->removeWidget(regexBox);
		more->addWidget(regexBox);
	}
	options->addStretch();
	more->addStretch();
	fields->addLayout(options);
	fields->addLayout(more);
	status = new QLabel(top);
	status->setObjectName("searchStatus");
	status->setWordWrap(true);
	status->setTextFormat(Qt::PlainText);
	fields->addWidget(status);
	layout->addWidget(top);
	results = new chrome::QuietTree(this);
	results->setObjectName("searchResults");
	results->setAccessibleName(tr("Search results"));
	results->setHeaderHidden(true);
	results->setFrameShape(QFrame::NoFrame);
	results->setIndentation(14);
	results->setUniformRowHeights(true);
	chrome::quiet(*results);
	results->setExpandsOnDoubleClick(false);
	results->setItemDelegate(new ResultDelegate(results));
	results->installEventFilter(this);
	layout->addWidget(results, 1);
	setFocusProxy(input);

	// Wait for a pause in typing before starting over.
	delay.setSingleShot(true);
	delay.setInterval(200);
	connect(&delay, &QTimer::timeout, this, &SearchPane::restart);
	connect(input, &QLineEdit::textChanged, this, &SearchPane::changed);
	connect(results,
			&QTreeWidget::itemClicked,
			this,
			[this](QTreeWidgetItem* item, int)
			{
				if (item->childCount())
					item->setExpanded(!item->isExpanded());
				else
					open(item);
			});
	connect(&search, &FolderSearch::found, this, &SearchPane::show);
	connect(&search, &FolderSearch::finished, this, &SearchPane::finish);
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			[this](const Preferences& before)
			{
				const auto& now = preferences();
				if (now.searchExclusions != before.searchExclusions ||
					now.searchMaxMegabytes != before.searchMaxMegabytes ||
					now.searchHidden != before.searchHidden ||
					now.searchIgnoreFiles != before.searchIgnoreFiles ||
					now.searchFollowLinks != before.searchFollowLinks)
				{
					if (isHidden())
						interrupted = true;
					else
						restart();
				}
			});
}
void SearchPane::begin(const QString& text)
{
	const SearchQuery current{ input->text(),
							   caseBox->isChecked(),
							   wholeBox->isChecked(),
							   regexBox->isChecked() };
	// A result that is still selected must not replace the expression.
	if (!text.isEmpty() &&
		!(current.regex && TextSearch::covers(current, text)))
		input->setText(current.regex ? QRegularExpression::escape(text) : text);
	input->setFocus();
	input->selectAll();
	restart();
}
bool SearchPane::editing() const
{
	return input->hasFocus();
}
void SearchPane::setTheme(const Theme& theme)
{
	auto delegate = static_cast<ResultDelegate*>(results->itemDelegate());
	delegate->ink = theme.ink;
	delegate->muted = theme.muted;
	status->setStyleSheet("color:" + theme.muted.name());
	results->viewport()->update();
}
void SearchPane::changed()
{
	// Results for the old text are no longer wanted.
	search.cancel();
	delay.start();
}
void SearchPane::restart()
{
	delay.stop();
	search.cancel();
	interrupted = false;
	asked = { input->text(),
			  caseBox->isChecked(),
			  wholeBox->isChecked(),
			  regexBox->isChecked() };
	const auto problem = TextSearch(asked).error();
	if (asked.text.trimmed().isEmpty() || !problem.isEmpty())
	{
		clear();
		status->setText(problem.isEmpty()
						  ? QString{}
						  : tr("Invalid pattern: %1").arg(problem));
		return;
	}
	auto query = sources();
	const auto& wanted = preferences();
	query.query = asked;
	query.exclusions = wanted.searchExclusions;
	query.maxMegabytes = wanted.searchMaxMegabytes;
	query.hidden = wanted.searchHidden;
	query.ignored = wanted.searchIgnoreFiles;
	query.followLinks = wanted.searchFollowLinks;
	outdated = true;
	status->setText(tr("Searching…"));
	search.start(std::move(query));
}
void SearchPane::clear()
{
	results->clear();
	matches = files = 0;
	outdated = false;
}
QString SearchPane::tally() const
{
	//: Number of search results. %1 is "3 files"
	return tr("%n match(es) in %1", nullptr, matches)
	  //: Goes into "5 matches in %1"
	  .arg(tr("%n file(s)", nullptr, files));
}
void SearchPane::show(const QList<FileHits>& batch)
{
	if (std::exchange(outdated, false))
	{
		clear();
		shown = asked;
	}
	for (const auto& file : batch)
	{
		auto item = new QTreeWidgetItem;
		item->setText(0, file.name);
		item->setToolTip(0, QDir::toNativeSeparators(file.path));
		item->setData(0, fileRole, QVariant::fromValue(file));
		QList<QTreeWidgetItem*> rows;
		for (const auto& line : file.lines)
		{
			auto row = new QTreeWidgetItem;
			row->setData(0, lineRole, QVariant::fromValue(line));
			// Screen readers read this; the delegate paints the parts.
			row->setText(0, QString::number(line.line) + ": " + line.excerpt);
			rows.append(row);
		}
		item->addChildren(rows);
		results->addTopLevelItem(item);
		item->setExpanded(true);
		matches += int(file.lines.size());
		++files;
	}
	status->setText(tr("Searching… %1").arg(tally()));
}
void SearchPane::finish(const FolderSummary& summary)
{
	if (outdated)
		clear();
	QStringList text;
	text.append(files ? tally() : tr("No results"));
	if (summary.limited)
		text.append(
		  tr("There are more. Search for something more specific to see "
			 "the rest."));
	if (summary.complexFiles)
		text.append(tr("The pattern is too complex for %n file(s).",
					   nullptr,
					   summary.complexFiles));
	if (summary.largeFiles)
		text.append(tr("Skipped the text of %n large file(s).",
					   nullptr,
					   summary.largeFiles));
	if (summary.unreadable)
		text.append(
		  tr("Could not read %n file(s).", nullptr, summary.unreadable));
	if (summary.longLines)
		text.append(tr("Skipped very long lines in %n file(s).",
					   nullptr,
					   summary.longLines));
	status->setText(text.join('\n'));
}
void SearchPane::open(QTreeWidgetItem* item)
{
	if (!item)
		return;
	const auto parent = item->parent() ? item->parent() : item;
	const auto file = parent->data(0, fileRole).value<FileHits>();
	const auto line = item->data(0, lineRole);
	const auto hit = line.isValid()			? line.value<LineHit>().hit
					 : file.lines.isEmpty() ? Hit{ -1, 0 }
											: file.lines.first().hit;
	// A copy, because opening a file can start another search.
	const auto query = shown;
	emit chosen(file, hit, query);
}
bool SearchPane::eventFilter(QObject* watched, QEvent* event)
{
	if (event->type() != QEvent::KeyPress)
		return QWidget::eventFilter(watched, event);
	const auto key = static_cast<QKeyEvent*>(event)->key();
	const bool enter = key == Qt::Key_Return || key == Qt::Key_Enter;
	if (watched == input && enter)
	{
		if (delay.isActive())
			restart();
		else if (!outdated && results->topLevelItemCount())
			open(results->currentItem() ? results->currentItem()
										: results->topLevelItem(0));
		return true;
	}
	if (watched == input && key == Qt::Key_Down && results->topLevelItemCount())
	{
		results->setFocus();
		if (!results->currentItem())
			results->setCurrentItem(results->topLevelItem(0));
		return true;
	}
	// On macOS the view would not treat Return as opening the item.
	if (watched == results && enter)
	{
		open(results->currentItem());
		return true;
	}
	return QWidget::eventFilter(watched, event);
}
void SearchPane::hideEvent(QHideEvent* event)
{
	if (!event->spontaneous() && (search.running() || delay.isActive()))
	{
		search.cancel();
		delay.stop();
		interrupted = true;
	}
	QWidget::hideEvent(event);
}
void SearchPane::showEvent(QShowEvent* event)
{
	QWidget::showEvent(event);
	if (interrupted)
		restart();
}
