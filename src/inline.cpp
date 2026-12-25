// Finds inline Markdown. The highlighter and the painter both use these tokens,
// so they always agree about what is hidden.
#include "model.h"
#include "preferences.h"
#include <algorithm>
#include <utility>
extern "C"
{
#include "../third_party/md4c/md4c.h"
}

using namespace Qt::StringLiterals;
using md::Inline;
using md::InlineToken;

namespace
{
const QRegularExpression& pattern(const Preferences& wanted)
{
	const int key = int(wanted.mathDoubleBackslash) |
					int(wanted.mathSingleBackslash) << 1 |
					int(wanted.mathGfm) << 2 | int(wanted.inlineDiff) << 3;
	static QHash<int, QRegularExpression> built;
	auto& result = built[key];
	if (!result.pattern().isEmpty())
		return result;
	// Order matters: the first alternative that matches at a position wins.
	QStringList parts;
	if (wanted.mathDoubleBackslash)
		parts << R"((?<tex2>\\\\\([^\n]+?\\\\\)|\\\\\[[^\n]+?\\\\\]))";
	if (wanted.mathSingleBackslash)
		parts << R"((?<tex1>(?<!\\)\\(?:\([^\n]+?\\\)|\[[^\n]+?\\\])))";
	if (wanted.mathGfm)
		parts << R"((?<gfm>(?<!\$)\$`[^`\n]++`\$))";
	if (wanted.inlineDiff)
		parts
		  << R"((?<added>\{\+(?!\s*\+\})[^\n]*?\+\}|\[\+(?!\s*\+\])[^\n]*?\+\]))"
		  << R"((?<gone>\{-(?!\s*-\})[^\n]*?-\}|\[-(?!\s*-\])[^\n]*?-\]))";
	parts
	  << R"((?<escape>\\[!-/:-@\[-`{-~]))"
	  << R"((?<code>(?<!`)(?<tick>`++)[^`]++(?:(?!\k<tick>(?!`))`++[^`]++)*+\k<tick>(?!`)))"
	  << R"((?<link>!?\[(?<label>(?:\\.|[^\]\[\\]++|\[[^\]\[]*+\](?:\([^()\n]*+\))?+)*+)\]\((?<goal>(?:[^()\n]++|\([^()\n]*+\))++)\)))"
	  << R"((?<note>\[\^[^\]\s]++\]))"
	  << R"((?<reference>!?\[(?<text>[^\]\[^][^\]\[]*+)\](?:\[(?<by>[^\]\[]*+)\])?+(?![(\[:])))"
	  << R"((?<address><(?:https?://|mailto:)[^<>\s]++>))"
	  << R"((?<bare>(?<![\w/.])(?:https?://|www\.)[^\s<>]*[^\s<>?!.,:;*_~'")\]]))"
	  << R"((?<tag><(?<name>u|kbd|mark|sub|sup|span|b|strong|i|em|s|del|strike|ins|code|a)(?<facts>\s[^<>\n]*+)?+>))"
	  << R"((?<img><img\s(?<source>[^<>\n]++)>))"
	  << R"((?<run>\*++|_++|(?<!~)~~(?!~)|(?<!=)==(?!=)))"
	  << R"((?<display>\$\$[^$\n]++\$\$))"
	  << R"((?<math>(?<!\$)\$(?![\s$])[^$\n]++(?<!\s)\$(?![\d$])))"
	  << R"((?<raised>\^[^\s\^]++\^))"
	  << R"((?<lowered>(?<!~)~[^\s~]++~(?!~)))"
	  << R"((?<emoji>(?<![\w:]):[a-z0-9_+\-]{1,40}+:(?!\w)))";
	result.setPattern(parts.join('|'));
	result.optimize();
	return result;
}
// Markers that may begin or end emphasis, as CommonMark defines them.
struct Run
{
	int start, count, size;
	QChar mark;
	bool opens, closes;
};
Run runAt(const QString& text, int start, int count, bool lenient)
{
	const auto end = start + count;
	char32_t before = ' ', after = ' ';
	if (start > 0)
		before = start > 1 && text.at(start - 1).isLowSurrogate()
				   ? QChar::surrogateToUcs4(text.at(start - 2),
											text.at(start - 1))
				   : text.at(start - 1).unicode();
	if (end < text.size())
		after = end + 1 < text.size() && text.at(end).isHighSurrogate()
				  ? QChar::surrogateToUcs4(text.at(end), text.at(end + 1))
				  : text.at(end).unicode();
	const auto sign = [](char32_t c)
	{ return QChar::isPunct(c) || QChar::isSymbol(c); };
	const bool space = QChar::isSpace(before), gap = QChar::isSpace(after);
	const bool sign1 = sign(before), sign2 = sign(after);
	// Chinese and Japanese text has no spaces around emphasis.
	const bool wide = lenient && (md_is_east_asian(before) || md_is_east_asian(after));
	const bool left = !gap && (!sign2 || space || sign1 || wide);
	const bool right = !space && (!sign1 || gap || sign2 || wide);
	Run run{ start, count, count, text.at(start), left, right };
	if (run.mark == '_')
	{
		run.opens = left && (!right || sign1 || wide);
		run.closes = right && (!left || sign2 || wide);
	}
	return run;
}
QList<InlineToken> pairs(const QList<Run>& runs)
{
	QList<InlineToken> result;
	QList<Run> open;
	// Where the search for an opener has already failed. It keeps this linear.
	QHash<int, int> barren;
	for (auto run : runs)
	{
		while (run.closes && run.count > 0)
		{
			const int key = run.mark.unicode() * 8 + int(run.opens) * 4 +
							run.size % 3;
			const int floor = barren.value(key, -1);
			auto at = open.size() - 1;
			for (; at >= 0 && open.at(at).start > floor; --at)
			{
				const auto& other = open.at(at);
				if (other.mark == run.mark &&
					(!(other.closes || run.opens) ||
					 (other.size + run.size) % 3 || !(run.size % 3)))
					break;
			}
			if (at < 0 || open.at(at).start <= floor)
			{
				barren[key] = run.start - 1;
				break;
			}
			auto& other = open[at];
			const int width = run.count > 1 && other.count > 1 ? 2 : 1;
			const int start = other.start + other.count - width;
			const int length = run.start + width - start;
			const auto kind = run.mark == '~'	? Inline::Strike
							  : run.mark == '=' ? Inline::Mark
							  : width == 2		? Inline::Strong
												: Inline::Emphasis;
			if (width == 1 && !result.isEmpty() &&
				result.last().kind == Inline::Strong &&
				result.last().start == start + 1 &&
				result.last().length == length - 2)
				result.last() = {
					Inline::StrongEmphasis, start, length, 3, 3, {}
				};
			else
				result.append({ kind, start, length, width, width, {} });
			other.count -= width;
			run.start += width;
			run.count -= width;
			open.resize(at + int(other.count > 0));
		}
		if (run.opens && run.count > 0)
			open.append(run);
	}
	return result;
}
QString attribute(QStringView facts, QLatin1StringView name)
{
	static const QRegularExpression pair(
	  R"re(([A-Za-z-]++)\s*+=\s*+(?:"([^"]*+)"|'([^']*+)'|([^\s"'>]++)))re");
	for (auto it = pair.globalMatchView(facts); it.hasNext();)
	{
		const auto match = it.next();
		if (match.capturedView(1).compare(name, Qt::CaseInsensitive) == 0)
			return match.captured(2) + match.captured(3) + match.captured(4);
	}
	return {};
}
Inline tagKind(QStringView name)
{
	static const QHash<QStringView, Inline> kinds{
		{ u"u", Inline::Underline },	{ u"ins", Inline::Underline },
		{ u"kbd", Inline::Code },		{ u"code", Inline::Code },
		{ u"sub", Inline::Subscript },	{ u"sup", Inline::Superscript },
		{ u"mark", Inline::Mark },		{ u"b", Inline::Strong },
		{ u"strong", Inline::Strong },	{ u"i", Inline::Emphasis },
		{ u"em", Inline::Emphasis },	{ u"s", Inline::Strike },
		{ u"del", Inline::Strike },		{ u"strike", Inline::Strike },
		{ u"span", Inline::Styled },	{ u"a", Inline::Link }
	};
	return kinds.value(name, Inline::Styled);
}
struct Scanner
{
	const QHash<QString, QString>& known;
	const Preferences& wanted = preferences();
	QList<InlineToken> result;

	void scan(const QString& text, int from, int offset, int depth, bool linked)
	{
		constexpr int maxDepth = 8;
		const auto& tokens = pattern(wanted);
		QList<Run> runs;
		QHash<QString, qsizetype> closings;
		auto inner = [&](qsizetype start, qsizetype length, bool link)
		{
			if (depth < maxDepth && length > 0)
				scan(text.sliced(start, length),
					 0,
					 offset + int(start),
					 depth + 1,
					 linked || link);
		};
		for (qsizetype at = from; at < text.size();)
		{
			const auto match =
			  tokens.match(text,
						   at,
						   QRegularExpression::NormalMatch,
						   QRegularExpression::DontCheckSubjectStringMatchOption);
			if (!match.hasMatch())
				break;
			const auto has = [&](QLatin1StringView name)
			{ return match.hasCaptured(name); };
			const auto start = match.capturedStart();
			InlineToken token{ Inline::Escape,
							   offset + int(start),
							   int(match.capturedLength()),
							   1,
							   1,
							   {} };
			// Text that only looks like markup may still contain some.
			at = start + 1;
			if (has("run"_L1))
			{
				at = match.capturedEnd();
				if (text.at(start) != '=' || wanted.highlight)
					runs.append(runAt(text,
									  int(start),
									  token.length,
									  wanted.cjkEmphasis));
				continue;
			}
			if (has("escape"_L1))
				token.right = 0;
			else if (has("tex1"_L1) || has("tex2"_L1) || has("gfm"_L1) ||
					 has("display"_L1) || has("math"_L1))
			{
				const bool dollars = has("display"_L1) || has("math"_L1);
				if (dollars && !wanted.mathDollars)
					continue;
				token.kind = Inline::Math;
				token.left = token.right = has("tex2"_L1)	? 3
										   : has("math"_L1) ? 1
															: 2;
				token.display =
				  has("display"_L1) ||
				  (!dollars && !has("gfm"_L1) &&
				   text.at(start + token.left - 1) == '[');
				token.target = text.sliced(start + token.left,
										   token.length - 2 * token.left);
			}
			else if (has("added"_L1) || has("gone"_L1))
			{
				token.kind =
				  has("added"_L1) ? Inline::Inserted : Inline::Deleted;
				token.left = token.right = 2;
			}
			else if (has("code"_L1))
			{
				token.kind = Inline::Code;
				token.left = token.right = int(match.capturedLength("tick"_L1));
			}
			else if (has("link"_L1) || has("reference"_L1))
			{
				const bool direct = has("link"_L1);
				const auto label = direct ? "label"_L1 : "text"_L1;
				if (direct)
					token.target = md::address(match.capturedView("goal"_L1));
				else
				{
					const auto by = match.capturedView("by"_L1);
					const auto found = known.constFind(md::referenceLabel(
					  by.isEmpty() ? match.capturedView(label) : by));
					if (found == known.cend())
						continue;
					token.target = found.value();
				}
				const bool image = text.at(start) == '!';
				if (linked && !image)
					continue;
				token.kind = image && !match.capturedView().contains('\n')
							   ? Inline::Image
							   : Inline::Link;
				token.left = int(match.capturedStart(label) - start);
				token.right =
				  int(match.capturedEnd() - match.capturedEnd(label));
				if (!image)
					inner(match.capturedStart(label),
						  match.capturedLength(label),
						  true);
			}
			else if (has("note"_L1))
			{
				if (!wanted.footnotes)
					continue;
				token.kind = Inline::Footnote;
				token.left = 2;
				token.target = match.captured().sliced(2, token.length - 3);
			}
			else if (has("address"_L1) || has("bare"_L1))
			{
				const bool bare = has("bare"_L1);
				if (linked)
				{
					at = match.capturedEnd();
					continue;
				}
				token.kind = Inline::Address;
				token.left = token.right = int(!bare);
				token.target =
				  match.captured().sliced(token.left,
										  token.length - 2 * token.left);
				if (token.target.startsWith("www."_L1))
					token.target.prepend("http://"_L1);
			}
			else if (has("img"_L1))
			{
				if (!wanted.renderHtml)
					continue;
				const auto facts = match.capturedView("source"_L1);
				token.kind = Inline::Image;
				token.target = attribute(facts, "src"_L1);
				token.width = qBound(0, attribute(facts, "width"_L1).toInt(), 4000);
				if (token.target.isEmpty())
					continue;
				token.left = token.length;
				token.right = 0;
			}
			else if (has("tag"_L1))
			{
				const auto name = match.captured("name"_L1);
				const auto closing = "</"_L1 + name + '>';
				if (!wanted.renderHtml)
					continue;
				if (!closings.contains(name))
					closings.insert(name, text.lastIndexOf(closing));
				if (closings.value(name) < match.capturedEnd())
					continue;
				// Skip pairs of the same tag inside this one.
				auto end = text.indexOf(closing, match.capturedEnd());
				const QString opening = '<' + name;
				auto nested = match.capturedEnd();
				for (int guard = 0; guard < maxDepth && end >= 0; ++guard)
				{
					nested = text.indexOf(opening, nested);
					if (nested < 0 || nested > end)
						break;
					nested += opening.size();
					if (nested < text.size() &&
						(text.at(nested) == '>' || text.at(nested).isSpace()))
						end = text.indexOf(closing, end + closing.size());
				}
				if (end < 0)
					continue;
				token.kind = tagKind(name);
				const auto facts = match.capturedView("facts"_L1);
				if (token.kind == Inline::Link)
					token.target = attribute(facts, "href"_L1);
				else if (token.kind == Inline::Styled)
					token.target = attribute(facts, "style"_L1);
				if (token.kind == Inline::Link &&
					(token.target.isEmpty() || linked))
					continue;
				token.left = int(match.capturedLength());
				token.right = int(closing.size());
				token.length = int(end + closing.size() - start);
				inner(match.capturedEnd(),
					  end - match.capturedEnd(),
					  token.kind == Inline::Link);
			}
			else if (has("raised"_L1) || has("lowered"_L1))
			{
				if (!wanted.superSubScript)
					continue;
				token.kind =
				  has("raised"_L1) ? Inline::Superscript : Inline::Subscript;
				inner(start + 1, token.length - 2, false);
			}
			else
			{
				token.target =
				  md::emoji(match.capturedView().sliced(1, token.length - 2));
				if (token.target.isEmpty())
					continue;
				token.kind = Inline::Emoji;
			}
			at = start + token.length;
			result.append(token);
		}
		for (auto token : pairs(runs))
		{
			token.start += offset;
			result.append(token);
		}
	}
};
} // namespace

namespace md
{
QColor styleColor(QStringView style, const QString& property)
{
	static const QRegularExpression rgb(
	  R"(^rgba?\(\s*(\d{1,3})\s*,\s*(\d{1,3})\s*,\s*(\d{1,3})\s*(?:,\s*([\d.]+)\s*)?\)$)");
	for (const auto& entry : style.split(u';'))
	{
		const auto colon = entry.indexOf(':');
		if (colon < 0 ||
			entry.first(colon).trimmed().compare(property, Qt::CaseInsensitive))
			continue;
		const auto value = entry.sliced(colon + 1).trimmed();
		if (const auto parts = rgb.matchView(value); parts.hasMatch())
			return QColor(qMin(255, parts.capturedView(1).toInt()),
						  qMin(255, parts.capturedView(2).toInt()),
						  qMin(255, parts.capturedView(3).toInt()),
						  parts.capturedView(4).isEmpty()
							? 255
							: qBound(0,
									 qRound(parts.capturedView(4).toDouble() *
											255),
									 255));
		return QColor::fromString(value);
	}
	return {};
}
QString referenceLabel(QStringView text)
{
	return text.toString().simplified().toCaseFolded();
}
QString address(QStringView destination)
{
	static const QRegularExpression title(R"re(\s+(?:"[^"]*"|'[^']*')\s*$)re");
	auto result = destination.toString().trimmed();
	if (const auto match = title.match(result); match.hasMatch())
		result.truncate(match.capturedStart());
	if (result.size() > 2 && result.startsWith('<') && result.endsWith('>'))
		result = result.sliced(1, result.size() - 2);
	return result;
}
QHash<QString, QString> references(const QString& source)
{
	QHash<QString, QString> result;
	if (!source.contains("]:"))
		return result;
	static const QRegularExpression definition(
	  R"((?m)^ {0,3}\[([^\]\[^][^\]\[\n]*+)\]:[ \t]*+(<[^>\n]*+>|\S++))");
	auto it = definition.globalMatch(source);
	while (it.hasNext() && result.size() < 100000)
	{
		const auto match = it.next();
		const auto label = referenceLabel(match.capturedView(1));
		if (!result.contains(label))
			result.insert(label, address(match.capturedView(2)));
	}
	return result;
}
int inlineStart(const QString& line)
{
	if (const auto title = header.match(line); title.hasMatch())
		return int(title.capturedStart(2));
	if (const auto item = list.match(line); item.hasMatch())
		return int(item.capturedEnd());
	static const QRegularExpression note(R"(^ {0,3}\[\^[^\]\s]++\]:[ \t]*)");
	if (const auto label = note.match(line); label.hasMatch())
		return int(label.capturedEnd());
	static const QRegularExpression definition(
	  R"(^ {0,3}\[[^\]\[^][^\]\[]*+\]:[ \t]*+\S)");
	return definition.match(line).hasMatch() ? int(line.size()) : 0;
}
QList<InlineToken> inlineTokens(const QString& text,
								int from,
								const QHash<QString, QString>& known)
{
	Scanner scanner{ known, preferences(), {} };
	scanner.scan(text, from, 0, 0, false);
	// Outer tokens come before the ones inside them.
	std::stable_sort(scanner.result.begin(),
					 scanner.result.end(),
					 [](const InlineToken& a, const InlineToken& b)
					 {
						 return a.start != b.start ? a.start < b.start
												   : a.length > b.length;
					 });
	return scanner.result;
}
} // namespace md
