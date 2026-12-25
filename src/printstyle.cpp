// Prepares style sheets and finished documents for QTextDocument.
#include "exporting.h"
#include "themes.h"
#include <QAbstractTextDocumentLayout>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QTextBlock>
#include <algorithm>
#include <cmath>

namespace
{
using Declarations = QList<std::pair<QString, QString>>;
struct Rule
{
	QStringList selectors;
	Declarations declarations;
};

Declarations declarations(const QString& text)
{
	Declarations result;
	for (const auto& part : text.split(';', Qt::SkipEmptyParts))
	{
		const auto colon = part.indexOf(':');
		if (colon <= 0)
			continue;
		const auto name = part.first(colon).trimmed().toLower();
		const auto value = part.sliced(colon + 1).trimmed();
		if (!name.startsWith("--") && !value.isEmpty() &&
			!value.contains("var(") && !value.contains("calc("))
			result.append({ name, value });
	}
	return result;
}
void collect(const QString& css, QList<Rule>& result, int depth = 0)
{
	qsizetype at = 0;
	while (at < css.size())
	{
		const auto open = css.indexOf('{', at);
		if (open < 0)
			return;
		auto selector = css.sliced(at, open - at);
		// Statements such as @import have no block.
		selector = selector.sliced(selector.lastIndexOf(';') + 1).trimmed();
		auto close = open + 1;
		for (int level = 1; close < css.size(); ++close)
		{
			if (css.at(close) == '{')
				++level;
			else if (css.at(close) == '}' && !--level)
				break;
		}
		const auto body = css.sliced(open + 1, close - open - 1);
		at = close + 1;
		if (selector.startsWith('@'))
		{
			if (depth < 4 && selector.startsWith("@media") &&
				!selector.contains("not") &&
				(selector.contains("print") || selector.contains("all")))
				collect(body, result, depth + 1);
			continue;
		}
		Rule rule;
		for (const auto& entry : selector.split(','))
			// The parser gives up on some of the newer selectors.
			if (const auto name = entry.trimmed();
				!name.isEmpty() && (!name.contains(':') || name == ":root"))
				rule.selectors.append(name);
		rule.declarations = declarations(body);
		if (!rule.selectors.isEmpty() && !rule.declarations.isEmpty())
			result.append(std::move(rule));
	}
}
bool page(const QString& selector)
{
	static const QStringList names{
		"html", "body", ":root", ".markdown-body", "body.markdown-body"
	};
	return names.contains(selector);
}
// Splits the short form, whose line height the parser does not know.
void expandFont(Declarations& all)
{
	static const QRegularExpression parts(
	  R"(([\d.]+(?:px|pt|em|rem|%))\s*(?:/\s*([\d.]+(?:px|pt|em|%)?))?\s+(.+)$)");
	Declarations result;
	for (const auto& [name, value] : std::as_const(all))
	{
		const auto match = parts.match(value);
		if (name != "font" || !match.hasMatch())
		{
			result.append({ name, value });
			continue;
		}
		result.append({ "font-size", match.captured(1) });
		if (match.hasCaptured(2))
			result.append({ "line-height", match.captured(2) });
		result.append({ "font-family", match.captured(3) });
	}
	all = std::move(result);
}
// A length in pixels, or nothing for a word such as "larger".
std::optional<double> pixels(const QString& value, double unit)
{
	static const QRegularExpression length(R"(^([\d.]+)(px|pt|em|rem|%)?\b)");
	static const QRegularExpression percent(R"(^([\d.]+)%)");
	if (const auto match = percent.match(value); match.hasMatch())
		return match.captured(1).toDouble() / 100 * unit;
	const auto match = length.match(value);
	if (!match.hasMatch())
		return std::nullopt;
	const double number = match.captured(1).toDouble();
	const auto kind = match.captured(2);
	return kind == "px"	  ? number
		   : kind == "pt" ? number * 96 / 72
						  : number * unit;
}
QStringList families(const QString& value)
{
	QStringList result;
	for (auto name : value.split(','))
	{
		name = name.remove('\'').remove('"').trimmed();
		if (!name.isEmpty())
			result.append(name);
	}
	return result;
}
} // namespace

QString printCss(const QString& css)
{
	static const QRegularExpression comment(
	  R"(/\*.*?\*/)", QRegularExpression::DotMatchesEverythingOption);
	QList<Rule> rules;
	collect(QString(css).remove(comment), rules);
	// Of several rules for the page itself QTextDocument uses the first one,
	// so they become a single rule
	// where the last value of each property counts.
	Declarations whole;
	for (auto& rule : rules)
	{
		if (std::any_of(rule.selectors.cbegin(), rule.selectors.cend(), page))
		{
			auto part = rule.declarations;
			expandFont(part);
			for (const auto& entry : std::as_const(part))
			{
				whole.removeIf([&](const auto& old)
							   { return old.first == entry.first; });
				whole.append(entry);
			}
			rule.selectors.removeIf(page);
		}
	}
	double size = 16;
	QStringList faces{ "Helvetica Neue" };
	std::optional<QString> spacing;
	for (const auto& [name, value] : std::as_const(whole))
	{
		if (name == "font-size")
			size = pixels(value, 16).value_or(size);
		else if (name == "font-family")
			faces = families(value);
		else if (name == "line-height")
			spacing = value;
	}
	QFont face;
	face.setFamilies(faces);
	face.setPixelSize(100);
	// CSS measures lines in font sizes, QTextDocument in natural line heights.
	const double natural = QFontMetricsF(face).height() / 100;
	const auto proportion = [&](const QString& value, double unit)
	{
		const auto height = pixels(value, unit);
		return height ? qRound(100 * *height / unit / natural) : 0;
	};
	const auto written = [&](const Declarations& all)
	{
		double unit = size;
		for (const auto& [name, value] : all)
			if (name == "font-size")
				unit = pixels(value, size).value_or(unit);
		QString text;
		for (const auto& [name, value] : all)
		{
			QString result = value;
			if (name == "font-size")
			{
				const auto exact = pixels(value, size);
				if (!exact)
					continue;
				result = QString::number(qMax(1, qRound(*exact))) + "px";
			}
			else if (name == "text-indent")
			{
				const auto indent = pixels(value, unit);
				if (!indent)
					continue;
				result = QString::number(qRound(*indent)) + "px";
			}
			else if (name == "line-height")
			{
				const int percent = proportion(value, unit);
				if (percent <= 0)
					continue;
				result = QString::number(qBound(50, percent, 500)) + '%';
			}
			text += name + ':' + result + ';';
		}
		return text;
	};
	whole.removeIf([](const auto& entry)
				   { return entry.first == "font-size"; });
	// The generic name "monospace" does not lead to a font everywhere.
	const auto code = QFontInfo(themes().first().font(16, true)).family();
	QString result = "body{" + written(whole) +
					 "font-size:" + QString::number(qRound(size)) +
					 "px}pre,code,kbd,samp,tt{font-family:'" + code + "'}";
	for (const auto& rule : std::as_const(rules))
		if (!rule.selectors.isEmpty())
			result +=
			  rule.selectors.join(',') + '{' + written(rule.declarations) + '}';
	// The background of code covers only the text lines.
	if (spacing)
		result += "pre{line-height:100%}";
	return result;
}
void finishPrint(QTextDocument& doc)
{
	QTextCursor change(&doc);
	change.beginEditBlock();
	for (auto block = doc.begin(); block.isValid(); block = block.next())
	{
		if (!block.blockFormat().headingLevel())
			continue;
		// Headings take their size from their level and ignore the style.
		const auto sized = [](QTextCharFormat format)
		{
			if (format.hasProperty(QTextFormat::FontPixelSize))
				format.clearProperty(QTextFormat::FontSizeAdjustment);
			return format;
		};
		QList<std::pair<int, int>> places;
		for (auto it = block.begin(); !it.atEnd(); ++it)
			places.append({ it.fragment().position(), it.fragment().length() });
		for (const auto& [start, length] : std::as_const(places))
		{
			change.setPosition(start);
			change.setPosition(start + length, QTextCursor::KeepAnchor);
			change.setCharFormat(sized(change.charFormat()));
		}
		change.setPosition(block.position());
		change.setBlockCharFormat(sized(change.blockCharFormat()));
	}
	change.endEditBlock();
	// Changing only the headings can leave the rest of the layout behind.
	doc.markContentsDirty(0, doc.characterCount());
	const double height = doc.pageSize().height();
	// Each new break lays out the rest again, which takes too long in a book.
	constexpr int maxPages = 80;
	if (!doc.pageSize().isValid() || height <= 0 || doc.pageCount() > maxPages)
		return;
	// Keep a heading on the page of the text that follows it.
	const auto layout = doc.documentLayout();
	const auto pageAt = [height](double y) { return std::floor(y / height); };
	QTextBlock first;
	for (auto block = doc.begin(); block.isValid(); block = block.next())
	{
		if (!block.blockFormat().headingLevel() ||
			QTextCursor(block).currentTable())
		{
			first = {};
			continue;
		}
		if (!first.isValid())
			first = block;
		const auto next = block.next();
		if (!next.isValid() || next.blockFormat().headingLevel())
			continue;
		const auto top = layout->blockBoundingRect(first);
		const auto text = layout->blockBoundingRect(next);
		if (!next.layout()->lineCount())
			continue;
		const double end =
		  text.top() + next.layout()->lineAt(0).rect().bottom() - 1;
		// Where the heading starts a page already, nothing can be gained.
		const double start = pageAt(top.top()) * height;
		if (pageAt(end) > pageAt(top.top()) && top.top() - start > height / 8)
		{
			auto format = first.blockFormat();
			format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
			QTextCursor(first).setBlockFormat(format);
			doc.markContentsDirty(first.position(),
								  doc.characterCount() - first.position());
		}
	}
}
