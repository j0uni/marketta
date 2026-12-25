#include "globs.h"

namespace
{
QString expression(const QString& glob)
{
	QString result;
	int braces = 0;
	for (qsizetype i = 0; i < glob.size(); ++i)
	{
		const auto c = glob.at(i);
		if (c == '*' && glob.mid(i, 3) == u"**/")
		{
			result += "(?:.*/)?";
			i += 2;
		}
		else if (c == '*' && glob.mid(i, 2) == u"**")
		{
			result += ".*";
			++i;
		}
		else if (c == '*')
			result += "[^/]*";
		else if (c == '?')
			result += "[^/]";
		else if (c == '{' && glob.indexOf('}', i) > 0)
		{
			result += "(?:";
			++braces;
		}
		else if (c == '}' && braces > 0)
		{
			result += ')';
			--braces;
		}
		else if (c == ',' && braces > 0)
			result += '|';
		else if (const auto end = glob.indexOf(']', i + 2); c == '[' && end > 0)
		{
			auto set = glob.sliced(i + 1, end - i - 1);
			const bool negated = set.startsWith('!') || set.startsWith('^');
			set = set.sliced(int(negated));
			set.replace('\\', "\\\\").replace('[', "\\[").replace('^', "\\^");
			result += (negated ? "[^/" : "[") + set + "]";
			i = end;
		}
		else
			result += QRegularExpression::escape(c);
	}
	return result + QString(")").repeated(braces);
}
} // namespace

Globs::Globs(const QStringList& patterns)
{
	for (auto pattern : patterns)
	{
		pattern = pattern.trimmed();
		if (pattern.startsWith("./"))
			pattern.remove(0, 2);
		while (pattern.endsWith('/'))
			pattern.chop(1);
		if (pattern.isEmpty())
			continue;
		const bool whole = pattern.contains('/');
		if (pattern.startsWith('/'))
			pattern.remove(0, 1);
		const QRegularExpression rule(
		  QRegularExpression::anchoredPattern(expression(pattern)),
		  QRegularExpression::CaseInsensitiveOption);
		if (rule.isValid())
			(whole ? paths : names).append(rule);
	}
}
bool Globs::match(const QString& relative) const
{
	const auto name = relative.sliced(relative.lastIndexOf('/') + 1);
	for (const auto& rule : names)
		if (rule.match(name).hasMatch())
			return true;
	for (const auto& rule : paths)
		if (rule.match(relative).hasMatch())
			return true;
	return false;
}
