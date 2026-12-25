// The look of text that the user chooses: sizes, direction and line numbers.
#include "editor.h"
#include "preferences.h"
#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QScrollBar>

namespace
{
// Line numbers beside the text, so that they are never part of it.
class Numbers final : public QWidget
{
  public:
	explicit Numbers(Editor& owner)
	  : QWidget(&owner)
	  , editor(owner)
	{
		setAttribute(Qt::WA_TransparentForMouseEvents);
	}

  protected:
	void paintEvent(QPaintEvent*) override { editor.paintNumbers(*this); }

  private:
	Editor& editor;
};
// Whether a line is inside fenced code, without the fences themselves.
bool codeLine(const QTextBlock& block)
{
	return md::fenceState(block.userState()) &&
		   md::fenceState(block.previous().userState());
}
} // namespace

double Editor::codeSize() const
{
	return preferences().codeFontSize * pageZoom;
}
double Editor::strut(double height) const
{
	const auto& now = preferences();
#ifdef Q_OS_WIN
	// Segoe UI is much higher than the usual font of the other systems.
	const bool usual = false;
#else
	const bool usual = now.fontFamily.isEmpty();
#endif
	const double font =
	  usual ? 1.62 / 1.36 : QFontMetricsF(colors.font(100)).height() / 100;
	return height / (font * now.lineHeight);
}
bool Editor::mirrored(const QTextBlock& block) const
{
	return block.textDirection() == Qt::RightToLeft;
}
void Editor::followPreferences()
{
	usualDirection = document()->defaultTextOption().textDirection();
	const auto follow = [this]
	{
		const auto& wanted = preferences();
		setVerticalScrollBarPolicy(wanted.hideScrollBar
									 ? Qt::ScrollBarAlwaysOff
									 : Qt::ScrollBarAsNeeded);
		auto option = document()->defaultTextOption();
		const auto direction =
		  wanted.rightToLeft ? Qt::RightToLeft : usualDirection;
		if (option.textDirection() != direction)
		{
			option.setTextDirection(direction);
			document()->setDefaultTextOption(option);
		}
		if (wanted.codeLineNumbers || wanted.sourceLineNumbers)
		{
			if (!numbers)
			{
				numbers = new Numbers(*this);
				numbers->show();
			}
		}
		else
			delete numbers;
	};
	follow();
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			[this, follow](const Preferences& before)
			{
				const auto& now = preferences();
				const auto fields = [](const Preferences& p)
				{
					return std::tie(p.fontFamily,
									p.fontSize,
									p.lineHeight,
									p.lineWidth,
									p.codeFontFamily,
									p.codeFontSize,
									p.codeLineNumbers,
									p.sourceLineNumbers,
									p.rightToLeft,
									p.hideScrollBar,
									p.tabWidth);
				};
				if (fields(before) == fields(now))
					return;
				follow();
				look = {};
				apply(colors, pageZoom);
				syncIndents();
				revealCursor();
				viewport()->update();
			});
	connect(
	  document(),
	  &QTextDocument::blockCountChanged,
	  this,
	  [this]
	  {
		  if (raw && numbers)
			  updatePage();
	  },
	  Qt::QueuedConnection);
	const auto refresh = [this]
	{
		if (numbers)
			numbers->update();
	};
	connect(verticalScrollBar(), &QScrollBar::valueChanged, this, refresh);
	connect(this, &QTextEdit::cursorPositionChanged, this, refresh);
	connect(document()->documentLayout(),
			&QAbstractTextDocumentLayout::update,
			this,
			refresh);
}
int Editor::numberSpace() const
{
	if (!raw || !preferences().sourceLineNumbers)
		return 0;
	const auto digits = QString::number(document()->blockCount()).size();
	return qCeil(QFontMetricsF(colors.font(codeSize(), true))
				   .horizontalAdvance(QString(qMax(digits, 2), '0')));
}
void Editor::paintNumbers(QWidget& gutter) const
{
	if (raw ? !preferences().sourceLineNumbers : !preferences().codeLineNumbers)
		return;
	struct Entry
	{
		QString text;
		double baseline;
		bool current;
	};
	QList<Entry> entries;
	qsizetype digits = 1;
	const auto top = verticalScrollBar()->value();
	int number = 0;
	for (auto block = blockAt(0); block.isValid(); block = block.next())
	{
		if (raw)
			number = block.blockNumber() + 1;
		else if (!codeLine(block))
		{
			number = 0;
			continue;
		}
		else if (number++ == 0)
			for (auto above = block.previous(); codeLine(above);
				 above = above.previous())
				++number;
		if (!block.isVisible() || block.layout()->lineCount() == 0)
			continue;
		const auto y =
		  document()->documentLayout()->blockBoundingRect(block).top() - top;
		if (y > gutter.height())
			break;
		const auto line = block.layout()->lineAt(0);
		entries.append({ QString::number(number),
						 y + line.y() + line.ascent(),
						 block == textCursor().block() });
		digits = qMax(digits, entries.last().text.size());
	}
	if (entries.isEmpty())
		return;
	constexpr double gap = 10;
	const double room = gutter.width() - gap - 2;
	auto face = colors.font(codeSize(), true);
	const auto widest =
	  QFontMetricsF(face).horizontalAdvance(QString(digits, '0'));
	if (widest > room)
		face.setPixelSize(
		  qMax(1, int(face.pixelSize() * qMax(0.0, room) / widest)));
	QPainter painter(&gutter);
	painter.setFont(face);
	const QFontMetricsF metrics(face);
	const bool right = raw && preferences().rightToLeft;
	for (const auto& entry : std::as_const(entries))
	{
		const auto x =
		  right ? gap
				: gutter.width() - gap - metrics.horizontalAdvance(entry.text);
		painter.setPen(entry.current ? colors.ink : colors.muted);
		painter.drawText(QPointF(x, entry.baseline), entry.text);
	}
}
