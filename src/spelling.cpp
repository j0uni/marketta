#include "spelling.h"
#include "editor.h"
#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>
#include <QTextLayout>

#ifndef Q_OS_MACOS
std::shared_ptr<SpellChecker> systemSpellChecker()
{
	return nullptr;
}
#endif

void Editor::setSpelling(std::shared_ptr<SpellChecker> checker)
{
	speller = std::move(checker);
	++spellingRound;
}
SpellChecker::Ranges Editor::mistakes(const QTextBlock& block) const
{
	const auto text = block.text();
	if (!speller || raw || text.trimmed().isEmpty() || text.size() > 16000 ||
		block.userState() > 0 || block.previous().userState() > 0 ||
		gridRow(block) || indentedCode(block))
		return {};
	if (!block.userData())
		QTextBlock(block).setUserData(new LineData);
	auto& facts = *static_cast<LineData*>(block.userData());
	if (facts.spellingRound != spellingRound || facts.checked != text)
	{
		// Addresses, code and formulas are not words.
		auto words = text;
		const auto blank = [&](qsizetype from, qsizetype length)
		{ words.replace(from, length, QString(length, ' ')); };
		blank(0, md::inlineStart(text));
		for (const auto& token : inlineTokens(block))
		{
			const bool whole = token.kind == md::Inline::Code ||
							   token.kind == md::Inline::Math ||
							   token.kind == md::Inline::Image ||
							   token.kind == md::Inline::Address ||
							   token.kind == md::Inline::Emoji ||
							   token.kind == md::Inline::Footnote;
			if (whole)
				blank(token.start, token.length);
			else
			{
				blank(token.start, token.left);
				blank(token.start + token.length - token.right, token.right);
			}
		}
		static const QRegularExpression tag("</?[A-Za-z][^>]*>");
		for (auto it = tag.globalMatch(words); it.hasNext();)
		{
			const auto match = it.next();
			blank(match.capturedStart(), match.capturedLength());
		}
		facts.checked = text;
		facts.spellingRound = spellingRound;
		facts.mistakes.clear();
		for (const auto& [start, length] : speller->check(words))
			if (start >= 0 && length > 0 && start + length <= text.size())
				facts.mistakes.append({ start, length });
	}
	auto result = facts.mistakes;
	if (active(block))
	{
		// Leave the word alone while it is typed.
		const int caret = textCursor().positionInBlock();
		result.removeIf([&](const std::pair<int, int>& range)
						{ return caret == range.first + range.second; });
	}
	return result;
}
void Editor::paintMistakes(QPainter& painter,
						   const QTextBlock& block,
						   QRectF rect) const
{
	for (const auto& [start, length] : mistakes(block))
	{
		const auto layout = block.layout();
		const auto first = layout->lineForTextPosition(start);
		if (!first.isValid())
			continue;
		const int end =
		  qMin(start + length, first.textStart() + first.textLength());
		const auto y = rect.top() + first.y() + first.ascent() + 3 * zoom;
		painter.setPen(
		  QPen(QColor(0xd64545), 1.6 * zoom, Qt::DotLine, Qt::RoundCap));
		painter.drawLine(QPointF(first.cursorToX(start), y),
						 QPointF(first.cursorToX(end), y));
	}
}
void Editor::addCorrections(QMenu& menu, const QTextCursor& place)
{
	const auto block = place.block();
	const int at = place.positionInBlock();
	for (const auto& [start, length] : mistakes(block))
	{
		if (at < start || at > start + length)
			continue;
		const auto word = block.text().sliced(start, length);
		const auto before = menu.actions().value(0);
		const auto add = [&](const QString& label, auto&& run)
		{
			auto item = new QAction(label, &menu);
			connect(item, &QAction::triggered, this, run);
			menu.insertAction(before, item);
			return item;
		};
		if (!isReadOnly())
		{
			const auto words = speller->suggestions(word).mid(0, 6);
			for (const auto& suggestion : words)
				add(
				  suggestion,
				  [this, suggestion, word, position = block.position() + start]
				  {
					  QTextCursor change(document());
					  change.setPosition(position);
					  change.setPosition(position + int(word.size()),
										 QTextCursor::KeepAnchor);
					  if (change.selectedText() == word)
						  change.insertText(suggestion);
				  });
			if (words.isEmpty())
				add(tr("No Suggestions"), [] {})->setEnabled(false);
			menu.insertSeparator(before);
		}
		const auto forget = [this]
		{
			++spellingRound;
			viewport()->update();
		};
		add(tr("Learn Spelling"),
			[word, forget]
			{
				speller->learn(word);
				forget();
			});
		add(tr("Ignore Spelling"),
			[word, forget]
			{
				speller->ignore(word);
				forget();
			});
		menu.insertSeparator(before);
		return;
	}
}
