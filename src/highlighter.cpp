#include "highlighter.h"
#include <QTextLayout>

Highlighter::Highlighter(QTextDocument* target)
  : QObject(target)
  , document(target)
{
	connect(target,
			&QTextDocument::contentsChange,
			this,
			[this](int from, int removed, int added)
			{
				if (running || paused)
					return;
				auto last =
				  document->findBlock(from + added + int(removed > 0));
				// The line above can depend on this one, as in a table.
				auto first = document->findBlock(from);
				if (first.previous().isValid())
					first = first.previous();
				begin();
				first = reach(first, false);
				if (last.isValid())
					last = reach(last.next().isValid() ? last.next() : last,
								 true);
				run(first,
					last.isValid() ? last.position() + last.length()
								   : document->characterCount());
			});
}
void Highlighter::rehighlight()
{
	if (document && !running && !paused)
		run(document->begin(), document->characterCount());
}
void Highlighter::rehighlightBlock(const QTextBlock& block)
{
	if (document && !running && !paused && block.isValid() &&
		block.document() == document)
		run(block, block.position() + block.length());
}
void Highlighter::rehighlightLines(int first, int last)
{
	if (!document || running || paused)
		return;
	const auto end = document->findBlockByNumber(last);
	run(document->findBlockByNumber(first),
		end.isValid() ? end.position() + end.length()
					  : document->characterCount());
}
void Highlighter::rehighlightBlocks(const QList<int>& numbers)
{
	if (!document || running || paused)
		return;
	int first = -1, last = -1;
	for (const int number : numbers)
		if (const auto block = document->findBlockByNumber(number);
			block.isValid())
			pass(block, block.position() + block.length(), first, last);
	if (first >= 0)
		document->markContentsDirty(first, last - first);
}
int Highlighter::previousBlockState() const
{
	const auto previous = visiting.previous();
	return previous.isValid() ? previous.userState() : -1;
}
void Highlighter::setFormat(int start, int count, const QTextCharFormat& format)
{
	const int end = int(qMin(qsizetype(start) + count, formats.size()));
	for (int i = qMax(0, start); i < end; ++i)
		formats[i] = format;
}
void Highlighter::run(QTextBlock block, int end)
{
	int first = -1, last = -1;
	pass(block, end, first, last);
	if (first >= 0)
		document->markContentsDirty(first, last - first);
}
// Widens the changed part from first to last.
void Highlighter::pass(QTextBlock block, int end, int& first, int& last)
{
	running = true;
	begin();
	bool force = false;
	while (block.isValid() && (block.position() < end || force))
	{
		const int before = block.userState();
		if (format(block))
		{
			first =
			  first < 0 ? block.position() : qMin(first, block.position());
			last = qMax(last, block.position() + block.length());
		}
		force = block.userState() != before;
		block = block.next();
	}
	visiting = {};
	running = false;
}
bool Highlighter::format(const QTextBlock& block)
{
	visiting = block;
	const auto line = block.text();
	formats.fill({}, line.size());
	highlightBlock(line);
	const auto layout = block.layout();
	const auto preedit = layout->preeditAreaPosition();
	const auto composing = int(layout->preeditAreaText().size());
	const auto old = layout->formats();
	QList<QTextLayout::FormatRange> ranges;
	// Keep the marks an input method puts on unfinished text.
	if (composing)
		for (const auto& range : old)
			if (range.start >= preedit &&
				range.start + range.length <= preedit + composing)
				ranges.append(range);
	for (int i = 0; i < formats.size();)
	{
		int next = i + 1;
		while (next < formats.size() && formats.at(next) == formats.at(i))
			++next;
		if (formats.at(i).isValid() && formats.at(i).propertyCount())
		{
			QTextLayout::FormatRange range{ i, next - i, formats.at(i) };
			if (composing && i >= preedit)
				range.start += composing;
			else if (composing && next > preedit)
				range.length += composing;
			ranges.append(range);
		}
		i = next;
	}
	if (ranges == old)
		return false;
	layout->setFormats(ranges);
	return true;
}
