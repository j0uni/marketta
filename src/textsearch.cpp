#include "textsearch.h"
#include "translation.h"
#include <QElapsedTimer>

namespace
{
// The interpreter counts every step, which compiled expressions do not, so only
// it stops reliably. A lower limit in the expression still applies.
constexpr auto guard = "(*LF)(*NO_JIT)(*LIMIT_MATCH=20000)";

// Whether an expression names a line break, or asks for any character at all.
bool spansLines(const QString& pattern)
{
	static const QRegularExpression named(
	  R"((?<!\\)(?:\\\\)*(?:\\(?:[nrRvX]|x0?[aA](?![0-9a-fA-F])|x\{0*[aA]\}|012|cJ)|\n))");
	static const QRegularExpression any(
	  R"(\[(?:\\s\\S|\\S\\s|\\d\\D|\\D\\d|\\w\\W|\\W\\w)\]|\(\?[a-rt-zA-Z]*s[a-zA-Z]*(?:-[a-zA-Z]*)?[:)])");
	return pattern.contains(named) || pattern.contains(any);
}
QString literal(QString text)
{
	text.replace(QChar::ParagraphSeparator, '\n');
	text.replace(QChar::LineSeparator, '\n');
	auto result = QRegularExpression::escape(text);
	// Nobody can see the difference between these.
	result.replace(QStringLiteral("\\ "), QStringLiteral(" "));
	result.replace(QStringLiteral("\\") + QChar(QChar::Nbsp),
				   QStringLiteral(" "));
	result.replace(QChar(QChar::Nbsp), ' ');
	return result.replace(' ', QStringLiteral("[ \\x{a0}]"));
}
// Unpaired surrogates would make every match fail.
QString wellFormed(QString text)
{
	if (text.isValidUtf16())
		return text;
	for (qsizetype i = 0; i < text.size(); ++i)
	{
		const auto c = text.at(i);
		if (c.isHighSurrogate() && i + 1 < text.size() &&
			text.at(i + 1).isLowSurrogate())
			++i;
		else if (c.isSurrogate())
			text[i] = QChar::ReplacementCharacter;
	}
	return text;
}
} // namespace

TextSearch::TextSearch(const SearchQuery& query)
{
	if (query.text.isEmpty())
		return;
	auto options = QRegularExpression::UseUnicodePropertiesOption |
				   QRegularExpression::MultilineOption;
	if (!query.matchCase)
		options |= QRegularExpression::CaseInsensitiveOption;
	auto body = query.regex ? query.text : literal(query.text);
	if (query.regex)
	{
		// Checked alone, so that the message is about what the user typed.
		const QRegularExpression typed(body, options);
		if (!typed.isValid())
		{
			problem = typed.errorString();
			return;
		}
		byLine = !spansLines(body);
	}
	if (query.wholeWord)
		body = "(?<![\\p{L}\\p{N}])(?:" + body + "\\E)(?![\\p{L}\\p{N}])";
	pattern.setPatternOptions(options);
	pattern.setPattern((query.regex ? guard : "(*LF)") + body);
	ready = pattern.isValid();
	if (!ready)
		problem = tr("this expression does not work with whole words");
}
TextSearch::Outcome TextSearch::scan(const QString& source,
									 const Visit& visit,
									 const std::function<bool()>& stop) const
{
	Outcome outcome;
	if (!ready)
		return outcome;
	const auto text = wellFormed(source);
	const QStringView all(text);
	for (qsizetype start = 0; start <= all.size();)
	{
		if (stop && stop())
		{
			outcome.end = End::Stopped;
			return outcome;
		}
		auto end = byLine ? all.indexOf('\n', start) : all.size();
		if (end < 0)
			end = all.size();
		const auto part = all.sliced(start, end - start);
		if (byLine && part.size() > maxLine)
			outcome.skippedLines = true;
		else
		{
			qsizetype from = 0, last = -1;
			while (from <= part.size())
			{
				const auto match = pattern.matchView(
				  part,
				  from,
				  QRegularExpression::NormalMatch,
				  QRegularExpression::DontCheckSubjectStringMatchOption);
				if (!match.hasMatch())
				{
					if (!match.isValid())
					{
						outcome.end = End::TooComplex;
						return outcome;
					}
					break;
				}
				// \K inside a lookaround can move either end backwards.
				const auto first = qMax(from, match.capturedStart());
				const auto after = qMax(first, match.capturedEnd());
				from = after;
				if (after == first)
				{
					// Move on past the whole character.
					from += first + 1 < part.size() &&
								part.at(first).isHighSurrogate()
							  ? 2
							  : 1;
				}
				// Nothing at the end of a match is not another match, so that
				// replacing .* replaces a line once.
				if (after == first && first == last)
					continue;
				last = after;
				if (!visit({ int(start + first), int(after - first) }, match) ||
					(!byLine && stop && stop()))
				{
					outcome.end = End::Stopped;
					return outcome;
				}
			}
		}
		start = end + 1;
	}
	return outcome;
}
bool TextSearch::covers(const SearchQuery& query, const QString& text)
{
	bool whole = false;
	TextSearch(query).scan(text,
						   [&](const Hit& hit, const QRegularExpressionMatch&)
						   {
							   whole =
								 hit.start == 0 && hit.length == text.size();
							   return false;
						   });
	return whole;
}
QString TextSearch::expand(const QString& replacement,
						   const QRegularExpressionMatch& match)
{
	QString result;
	const int groups = match.regularExpression().captureCount();
	for (qsizetype i = 0; i < replacement.size(); ++i)
	{
		const auto c = replacement.at(i);
		const auto next =
		  i + 1 < replacement.size() ? replacement.at(i + 1) : QChar{};
		const auto digit = [&](qsizetype at)
		{
			const auto d =
			  at < replacement.size() ? replacement.at(at) : QChar{};
			return d >= '0' && d <= '9' ? d.unicode() - '0' : -1;
		};
		if (c != '\\' && c != '$')
			result += c;
		else if (next == c)
		{
			result += c;
			++i;
		}
		else if (int group = digit(i + 1); group >= 0 && group <= groups)
		{
			++i;
			if (const int second = digit(i + 1);
				second >= 0 && 10 * group + second <= groups && group > 0)
			{
				group = 10 * group + second;
				++i;
			}
			result += match.capturedView(group);
		}
		else if (c == '\\' && (next == 'n' || next == 't'))
		{
			result += next == 'n' ? '\n' : '\t';
			++i;
		}
		else if (c == '$' && next == '&')
		{
			result += match.capturedView();
			++i;
		}
		else if (c == '$' && next == '{')
		{
			const auto close = replacement.indexOf('}', i);
			const auto name = replacement.mid(i + 2, close - i - 2);
			bool numeric = false;
			const int number = name.toInt(&numeric);
			if (close > 0 && numeric && number >= 0 && number <= groups)
				result += match.capturedView(number);
			else if (close > 0 && !name.isEmpty() &&
					 match.regularExpression().namedCaptureGroups().contains(
					   name))
				result += match.captured(name);
			else
			{
				result += c;
				continue;
			}
			i = close;
		}
		else
			result += c;
	}
	return result;
}
SearchResults findAll(const QString& text,
					  const SearchQuery& query,
					  int limit,
					  int milliseconds,
					  const QString* replacement)
{
	SearchResults results;
	const TextSearch search(query);
	results.error = search.error();
	QElapsedTimer timer;
	timer.start();
	results.outcome = search.scan(
	  text,
	  [&](const Hit& hit, const QRegularExpressionMatch& match)
	  {
		  results.hits.append(hit);
		  if (replacement)
			  results.replacements.append(
				query.regex ? TextSearch::expand(*replacement, match)
							: *replacement);
		  return results.hits.size() < limit;
	  },
	  [&] { return timer.elapsed() > milliseconds; });
	return results;
}
