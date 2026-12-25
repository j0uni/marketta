#include "code.h"
#include "editor.h"
#include "formula.h"
#include "preferences.h"
#include "structure.h"
#include "themes.h"
#include <QFontMetricsF>
#include <QTextBlock>

Syntax::Syntax(Editor* owner)
  : Highlighter(owner->document())
  , editor(owner)
{
}

void Syntax::begin()
{
	if (editor)
		editor->forgetInline();
}
QTextBlock Syntax::reach(const QTextBlock& block, bool down) const
{
	return editor && !editor->raw ? editor->paragraphEdge(block, down) : block;
}
void Syntax::highlightBlock(const QString& line)
{
	if (!editor)
		return;
	const auto& theme = editor->colors;
	const auto z = editor->zoom;
	const auto block = currentBlock();
	const auto current = editor->active(block);
	const auto caret = editor->textCursor().positionInBlock();
	const auto length = int(line.size());
	const bool front = block.blockNumber() < editor->frontLines;
	const auto before = front ? 0 : previousBlockState();
	const bool quoted = preferences().multilineQuotes && md::quoted(before);
	const auto carried = before > 0 ? before & ~md::quotedBit : before;
	const auto prev = carried > 0 ? carried & md::fenceBits : carried;
	const auto fence = md::fenceAt(line);
	const int state = front ? int(block.blockNumber() + 1 < editor->frontLines)
							: md::nextState(prev, line, fence);
	const bool quoteMark = preferences().multilineQuotes && !front &&
						   prev <= 0 && md::quoteFence(line) &&
						   (quoted || md::quoteCloses(block));
	const bool html =
	  prev > md::htmlState || state > md::htmlState ||
	  (prev <= 0 && !state && preferences().renderHtml && md::htmlBegins(line));
	const bool inside = prev > 4 && !html;
	const bool opening = !inside && !html && state > 4;
	const bool closing = inside && !state;
	// The language and its open comment or string travel with the fence.
	const int language =
	  html		? code::language(u"html")
	  : opening ? code::language(fence.capturedView(2))
				: (carried >> 12) & 0xff;
	int open =
	  prev > 4 && !closing ? (carried >> 20) & code::maxState : 0;
	const auto parts = (html || (inside && !closing)) && length <= 16000
						 ? code::spans(language, line, open)
						 : QList<code::Span>{};
	const int plain =
	  state > 4 ? state | language << 12 | open << 20 : state;
	setCurrentBlockState(quoted == quoteMark ? plain
						 : plain > 0		 ? plain | md::quotedBit
											 : md::quotedProse);
	editor->queueIndent(block);
	if (line.isEmpty())
		return;
	QTextCharFormat base;
	base.setForeground(theme.ink);
	base.setFont(theme.font(16 * z));
	setFormat(0, length, base);
	if (length > 16000 && !line.startsWith("!["))
		return;
	auto hide = [&](int from, int amount, qreal px = 1)
	{
		QTextCharFormat invisible;
		auto font = theme.font(px);
		font.setStretch(10);
		invisible.setFont(font);
		invisible.setForeground(Qt::transparent);
		setFormat(from, amount, invisible);
	};
	auto tint = [&](int start, int size, QColor color)
	{
		QTextCharFormat ink = base;
		ink.setForeground(color);
		setFormat(start, size, ink);
	};
	const bool mathLine = md::mathState(prev) || md::mathState(state);
	const bool boundary = mathLine && md::mathMark(line);
	if (!editor->raw &&
		(opening || closing || mathLine || editor->htmlAnchor(block)))
	{
		const int height = editor->diagramHeight(block);
		if (height > 0)
		{
			hide(0, length);
			hide(0, 1, editor->strut(height));
			return;
		}
	}
	if (front && !editor->raw)
	{
		base.setFont(theme.font(13 * z, true));
		base.setForeground(theme.muted);
		setFormat(0, length, base);
		static const QRegularExpression key(
		  R"(^\s*["']?[\w.\- ]+["']?\s*[:=])");
		if (const auto name = key.match(line); name.hasMatch())
			tint(0, int(name.capturedLength()), theme.link);
		return;
	}
	if (mathLine)
	{
		if (!current && !editor->raw && !editor->editedFormula(block))
		{
			hide(0, length);
			hide(0, 1, (boundary ? 5 : 21) * z);
		}
		else
		{
			base.setFont(theme.font(15 * z, true));
			base.setForeground(theme.link);
			setFormat(0, length, base);
		}
		return;
	}
	if (!editor->raw && !current && !inside && md::isContents(line) &&
		!editor->contents.isEmpty())
	{
		hide(0, length);
		hide(0, 1, editor->strut(25 * z * qreal(editor->contents.size())));
		return;
	}
	const auto title = md::header.match(line);
	const auto list = md::listItem(block);
	if (editor->raw || inside || opening || html)
	{
		base.setFont(theme.font(editor->codeSize(), true));
		base.setForeground(theme.ink);
		setFormat(0, length, base);
		if (opening || closing)
		{
			tint(0, length, theme.muted);
			if (!editor->raw && !current)
			{
				hide(0, length);
				hide(0, 1, 7 * z);
			}
		}
		else if (inside || html)
		{
			for (const auto& part : parts)
				tint(part.start, part.length, code::color(part.kind, theme));
		}
		else if (title.hasMatch())
			tint(0, length, theme.link);
		else if (list.hasMatch())
			tint(0, int(list.capturedEnd()), theme.link);
		return;
	}
	if (const auto address = editor->imageAddress(line); !address.isEmpty())
	{
		const auto bitmap = editor->picture(address);
		if (!bitmap.isNull() && !current)
		{
			hide(0, length);
			hide(0,
				 1,
				 qMax(1.0,
					  editor->strut(editor->pictureBox(line, bitmap).height())));
			return;
		}
		// The line of the cursor shows its source, also with the cursor at
		// either end, where an image inside text would stay a picture.
		if (!bitmap.isNull())
		{
			base.setForeground(theme.link);
			setFormat(0, length, base);
			return;
		}
	}
	if (length > 16000)
		return;
	const int depth = md::headingDepth(block);
	if (md::headingDepth(block.previous()) &&
		md::underlined(block.previous().text(), line) &&
		!md::header.match(block.previous().text()).hasMatch())
	{
		tint(0, length, theme.muted);
		if (!current)
		{
			hide(0, length);
			hide(0, 1, 4 * z);
		}
		return;
	}
	if (md::rule.match(line).hasMatch() && !current)
	{
		hide(0, length);
		hide(0, 1, 10 * z);
		return;
	}
	if (quoteMark)
	{
		tint(0, length, theme.muted);
		if (!current)
		{
			hide(0, length);
			hide(0, 1, 4 * z);
		}
		return;
	}
	if (quoted)
	{
		base.setForeground(theme.muted);
		setFormat(0, length, base);
	}
	if (editor->gridRow(block))
	{
		hide(0, length);
		if (md::tableDivider(block))
			return;
		// The first hidden character carries the row height. Lines are
		// higher than their font.
		auto face = theme.font(100);
		const auto ratio =
		  preferences().lineHeight * QFontMetricsF(face).height() / 100;
		const auto pixels = qBound(
		  editor->strut(32.4 * z), editor->rowHeight(block) / ratio, 4000.0);
		face = theme.font(pixels);
		face.setStretch(10);
		face.setLetterSpacing(
		  QFont::AbsoluteSpacing,
		  1 - QFontMetricsF(face).horizontalAdvance(line.at(0)));
		QTextCharFormat strut;
		strut.setFont(face);
		strut.setForeground(Qt::transparent);
		setFormat(0, 1, strut);
		return;
	}
	if (editor->indentedCode(block))
	{
		base.setFont(theme.font(editor->codeSize(), true));
		setFormat(0, length, base);
		return;
	}
	int begin = 0;
	if (depth)
	{
		base.setFont(theme.font(md::textSize(block) * z));
		base.setFontWeight(QFont::Bold);
		if (depth == 6)
			base.setForeground(theme.muted);
		setFormat(0, length, base);
		begin = title.hasMatch() ? int(title.capturedStart(2)) : 0;
		if (!current || caret == 0 || caret >= begin)
		{
			hide(0, begin);
			if (begin > 1)
			{
				// The caret at the start of the title takes its height from the
				// character before it, so that one keeps its size, not its
				// width.
				auto strut = base;
				auto face = base.font();
				face.setLetterSpacing(
				  QFont::AbsoluteSpacing,
				  -QFontMetricsF(face).horizontalAdvance(line.at(begin - 1)));
				strut.setFont(face);
				strut.setForeground(Qt::transparent);
				setFormat(begin - 1, 1, strut);
			}
		}
		else
			tint(0, begin, theme.muted);
	}
	else if (list.hasMatch())
	{
		begin = int(list.capturedEnd());
		const auto start = int(list.capturedStart(2));
		const auto bullet = list.captured(2);
		const bool checked =
		  list.captured(4).contains('x', Qt::CaseInsensitive);
		if (bullet == ">" || checked || list.capturedView(1).contains('>'))
		{
			base.setForeground(theme.muted);
			if (checked)
				base.setFontStrikeOut(true);
			setFormat(0, length, base);
		}
		bool heads = false;
		if (const auto alert = md::quoteAlert(block, &heads))
		{
			base.setForeground(theme.ink);
			setFormat(0, length, base);
			// The editor paints the name of the alert over its marker.
			if (heads)
				tint(begin,
					 length - begin,
					 current ? legible(alert->color, { theme.paper }, 4.5)
							 : QColor(Qt::transparent));
		}
		if (!current || caret >= begin)
		{
			// The editor paints the marker in the block indent. Collapse its
			// source to zero width so that the first line starts where wrapped
			// lines do. Tabs ignore letter spacing, so the marker offsets them.
			const auto collapse = [&](int from, int to, qreal target)
			{
				auto text = line.sliced(from, to - from);
				text.remove('\t');
				if (text.isEmpty())
					return;
				auto face = theme.font(16 * z);
				const auto extent = QFontMetricsF(face).horizontalAdvance(text);
				face.setLetterSpacing(QFont::AbsoluteSpacing,
									  (target - extent) / qreal(text.size()));
				auto mark = base;
				mark.setForeground(Qt::transparent);
				mark.setFont(face);
				setFormat(from, to - from, mark);
			};
			const auto stop = editor->tabStopDistance();
			const auto after =
			  qreal(line.sliced(start, begin - start).count('\t'));
			collapse(0, start, 0);
			collapse(start,
					 begin,
					 (after > 0 ? 0.5 : 0) -
					   stop * (after + qreal(line.first(start).count('\t'))));
		}
	}
	else if ((begin = md::inlineStart(line)))
	{
		// The label of a footnote or of a link address.
		tint(0, begin, theme.muted);
		if (begin == length)
			return;
	}
	// Formats of the tokens around the current one.
	QList<std::pair<int, QTextCharFormat>> around;
	const auto tokens = editor->inlineTokens(block);
	for (const auto& token : tokens)
	{
		const int at = token.start, end = token.start + token.length;
		const bool editing = current && caret > at && caret < end;
		while (!around.isEmpty() && around.last().first <= at)
			around.removeLast();
		const auto outer = around.isEmpty() ? base : around.last().second;
		auto fmt = outer;
		switch (token.kind)
		{
			case md::Inline::Link:
			case md::Inline::Address:
				fmt.setForeground(theme.link);
				fmt.setFontUnderline(true);
				break;
			case md::Inline::Footnote:
				fmt.setForeground(theme.link);
				fmt.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
				break;
			case md::Inline::Code:
				fmt.setFont(theme.font(editor->codeSize(), true));
				fmt.setBackground(theme.stripe);
				if (!around.isEmpty())
				{
					fmt.setFontWeight(outer.fontWeight());
					fmt.setFontItalic(outer.fontItalic());
					fmt.setFontUnderline(outer.fontUnderline());
					fmt.setFontStrikeOut(outer.fontStrikeOut());
				}
				break;
			case md::Inline::Strong:
				fmt.setFontWeight(QFont::Bold);
				break;
			case md::Inline::StrongEmphasis:
				fmt.setFontWeight(QFont::Bold);
				fmt.setFontItalic(true);
				break;
			case md::Inline::Emphasis:
				fmt.setFontItalic(true);
				break;
			case md::Inline::Underline:
				fmt.setFontUnderline(true);
				break;
			case md::Inline::Strike:
				fmt.setFontStrikeOut(true);
				break;
			case md::Inline::Mark:
				fmt.setBackground(QColor(246, 203, 79, 115));
				break;
			case md::Inline::Superscript:
				fmt.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
				break;
			case md::Inline::Subscript:
				fmt.setVerticalAlignment(QTextCharFormat::AlignSubScript);
				break;
			case md::Inline::Emoji:
				break;
			case md::Inline::Math:
				fmt.setFontItalic(true);
				fmt.setFontFamilies({ "Georgia" });
				break;
			case md::Inline::Escape:
				break;
			case md::Inline::Image:
				fmt.setForeground(theme.link);
				fmt.setFontUnderline(true);
				break;
			case md::Inline::Inserted:
				fmt.setBackground(QColor(63, 154, 91, 70));
				break;
			case md::Inline::Deleted:
				fmt.setBackground(QColor(209, 67, 67, 70));
				fmt.setFontStrikeOut(true);
				break;
			case md::Inline::Styled:
				if (const auto color = md::styleColor(token.target, "color");
					color.isValid())
					fmt.setForeground(color);
				if (const auto color =
					  md::styleColor(token.target, "background-color");
					color.isValid())
					fmt.setBackground(color);
				break;
		}
		around.append({ end, fmt });
		setFormat(at, token.length, fmt);
		if (editing || (current && caret == at + 1 && token.left == 1 &&
						token.kind == md::Inline::Escape))
		{
			tint(at, token.left, theme.muted);
			tint(end - token.right, token.right, theme.muted);
			continue;
		}
		const auto size = md::textSize(block);
		const auto formula = token.kind == md::Inline::Math
							   ? math::typeset(token.target, token.display)
							   : nullptr;
		if (!editor->drawn(token))
		{
			// An HTML image that cannot be shown keeps its source.
			if (token.kind == md::Inline::Image && token.left == token.length)
				continue;
			if (token.left)
				hide(at, token.left);
			if (token.right)
				hide(end - token.right, token.right);
			continue;
		}
		// The first character keeps the space for what is painted here.
		hide(at, token.length);
		if (const int rest = token.length - 1; rest > 0)
		{
			// Long formulas would leave a gap of a pixel for every few letters.
			auto thin = theme.font(1);
			thin.setLetterSpacing(QFont::AbsoluteSpacing,
								  -QFontMetricsF(thin).horizontalAdvance(
									line.sliced(at + 1, rest)) /
									rest);
			QTextCharFormat invisible;
			invisible.setFont(thin);
			invisible.setForeground(Qt::transparent);
			setFormat(at + 1, rest, invisible);
		}
		auto strut = base;
		auto face = base.font();
		if (token.kind == md::Inline::Image)
		{
			const auto height = editor->imageSize(token).height();
			const double grow = height / QFontMetricsF(face).ascent();
			if (grow > 1)
				face.setPixelSize(qMin(2000, qCeil(face.pixelSize() * grow)));
		}
		if (formula)
		{
			// The line must be tall enough for the formula.
			const QFontMetricsF metrics(face);
			const double unit = size * z / math::em;
			const double grow =
			  qMax(formula->ascent * unit / metrics.ascent(),
				   formula->descent * unit / qMax(1.0, metrics.descent()));
			if (grow > 1)
				face.setPixelSize(qMin(2000, qCeil(face.pixelSize() * grow)));
		}
		face.setLetterSpacing(
		  QFont::AbsoluteSpacing,
		  editor->pictogramWidth(token, size) -
			QFontMetricsF(face).horizontalAdvance(line.at(at)));
		strut.setFont(face);
		strut.setForeground(Qt::transparent);
		setFormat(at, 1, strut);
	}
}
