#include "chemistry.h"
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <optional>
#include <utility>

namespace
{
constexpr int maxNesting = 20;

// The index after the bracket that closes the one at start.
qsizetype closing(const QString& text, qsizetype start)
{
	const auto open = text.at(start);
	const auto close = open == '{' ? QChar('}') : QChar(']');
	int depth = 0, braces = 0;
	for (auto i = start; i < text.size(); ++i)
	{
		const auto c = text.at(i);
		if (c == '\\')
			++i;
		else if (c == open)
			++depth;
		else if (c == close && !braces && !--depth)
			return i + 1;
		else if (open != '{' && (c == '{' || c == '}'))
			braces += c == '{' ? 1 : -1;
	}
	return -1;
}

class Writer
{
  public:
	Writer(const QString& source, int depth)
	  : text(source.trimmed())
	  , level(depth)
	{
	}
	QString result()
	{
		// Deeper input is not chemistry. The formula parser reports it.
		if (level > maxNesting)
			return "\\ce";
		while (at < text.size())
		{
			const auto start = at;
			step();
			// A character that no rule takes stands for itself.
			if (at == start)
				out += text.at(at++);
		}
		return out;
	}

  private:
	// What stands before the current position.
	enum class Before
	{
		Nothing,
		Element
	};
	QChar look(qsizetype ahead = 0) const
	{
		return at + ahead < text.size() ? text.at(at + ahead) : QChar();
	}
	std::optional<QString> take(const QRegularExpression& pattern)
	{
		const auto match =
		  pattern.match(text,
						at,
						QRegularExpression::NormalMatch,
						QRegularExpression::AnchorAtOffsetMatchOption);
		if (!match.hasMatch() || match.capturedLength() == 0)
			return std::nullopt;
		at += match.capturedLength();
		return match.captured();
	}
	QString inner(const QString& part) const
	{
		return Writer(part, level + 1).result();
	}
	QString group()
	{
		const auto end = closing(text, at);
		// An unclosed group stays open, so that the formula reports it.
		const auto content =
		  end < 0 ? text.sliced(at) : text.sliced(at + 1, end - at - 2);
		at = end < 0 ? text.size() : end;
		return content;
	}
	static QString upright(const QString& part)
	{
		return part.isEmpty() ? part : "\\mathrm{" + part + "}";
	}
	// Whether a sign here is a charge and not a bond or an operator.
	bool charge() const
	{
		static const QRegularExpression rest(
		  "[+\\-](?:$|[\\s\\]),;}/]|\\((?:aq|s|l|g|cr)\\))");
		return before == Before::Element &&
			   rest
				 .match(text,
						at,
						QRegularExpression::NormalMatch,
						QRegularExpression::AnchorAtOffsetMatchOption)
				 .hasMatch();
	}
	void raise(const QString& script)
	{
		out += "{\\vphantom{X}}^{" + script + '}';
	}
	QString script()
	{
		++at;
		if (look() == '{')
		{
			auto content = group();
			static const QRegularExpression simple("^[a-z]$");
			if (simple.match(content).hasMatch())
				return content;
			static const QRegularExpression plain("^[A-Za-z0-9+\\-.,/*() ]+$");
			if (!plain.match(content).hasMatch())
				return inner(content);
			QString result;
			for (const auto c : std::as_const(content))
				result += c == '.'	 ? QStringLiteral("{\\bullet}")
						  : c == '*' ? QStringLiteral("{*}")
						  : c == '+' || c == '-' || c == ','
							? '{' + QString(c) + '}'
						  : c.isLetter() && content.size() == 1
							? upright(c)
						  : c.isUpper() ? upright(c)
										: QString(c);
			return result;
		}
		static const QRegularExpression run(
		  "\\d*[+\\-](?!\\d)|[+\\-]?\\d+|[.•]+[+\\-]?|\\*+|[A-Za-z]");
		const auto found = take(run);
		if (!found)
			return at < text.size() && look() == '\\' ? command() : QString{};
		auto result = *found;
		if (result.startsWith('.') || result.startsWith(u'•'))
			result.replace(QChar('.'), "{\\bullet}").replace(QChar(u'•'), "{\\bullet}");
		else if (result.at(0).isUpper())
			result = upright(result);
		result.replace('+', "{+}").replace('-', "{-}");
		return result;
	}
	QString command()
	{
		static const QRegularExpression word("\\\\(?:[A-Za-z]+|.)");
		const auto name = take(word).value_or(QStringLiteral("\\"));
		if (name.size() <= 1)
		{
			at = text.size();
			return name;
		}
		if (name == "\\bond")
		{
			const auto kind = look() == '{' ? group() : QString{};
			static const QString dash = QStringLiteral(
			  "\\rule[.23em]{.16em}{.04em}\\kern.12em");
			static const QHash<QString, QString> bonds{
				{ "-", "{-}" },
				{ "1", "{-}" },
				{ "=", "{=}" },
				{ "2", "{=}" },
				{ "#", "{\\equiv}" },
				{ "3", "{\\equiv}" },
				{ "~", "{\\kern.12em" + dash + dash + dash + '}' },
				{ "...", "{{\\cdot}{\\cdot}{\\cdot}}" },
				{ "....", "{{\\cdot}{\\cdot}{\\cdot}{\\cdot}}" },
				{ "->", "{\\rightarrow}" },
				{ "<-", "{\\leftarrow}" }
			};
			return bonds.value(kind, QStringLiteral("\\bond"));
		}
		if (name == "\\ce")
			return look() == '{' ? '{' + inner(group()) + '}' : name;
		// These hold chemistry again. The first argument of some does not.
		static const QSet<QString> outer{
			"\\color",	   "\\textcolor",	"\\overset",	"\\underset",
			"\\underbrace", "\\overbrace",	"\\cancel",		"\\bcancel",
			"\\xcancel",	"\\underline",	"\\overline",	"\\boxed",
			"\\colorbox",	"\\displaystyle"
		};
		auto result = name;
		bool first = true;
		while (look() == '{')
		{
			const auto content = group();
			const bool verbatim =
			  !outer.contains(name) || (first && name.endsWith("color")) ||
			  name == "\\colorbox";
			result += '{' + (verbatim ? content : inner(content)) + '}';
			first = false;
		}
		return first ? result + "{}" : result;
	}
	bool arrow()
	{
		static const std::pair<QString, QString> all[]{
			{ "<=>>", "xrightequilibrium" },   { "<<=>", "xleftequilibrium" },
			{ "<-->", "xtofrom" },			   { "<->", "xleftrightarrow" },
			{ "<=>", "xrightleftharpoons" },   { "->", "xrightarrow" },
			{ "<-", "xleftarrow" },			   { "→", "xrightarrow" },
			{ "←", "xleftarrow" },			   { "↔", "xleftrightarrow" },
			{ "⇌", "xrightleftharpoons" }
		};
		for (const auto& [sign, name] : all)
		{
			if (!QStringView(text).sliced(at).startsWith(sign))
				continue;
			at += sign.size();
			QString labels[2];
			for (auto& label : labels)
			{
				if (look() != '[' || closing(text, at) < 0)
					break;
				label = inner(group());
			}
			while (look().isSpace())
				++at;
			out += " \\" + name + "[{" + labels[1] + "}]{" + labels[0] + "} ";
			before = Before::Nothing;
			return true;
		}
		return false;
	}
	void step()
	{
		const auto c = look();
		if (c.isSpace())
		{
			while (look().isSpace())
				++at;
			static const QRegularExpression mark("[v^](?=\\s|$)");
			if (const auto sign = take(mark))
			{
				out += *sign == "^" ? "\\mskip4mu{\\uparrow}"
									: "\\mskip4mu{\\downarrow}";
				before = Before::Element;
				return;
			}
			static const QRegularExpression operation("[+\\-=](?=\\s)");
			if (const auto sign = take(operation))
			{
				out += "{}" + *sign + "{}";
				while (look().isSpace())
					++at;
			}
			else if (!text.sliced(at).startsWith('<') &&
					 !text.sliced(at).startsWith("->"))
				out += '~';
			before = Before::Nothing;
			return;
		}
		if (arrow())
			return;
		if (c == '\\')
		{
			out += command();
			before = Before::Element;
			return;
		}
		if (c == '$')
		{
			const auto end = text.indexOf('$', at + 1);
			out += '{' +
				   (end < 0 ? QStringLiteral("$")
							: text.sliced(at + 1, end - at - 1)) +
				   '}';
			at = end < 0 ? text.size() : end + 1;
			before = Before::Element;
			return;
		}
		if (c == '{')
		{
			out += "\\text{" + group() + '}';
			before = Before::Element;
			return;
		}
		if (c == '^' || c == '_')
		{
			if (before == Before::Element)
			{
				if (c == '^')
					raise(script());
				else
					out += "{\\vphantom{X}}_{" + script() + '}';
				return;
			}
			QString above, below;
			while (look() == '^' || look() == '_')
			{
				auto& target = look() == '^' ? above : below;
				target = script();
			}
			out += "\\prescript{" + above + "}{" + below + "}{}";
			return;
		}
		if (c.isDigit())
		{
			if (before == Before::Element)
			{
				static const QRegularExpression digits("\\d+");
				out += "{\\vphantom{X}}_{" + take(digits).value_or("") + '}';
				return;
			}
			static const QRegularExpression amount(
			  "\\d+/\\d+|\\d+(?:[.,]\\d+)?");
			const auto number = take(amount).value_or("");
			const auto parts = number.split('/');
			out += parts.size() == 2
					 ? "\\tfrac{" + parts.at(0) + "}{" + parts.at(1) + '}'
					 : QString(number).replace(',', "{,}");
			while (look().isSpace() && look(1).isLetterOrNumber())
				++at;
			if (parts.size() == 1 &&
				(look().isLetter() || look() == '(' || look() == '['))
				out += "\\,";
			return;
		}
		if (c == '+' || c == '-')
		{
			const bool raised = charge();
			++at;
			if (raised)
				raise(c);
			else if (c == '-' && before == Before::Element)
				out += "{-}";
			else
				out += c == '+' && before == Before::Element ? "{}+{}" : "{" + QString(c) + '}';
			if (!raised)
				before = Before::Nothing;
			return;
		}
		if (c == '=' || c == '#')
		{
			++at;
			out += c == '=' ? "{=}" : "{\\equiv}";
			before = Before::Nothing;
			return;
		}
		static const QRegularExpression dots("\\.{3,}|…");
		if (take(dots))
		{
			out += "\\ldots ";
			return;
		}
		if (c == '*' || c == u'·' || (c == '.' && look(1).isLetterOrNumber()))
		{
			++at;
			out += "\\,{\\cdot}\\,";
			before = Before::Nothing;
			return;
		}
		if (c == '(' || c == '[')
		{
			static const QRegularExpression mark("\\(([v^])\\)");
			if (const auto sign = take(mark))
			{
				out += sign->at(1) == '^' ? "\\mskip4mu{\\uparrow}"
										  : "\\mskip4mu{\\downarrow}";
				return;
			}
			static const QRegularExpression state("\\((?:aq|cr|s|l|g)\\)");
			if (const auto name = take(state))
			{
				out += "\\mskip2mu(" + upright(name->sliced(1).chopped(1)) + ')';
				return;
			}
			++at;
			out += c;
			before = Before::Nothing;
			return;
		}
		if (c == ')' || c == ']')
		{
			++at;
			out += c;
			before = Before::Element;
			return;
		}
		if (c.isLetter())
		{
			static const QRegularExpression amount(
			  "[a-z](?=\\s+[A-Z(\\[])|[nmx](?=[A-Z(\\[])");
			if (before == Before::Nothing)
				if (const auto name = take(amount))
				{
					while (look().isSpace())
						++at;
					out += *name + "\\,";
					return;
				}
			static const QRegularExpression letters("\\p{L}+");
			out += upright(take(letters).value_or(""));
			before = Before::Element;
			return;
		}
		++at;
		if (c == '&' || c == '%' || c == '~')
			out += c == '&' ? "&" : "\\" + QString(c);
		else
			out += c == ',' ? "{,}" : QString(c);
		before = Before::Nothing;
	}

	const QString text;
	const int level;
	qsizetype at = 0;
	QString out;
	Before before = Before::Nothing;
};

QString unit(const QString& text)
{
	QString out;
	static const QRegularExpression part(
	  "(\\\\[A-Za-z]+|\\\\.)|([\\p{L}µ]+)|\\^\\{([^{}]*)\\}|\\^?([+\\-]?\\d+)|"
	  "\\s*([*·./])\\s*|(\\s+)|(.)");
	auto all = part.globalMatch(text);
	while (all.hasNext())
	{
		const auto match = all.next();
		if (match.hasCaptured(1))
			out += match.captured(1) + "{}";
		else if (match.hasCaptured(2))
			out += "\\mathrm{" + match.captured(2) + '}';
		else if (match.hasCaptured(3))
			out += "^{" + match.captured(3) + '}';
		else if (match.hasCaptured(4))
			out += "^{" + match.captured(4) + '}';
		else if (match.hasCaptured(5))
			out += match.captured(5) == "/" ? "/" : "{\\cdot}";
		else if (match.hasCaptured(6))
			out += "\\mkern3mu ";
		else
			out += match.captured(7) == u"°" ? QStringLiteral("\\degree ")
											 : match.captured(7);
	}
	return out;
}
} // namespace

namespace chemistry
{
QString equation(const QString& text)
{
	return Writer(text, 0).result();
}
QString units(const QString& text)
{
	static const QRegularExpression amount(
	  "^\\s*([+\\-]?\\d+(?:[.,]\\d+)?(?:\\(\\d+\\))?)"
	  "(?:\\s*(?:\\+-|\\\\pm)\\s*(\\d+(?:[.,]\\d+)?))?"
	  "(?:[eE]([+\\-]?\\d+)|\\s*(?:x|\\*|\\\\times)\\s*10\\^\\{?([+\\-]?\\d+)\\}?)"
	  "?\\s*");
	QString out;
	auto rest = text.trimmed();
	if (const auto match = amount.match(rest); match.hasMatch())
	{
		out = match.captured(1).replace(',', "{,}");
		if (match.hasCaptured(2))
			out += "\\pm " + match.captured(2).replace(',', "{,}");
		if (match.hasCaptured(3))
			out += "\\cdot 10^{" + match.captured(3) + '}';
		else if (match.hasCaptured(4))
			out += "\\times 10^{" + match.captured(4) + '}';
		rest = rest.sliced(match.capturedLength());
		if (!rest.isEmpty() && !rest.startsWith('/'))
			out += "\\,";
	}
	const auto sides = rest.split("//");
	return sides.size() == 2
			 ? out + "\\frac{" + unit(sides.at(0)) + "}{" + unit(sides.at(1)) + '}'
			 : out + unit(rest);
}
} // namespace chemistry
