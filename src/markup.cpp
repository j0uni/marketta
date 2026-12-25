// Turns Markdown into HTML for export, printing and the clipboard. md4c does
// the parsing. This file never sees the editor's document, only a copy of it.
extern "C"
{
#include "../third_party/md4c/entity.h"
#include "../third_party/md4c/md4c.h"
}
#include "code.h"
#include "diagramsource.h"
#include "preferences.h"
#include "structure.h"
#include "exporting.h"
#include <QSet>
#include <QUrl>
#include <algorithm>
#include <climits>
#include <utility>

namespace
{
using namespace Qt::StringLiterals;

// A noncharacter that never occurs in readable text frames a placeholder for a
// block that Markdown itself does not define.
constexpr QChar mark(0xfdd0);
// Browsers and QTextDocument handle nesting recursively.
constexpr int maxDepth = 100;

struct Prepared
{
	QByteArray text;
	QStringList formulas, footnotes, references;
	bool openFence = false;
};

// md4c ends a footnote at the first blank line. Returns the line after a
// footnote with indented blocks and puts its text into content, or returns
// first when the footnote is a single paragraph.
qsizetype longFootnote(const QList<QStringView>& lines,
					   qsizetype first,
					   qsizetype textStart,
					   QString& content)
{
	static const QRegularExpression block(
	  R"(^(?:[-+*]|\d{1,9}[.)]|`{3}|~{3}|>)\s*)");
	const auto indented = [](QStringView line)
	{ return line.startsWith(u"  ") || line.startsWith('\t'); };
	auto next = first + 1;
	bool nested = false;
	content = lines.at(first).sliced(textStart).toString() + '\n';
	for (auto i = next; i < lines.size(); ++i)
	{
		const auto line = lines.at(i);
		if (line.trimmed().isEmpty())
			continue;
		const bool gap = lines.at(i - 1).trimmed().isEmpty();
		if (!indented(line) && (gap || nested || line.startsWith(u"[^")))
			break;
		nested =
		  nested || (indented(line) &&
					 (gap || block.matchView(line.trimmed()).hasMatch()));
		for (; next <= i; ++next)
		{
			auto part = lines.at(next);
			if (part.startsWith('\t'))
				part = part.sliced(1);
			else
				for (int k = 0; k < 4 && part.startsWith(' '); ++k)
					part = part.sliced(1);
			content += part;
			content += '\n';
		}
	}
	return nested ? next : first;
}

// Turns quotes between >>> lines into quotes with a mark on every line.
QString withQuotes(const QString& source)
{
	const auto places = md::quoteFences(source);
	if (places.isEmpty())
		return source;
	const auto lines = QStringView(source).split('\n');
	QString text;
	text.reserve(source.size() + source.size() / 16);
	qsizetype next = 0;
	for (qsizetype i = 0; i < lines.size(); ++i)
	{
		if (next < places.size() && i == places.at(next))
		{
			const int last = places.at(next + 1);
			next += 2;
			text += '\n';
			for (++i; i < last; ++i)
				text += "> "_L1 + lines.at(i) + '\n';
			if (i + 1 < lines.size())
				text += '\n';
			continue;
		}
		text += lines.at(i);
		if (i + 1 < lines.size())
			text += '\n';
	}
	return text;
}

// Removes the front matter and isolates [TOC] and formulas on their own lines. The editor treats
// these line by line, so the export must not depend on blank lines around them.
Prepared prepare(const QString& original)
{
	Prepared result;
	const auto source = withQuotes(original);
	const auto& wanted = preferences();
	const auto lines = QStringView(source).split('\n');
	QString text;
	text.reserve(source.size() + 64);
	static const QRegularExpression fence(
	  R"(^[ \t>]*(`{3,}(?=[^`]*$)|~{3,})(.*)$)");
	static const QRegularExpression footnote(R"(^ {0,3}\[\^[^\]\s]+\]:[ \t]*)");
	static const QRegularExpression reference(
	  R"(^ {0,3}\[[^\]^][^\]]*\]:[ \t]*\S)");
	int state = 0;
	bool isolated = false;
	// Before these lines, no mark ends a formula of each kind.
	qsizetype unclosed[2]{};
	const auto separate = [&](QStringView line, const QString& token)
	{
		const auto content = std::find_if(
		  line.begin(), line.end(), [](QChar c) { return !c.isSpace(); });
		const auto indent = line.first(content - line.begin());
		if (!text.isEmpty() && !text.endsWith("\n\n"_L1))
			text += '\n';
		text += indent;
		text += token;
		text += "\n\n"_L1;
		isolated = true;
	};
	for (qsizetype i = md::frontMatter(source); i < lines.size(); ++i)
	{
		const auto line = lines.at(i);
		const auto trimmed = line.trimmed();
		if (state)
		{
			const auto end = fence.matchView(line);
			if (end.hasMatch() || state > md::htmlState)
				state = md::nextState(state, line, end);
		}
		else if (const int begins = md::nextState(0, line, {});
				 (begins == 2 || begins == 3) && i >= unclosed[begins - 2])
		{
			auto close = i + 1;
			int inside = begins;
			while (close < lines.size() &&
				   (inside = md::nextState(inside, lines.at(close), {})))
				++close;
			const auto end =
			  close < lines.size() ? lines.at(close).trimmed() : QStringView{};
			if (!end.isEmpty())
			{
				QStringList formula{ trimmed.sliced(begins).toString() };
				for (auto k = i + 1; k < close; ++k)
					formula.append(lines.at(k).toString());
				formula.append(end.chopped(begins).toString());
				separate(line,
						 mark + "M"_L1 +
						   QString::number(result.formulas.size()) + mark);
				result.formulas.append(formula.join('\n').trimmed());
				i = close;
				continue;
			}
			unclosed[begins - 2] = close;
		}
		else if (begins > md::htmlState)
			state = begins;
		else if (trimmed == u"$$" && wanted.mathDollars)
		{
			auto close = i + 1;
			while (close < lines.size() && lines.at(close).trimmed() != u"$$")
				++close;
			QStringList formula;
			for (auto k = i + 1; k < close; ++k)
				formula.append(lines.at(k).toString());
			separate(line,
					 mark + "M"_L1 + QString::number(result.formulas.size()) +
					   mark);
			result.formulas.append(formula.join('\n'));
			i = close;
			continue;
		}
		else if (trimmed.size() == 5 && md::isContents(line.toString()))
		{
			separate(line, mark + "T"_L1 + mark);
			continue;
		}
		else if (const auto note = wanted.footnotes
									  ? footnote.matchView(line)
									  : QRegularExpressionMatch{};
				 note.hasMatch())
		{
			QString content;
			const auto next =
			  longFootnote(lines, i, note.capturedEnd(), content);
			if (next > i)
			{
				separate(line,
						 note.captured() + mark + "F"_L1 +
						   QString::number(result.footnotes.size()) + mark);
				result.footnotes.append(content);
				i = next - 1;
				continue;
			}
		}
		else if (reference.matchView(line).hasMatch())
			result.references.append(line.toString());
		else if (const auto start = fence.matchView(line); start.hasMatch())
			state = md::nextState(0, line, start);
		else if (trimmed.startsWith('|') && i + 1 < lines.size() && i > 0 &&
				 !lines.at(i - 1).trimmed().isEmpty() &&
				 !lines.at(i - 1).trimmed().startsWith('|') &&
				 lines.at(i + 1).trimmed().startsWith('|') &&
				 md::divider.matchView(lines.at(i + 1)).hasMatch())
			text += '\n';
		if (isolated && trimmed.isEmpty())
			continue;
		isolated = false;
		text += line;
		if (i + 1 < lines.size())
			text += '\n';
	}
	result.text = text.toUtf8();
	result.openFence = state && state <= md::htmlState;
	return result;
}

QString decodeEntity(QByteArrayView entity)
{
	const auto body = entity.sliced(1, entity.size() - 2);
	if (body.startsWith('#'))
	{
		const bool hex =
		  body.size() > 1 && (body.at(1) == 'x' || body.at(1) == 'X');
		bool valid = false;
		auto code = body.sliced(hex ? 2 : 1).toUInt(&valid, hex ? 16 : 10);
		if (!valid || code == 0 || code > 0x10ffff ||
			(code >= 0xd800 && code < 0xe000))
			code = 0xfffd;
		return QString::fromUcs4(reinterpret_cast<const char32_t*>(&code), 1);
	}
	const auto found = entity_lookup(entity.data(), size_t(entity.size()));
	if (!found)
		return QString::fromUtf8(entity);
	const char32_t codes[2]{ found->codepoints[0], found->codepoints[1] };
	return QString::fromUcs4(codes, codes[1] ? 2 : 1);
}
QString decode(const MD_ATTRIBUTE& value)
{
	QString result;
	for (int i = 0; value.size && value.substr_offsets[i] < value.size; ++i)
	{
		const auto start = value.substr_offsets[i];
		const QByteArrayView part(
		  value.text + start, qsizetype(value.substr_offsets[i + 1] - start));
		if (value.substr_types[i] == MD_TEXT_ENTITY)
			result += decodeEntity(part);
		else if (value.substr_types[i] == MD_TEXT_NULLCHAR)
			result += QChar::ReplacementCharacter;
		else
			result += QString::fromUtf8(part);
	}
	return result;
}

const QSet<QString>& safeTags()
{
	static const QSet<QString> tags{
		"a",	  "abbr", "b",		 "big",	 "blockquote", "br",	"center",
		"cite",	  "code", "dd",		 "del",	 "details",	   "dfn",	"div",
		"dl",	  "dt",	  "em",		 "h1",	 "h2",		   "h3",	"h4",
		"h5",	  "h6",	  "hr",		 "i",	 "img",		   "ins",	"kbd",
		"li",	  "mark", "ol",		 "p",	 "pre",		   "q",		"rp",
		"rt",	  "ruby", "s",		 "samp", "small",	   "span",	"strike",
		"strong", "sub",  "summary", "sup",	 "table",	   "tbody", "td",
		"tfoot",  "th",	  "thead",	 "tr",	 "tt",		   "u",		"ul",
		"var",	  "wbr"
	};
	return tags;
}
const QRegularExpression& tagPattern()
{
	static const QRegularExpression tag(
	  R"re(<(/?)([A-Za-z][A-Za-z0-9-]*+)((?:\s++[A-Za-z_:][\w:.-]*+(?:\s*+=\s*+(?:"[^"]*+"|'[^']*+'|[^\s"'=<>`]++))?+)*+)\s*+/?>)re");
	return tag;
}
// The colors in a style attribute. Nothing else in it is kept.
QString safeStyle(const QString& style)
{
	QString result;
	for (const auto& property : { u"color"_s, u"background-color"_s })
	{
		const auto color = md::styleColor(style, property);
		if (!color.isValid())
			continue;
		result += (result.isEmpty() ? ""_L1 : ";"_L1) + property + ':';
		if (color.alpha() == 255)
			result += color.name();
		else
			result += "rgba("_L1 + QString::number(color.red()) + ',' +
					  QString::number(color.green()) + ',' +
					  QString::number(color.blue()) + ',' +
					  QString::number(color.alphaF(), 'g', 3) + ')';
	}
	return result;
}
bool voidTag(const QString& name)
{
	return name == "br"_L1 || name == "hr"_L1 || name == "img"_L1 ||
		   name == "wbr"_L1;
}

class Renderer
{
  public:
	Renderer(const md::HtmlOptions& hooks,
			 const md::DiagramHtml& chart,
			 md::Layout target,
			 const Theme* colors = nullptr)
	  : options(hooks)
	  , diagram(chart)
	  , layout(target)
	  , theme(colors)
	{
	}
	QString render(const QString& source)
	{
		const auto input = prepare(source);
		formulas = input.formulas;
		footnotes = input.footnotes;
		references = input.references;
		if (input.openFence)
			openFence = input.text.constData() + input.text.trimmed().size();
		MD_PARSER parser{};
		// The editor reads the same preferences.
		const auto& wanted = preferences();
		parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH |
					   MD_FLAG_TASKLISTS | MD_FLAG_PERMISSIVEAUTOLINKS;
		for (const auto& [on, bits] :
			 { std::pair{ wanted.mathDollars, MD_FLAG_LATEXMATHSPANS },
			   { wanted.mathGfm, MD_FLAG_GFMMATH },
			   { wanted.mathSingleBackslash, MD_FLAG_BACKSLASHMATH },
			   { wanted.mathDoubleBackslash, MD_FLAG_DOUBLEBACKSLASHMATH },
			   { wanted.superSubScript,
				 MD_FLAG_SUPERSCRIPTS | MD_FLAG_SUBSCRIPTS },
			   { wanted.alerts, MD_FLAG_ADMONITIONS },
			   { wanted.footnotes, MD_FLAG_FOOTNOTES },
			   { wanted.highlight, MD_FLAG_HIGHLIGHT },
			   { wanted.cjkEmphasis, MD_FLAG_CJKEMPHASIS },
			   { wanted.inlineDiff, MD_FLAG_INLINEDIFF },
			   { wanted.fancyLists, MD_FLAG_FANCYLISTS },
			   { !wanted.renderHtml, MD_FLAG_NOHTML } })
			if (on)
				parser.flags |= unsigned(bits);
		parser.enter_block = [](MD_BLOCKTYPE type, void* detail, void* self)
		{
			static_cast<Renderer*>(self)->enterBlock(type, detail);
			return 0;
		};
		parser.leave_block = [](MD_BLOCKTYPE type, void* detail, void* self)
		{
			static_cast<Renderer*>(self)->leaveBlock(type, detail);
			return 0;
		};
		parser.enter_span = [](MD_SPANTYPE type, void* detail, void* self)
		{
			static_cast<Renderer*>(self)->enterSpan(type, detail);
			return 0;
		};
		parser.leave_span = [](MD_SPANTYPE type, void* detail, void* self)
		{
			static_cast<Renderer*>(self)->leaveSpan(type, detail);
			return 0;
		};
		parser.text =
		  [](MD_TEXTTYPE type, const char* text, MD_SIZE size, void* self)
		{
			static_cast<Renderer*>(self)->text(
			  type, QByteArrayView(text, qsizetype(size)));
			return 0;
		};
		if (options.frontMatter && !inner)
			metadata(source);
		preface = body.size();
		if (md_parse(input.text.constData(),
					 MD_SIZE(input.text.size()),
					 &parser,
					 this) != 0)
			return "<pre>"_L1 + source.toHtmlEscaped() + "</pre>"_L1;
		flushHtml();
		closeTags(-1);
		if (!inner && (options.headingNumbers || options.contents))
			numberHeadings();
		return withContents();
	}

  private:
	struct OpenTag
	{
		QString name;
		int depth;
	};
	struct Entry
	{
		int depth;
		QString text, anchor;
		// Where the element begins, its text begins and the element ends.
		qsizetype start = 0, inside = 0, end = 0;
	};

	static bool limited(MD_BLOCKTYPE type)
	{
		return type == MD_BLOCK_QUOTE || type == MD_BLOCK_UL ||
			   type == MD_BLOCK_OL || type == MD_BLOCK_LI ||
			   type == MD_BLOCK_ADMONITION;
	}
	void closeTags(int above)
	{
		while (!tags.isEmpty() && tags.last().depth > above)
			body += "</"_L1 + tags.takeLast().name + '>';
	}
	void enterBlock(MD_BLOCKTYPE type, void* detail)
	{
		flushHtml();
		inHtml = type == MD_BLOCK_HTML;
		if (inHtml)
			return;
		++depth;
		if (limited(type) && ++nesting > maxDepth)
			return;
		switch (type)
		{
			case MD_BLOCK_QUOTE:
				body += "<blockquote>\n"_L1;
				break;
			case MD_BLOCK_ADMONITION:
			{
				const auto kind = decode(
				  static_cast<MD_BLOCK_ADMONITION_DETAIL*>(detail)->type);
				const auto alert = md::alert(kind);
				body +=
				  "<blockquote class=\"alert "_L1 + kind.toHtmlEscaped() +
				  "\"><p style=\"color:"_L1 +
				  (alert ? alert->color.name() : u"inherit"_s) +
				  "\"><strong>"_L1 +
				  (alert ? QString(alert->title.text) : kind.toHtmlEscaped()) +
				  "</strong></p>\n"_L1;
				break;
			}
			case MD_BLOCK_UL:
				body += "<ul>\n"_L1;
				break;
			case MD_BLOCK_OL:
			{
				const auto& ordered = *static_cast<MD_BLOCK_OL_DETAIL*>(detail);
				static const QList<QLatin1Char> types{ '1'_L1, 'a'_L1, 'A'_L1,
													   'i'_L1, 'I'_L1, '1'_L1 };
				body += "<ol"_L1;
				if (ordered.start != 1)
					body +=
					  " start=\""_L1 + QString::number(ordered.start) + '"';
				if (const auto letter = types.value(ordered.style, '1'_L1);
					letter != '1'_L1)
					body += " type=\""_L1 + letter + '"';
				body += ">\n"_L1;
				break;
			}
			case MD_BLOCK_LI:
			{
				const auto item = static_cast<MD_BLOCK_LI_DETAIL*>(detail);
				if (!item->is_task)
					body += "<li>"_L1;
				else
					body +=
					  "<li class=\"task\" style=\"list-style-type:none\">"_L1 +
					  (item->task_mark == ' ' ? u"☐ "_s : u"☑ "_s);
				break;
			}
			case MD_BLOCK_HR:
				body += "<hr>\n"_L1;
				break;
			case MD_BLOCK_H:
				blockStart = body.size();
				heading.clear();
				inHeading = true;
				break;
			case MD_BLOCK_CODE:
				inCode = true;
				content.clear();
				break;
			case MD_BLOCK_P:
				placeholder = false;
				if (body.endsWith(u"☐ ") || body.endsWith(u"☑ "))
				{
					const auto box = body.last(2);
					body.chop(2);
					body += "<p>"_L1 + box;
				}
				else
				{
					blockStart = body.size();
					body += "<p>"_L1;
				}
				break;
			case MD_BLOCK_TABLE:
				body += "<table>"_L1;
				break;
			case MD_BLOCK_THEAD:
				body += "<thead>"_L1;
				break;
			case MD_BLOCK_TBODY:
				body += "<tbody>"_L1;
				break;
			case MD_BLOCK_TR:
				body += "<tr>"_L1;
				break;
			case MD_BLOCK_TH:
			case MD_BLOCK_TD:
			{
				body += type == MD_BLOCK_TH ? "<th"_L1 : "<td"_L1;
				const auto align =
				  static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align;
				if (align != MD_ALIGN_DEFAULT)
					body += " align=\""_L1 +
							(align == MD_ALIGN_LEFT	   ? u"left"_s
							 : align == MD_ALIGN_RIGHT ? u"right"_s
													   : u"center"_s) +
							'"';
				body += '>';
				break;
			}
			case MD_BLOCK_FOOTNOTE_DEF_SECTION:
				body += "<hr>\n<ol class=\"footnotes\">\n"_L1;
				break;
			case MD_BLOCK_FOOTNOTE_DEF:
				body +=
				  "<li id=\"fn-"_L1 +
				  QString::number(
					static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL*>(detail)->id) +
				  "\">"_L1;
				break;
			default:
				break;
		}
	}
	void leaveBlock(MD_BLOCKTYPE type, void* detail)
	{
		flushHtml();
		inHtml = false;
		if (type == MD_BLOCK_HTML)
			return;
		--depth;
		closeTags(depth);
		if (limited(type) && nesting-- > maxDepth)
			return;
		switch (type)
		{
			case MD_BLOCK_QUOTE:
			case MD_BLOCK_ADMONITION:
				body += "</blockquote>\n"_L1;
				break;
			case MD_BLOCK_UL:
				body += "</ul>\n"_L1;
				break;
			case MD_BLOCK_OL:
				body += "</ol>\n"_L1;
				break;
			case MD_BLOCK_LI:
				body += "</li>\n"_L1;
				break;
			case MD_BLOCK_H:
				leaveHeading(
				  int(static_cast<MD_BLOCK_H_DETAIL*>(detail)->level));
				break;
			case MD_BLOCK_CODE:
				leaveCode(
				  decode(static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->lang));
				break;
			case MD_BLOCK_P:
				if (!placeholder)
					body += "</p>\n"_L1;
				placeholder = false;
				break;
			case MD_BLOCK_TABLE:
				body += "</table>\n"_L1;
				break;
			case MD_BLOCK_THEAD:
				body += "</thead>"_L1;
				break;
			case MD_BLOCK_TBODY:
				body += "</tbody>"_L1;
				break;
			case MD_BLOCK_TR:
				body += "</tr>\n"_L1;
				break;
			case MD_BLOCK_TH:
				body += "</th>"_L1;
				break;
			case MD_BLOCK_TD:
				body += "</td>"_L1;
				break;
			case MD_BLOCK_FOOTNOTE_DEF_SECTION:
				body += "</ol>\n"_L1;
				break;
			case MD_BLOCK_FOOTNOTE_DEF:
				leaveFootnote(
				  *static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL*>(detail));
				break;
			default:
				break;
		}
	}
	void leaveHeading(int level)
	{
		inHeading = false;
		const auto anchor = anchors.next(heading);
		const auto tag = QString::number(level);
		const auto opening = "<h"_L1 + tag + " id=\""_L1 + anchor + "\">"_L1;
		body.insert(blockStart, opening);
		body += "</h"_L1 + tag + ">\n"_L1;
		headings.append({ level,
						  heading.trimmed(),
						  anchor,
						  blockStart,
						  blockStart + opening.size(),
						  body.size() });
	}
	void metadata(const QString& source)
	{
		auto lines = source.split('\n').first(md::frontMatter(source));
		if (lines.isEmpty())
			return;
		const auto kind = lines.first().trimmed();
		if (kind != "{"_L1)
			lines = lines.sliced(1, lines.size() - 2);
		content = lines.join('\n') + '\n';
		leaveCode(kind == "+++"_L1	 ? u"toml"_s
				  : kind == "---"_L1 ? u"yaml"_s
									 : u"json"_s);
	}
	// The only first-level heading is the title of the document when it comes
	// before the others. It has no number and is not in the contents.
	bool titled() const
	{
		return headings.size() > 1 && headings.first().depth == 1 &&
			   std::count_if(headings.cbegin(),
							 headings.cend(),
							 [](const Entry& entry)
							 { return entry.depth == 1; }) == 1;
	}
	void numberHeadings()
	{
		const bool title = titled();
		QList<std::pair<qsizetype, QString>> added;
		if (options.contents && !contentsCount && !headings.isEmpty())
		{
			const bool below = title && headings.first().start == preface;
			added.append({ below ? headings.first().end : preface,
						   QString(mark) + "T\n"_L1 });
			++contentsCount;
		}
		if (options.headingNumbers)
		{
			// Depths and counts of the headings around the current one. Levels
			// that a note skips get no number.
			QList<std::pair<int, int>> path;
			for (qsizetype i = title ? 1 : 0; i < headings.size(); ++i)
			{
				auto& entry = headings[i];
				int count = 0;
				while (!path.isEmpty() && path.last().first >= entry.depth)
					count = path.takeLast().second;
				path.append({ entry.depth, count + 1 });
				QStringList parts;
				for (const auto& [level, number] : std::as_const(path))
					parts.append(QString::number(number));
				const auto text = parts.join('.') + ' ';
				added.append({ entry.inside, text });
				entry.text.prepend(text);
			}
		}
		QString result;
		qsizetype at = 0;
		for (const auto& [place, text] : std::as_const(added))
		{
			result += QStringView(body).sliced(at, place - at);
			result += text;
			at = place;
		}
		body = result + QStringView(body).sliced(at);
	}
	QString contentsList() const
	{
		QString result;
		int least = 6;
		QList<Entry> shown;
		for (qsizetype i = titled() ? 1 : 0; i < headings.size(); ++i)
			if (headings.at(i).depth <= options.contentsDepth)
			{
				shown.append(headings.at(i));
				least = qMin(least, shown.last().depth);
			}
		if (shown.isEmpty())
			return result;
		result = "<div class=\"toc\">"_L1;
		if (!options.contentsTitle.trimmed().isEmpty())
			result += "<p class=\"toc-title\"><strong>"_L1 +
					  options.contentsTitle.trimmed().toHtmlEscaped() +
					  "</strong></p>\n"_L1;
		result += "<p>"_L1;
		for (qsizetype i = 0; i < shown.size(); ++i)
			result += (i ? "<br>\n"_L1 : ""_L1) +
					  QString(4 * (shown.at(i).depth - least), QChar(0xa0)) +
					  "<a href=\"#"_L1 + shown.at(i).anchor + "\">"_L1 +
					  md::withEmoji(shown.at(i).text).toHtmlEscaped() +
					  "</a>"_L1;
		return result + "</p></div>\n"_L1;
	}
	void leaveCode(const QString& language)
	{
		inCode = false;
		const bool finished = !openFence || lastText < openFence;
		if (diagram && finished &&
			!md::diagramKind(language).isEmpty() && remainingDiagrams > 0 &&
			!content.trimmed().isEmpty())
		{
			--remainingDiagrams;
			const auto drawn = md::diagramSource(
			  language, content.endsWith('\n') ? content.chopped(1) : content);
			const auto picture =
			  drawn.error.isEmpty() ? diagram(drawn.source) : QString{};
			if (!picture.isEmpty())
			{
				body += picture;
				return;
			}
		}
		if (options.math && language == "math"_L1 && preferences().mathGfm)
		{
			body += formula(content, true);
			return;
		}
		// QTextDocument shows the last line break as an empty line.
		if (layout == md::Layout::Print && content.endsWith('\n'))
			content.chop(1);
		body += "<pre><code"_L1;
		if (!language.isEmpty())
			body += " class=\"language-"_L1 + language.toHtmlEscaped() + '"';
		body += '>';
		colored(language);
		body += "</code></pre>\n"_L1;
	}
	void colored(const QString& language)
	{
		constexpr qsizetype limit = 1024 * 1024;
		if (!theme || content.size() > limit)
		{
			body += content.toHtmlEscaped();
			return;
		}
		const int kind = code::language(language);
		int state = 0;
		qsizetype start = 0;
		while (start < content.size())
		{
			auto end = content.indexOf('\n', start);
			const bool last = end < 0;
			if (last)
				end = content.size();
			const auto line = content.sliced(start, end - start);
			int at = 0;
			for (const auto& part : code::spans(kind, line, state))
			{
				body += line.sliced(at, part.start - at).toHtmlEscaped() +
						"<span style=\"color:"_L1 +
						code::color(part.kind, *theme).name() + "\">"_L1 +
						line.sliced(part.start, part.length).toHtmlEscaped() +
						"</span>"_L1;
				at = part.start + part.length;
			}
			body += line.sliced(at).toHtmlEscaped();
			if (!last)
				body += '\n';
			start = end + 1;
		}
	}
	void leaveFootnote(const MD_BLOCK_FOOTNOTE_DEF_DETAIL& note)
	{
		QString back;
		const auto id = QString::number(note.id);
		for (unsigned i = 1; i <= qMin(note.ref_count, 50U); ++i)
			back += " <a href=\"#fnref-"_L1 + id + '-' + QString::number(i) +
					u"\">↩</a>"_s;
		if (body.endsWith("</p>\n"_L1))
			body.insert(body.size() - 5, back);
		else
			body += back;
		body += "</li>\n"_L1;
	}
	void enterSpan(MD_SPANTYPE type, void* detail)
	{
		flushHtml();
		if (type == MD_SPAN_IMG)
		{
			if (!imageDepth++)
				alternative.clear();
			return;
		}
		if (type == MD_SPAN_CODE)
			inlineCode = true;
		if (imageDepth)
			return;
		++depth;
		switch (type)
		{
			case MD_SPAN_EM:
				body += "<em>"_L1;
				break;
			case MD_SPAN_STRONG:
				body += "<strong>"_L1;
				break;
			case MD_SPAN_DEL:
				body += "<del>"_L1;
				break;
			case MD_SPAN_MARK:
				body += "<mark>"_L1;
				break;
			case MD_SPAN_DIFF_INS:
				body +=
				  "<ins style=\"background-color:rgba(63,154,91,0.27)\">"_L1;
				break;
			case MD_SPAN_DIFF_DEL:
				body +=
				  "<del style=\"background-color:rgba(209,67,67,0.27)\">"_L1;
				break;
			case MD_SPAN_CODE:
				body += "<code>"_L1;
				break;
			case MD_SPAN_A:
				openLink(*static_cast<MD_SPAN_A_DETAIL*>(detail));
				break;
			case MD_SPAN_SUPERSCRIPT:
			case MD_SPAN_SUBSCRIPT:
				scripts.append({ body.size(), false });
				break;
			case MD_SPAN_LATEXMATH:
			case MD_SPAN_LATEXMATH_DISPLAY:
				inMath = true;
				content.clear();
				break;
			case MD_SPAN_FOOTNOTE_REF:
			{
				const auto note =
				  static_cast<MD_SPAN_FOOTNOTE_REF_DETAIL*>(detail);
				const auto id = QString::number(note->id);
				body += "<sup><a id=\"fnref-"_L1 + id + '-' +
						QString::number(note->ref_id) + "\" href=\"#fn-"_L1 +
						id + "\">"_L1 + id + "</a></sup>"_L1;
				break;
			}
			default:
				break;
		}
	}
	void leaveSpan(MD_SPANTYPE type, void* detail)
	{
		flushHtml();
		if (type == MD_SPAN_IMG)
		{
			if (!--imageDepth)
				image(*static_cast<MD_SPAN_IMG_DETAIL*>(detail));
			return;
		}
		if (type == MD_SPAN_CODE)
			inlineCode = false;
		if (imageDepth)
			return;
		--depth;
		closeTags(depth);
		switch (type)
		{
			case MD_SPAN_EM:
				body += "</em>"_L1;
				break;
			case MD_SPAN_STRONG:
				body += "</strong>"_L1;
				break;
			case MD_SPAN_DEL:
				body += "</del>"_L1;
				break;
			case MD_SPAN_MARK:
				body += "</mark>"_L1;
				break;
			case MD_SPAN_DIFF_INS:
				body += "</ins>"_L1;
				break;
			case MD_SPAN_DIFF_DEL:
				body += "</del>"_L1;
				break;
			case MD_SPAN_CODE:
				body += "</code>"_L1;
				break;
			case MD_SPAN_A:
				if (openLinks.takeLast())
					body += "</a>"_L1;
				break;
			case MD_SPAN_SUPERSCRIPT:
			case MD_SPAN_SUBSCRIPT:
				leaveScript(type == MD_SPAN_SUPERSCRIPT);
				break;
			case MD_SPAN_LATEXMATH:
			case MD_SPAN_LATEXMATH_DISPLAY:
				inMath = false;
				if (inHeading)
					heading += content;
				body += formula(content, type == MD_SPAN_LATEXMATH_DISPLAY);
				break;
			default:
				break;
		}
	}
	void leaveScript(bool raised)
	{
		// As in Pandoc, a space needs a backslash. Without this rule
		// "x^2 + y^2" would raise everything between the two carets.
		const auto [start, spaced] = scripts.takeLast();
		if (spaced)
		{
			const QChar token = raised ? '^' : '~';
			body.insert(start, token);
			body += token;
			return;
		}
		const auto tag = raised ? "sup>"_L1 : "sub>"_L1;
		body.insert(start, '<' + tag);
		body += "</"_L1 + tag;
	}
	void openLink(const MD_SPAN_A_DETAIL& link)
	{
		const auto address = md::safeLink(decode(link.href));
		openLinks.append(address.has_value());
		if (!address)
			return;
		body += "<a href=\""_L1 + address->toHtmlEscaped() + '"';
		if (link.title.size)
			body += " title=\""_L1 + decode(link.title).toHtmlEscaped() + '"';
		body += '>';
	}
	QString picture(const QString& source,
					const QString& label,
					const QString& extra) const
	{
		const auto kind = md::imageKind(source);
		if (kind == md::ImageKind::Blocked)
			return label.toHtmlEscaped();
		const auto shown = options.image ? options.image(source) : source;
		if (kind == md::ImageKind::Remote && shown == source)
			// Opening an export must not contact a server.
			return "<a href=\""_L1 + source.toHtmlEscaped() + "\">"_L1 +
				   (label.isEmpty() ? source : label).toHtmlEscaped() +
				   "</a>"_L1;
		return "<img alt=\""_L1 + label.toHtmlEscaped() + "\" src=\""_L1 +
			   shown.toHtmlEscaped() + '"' + extra + '>';
	}
	void image(const MD_SPAN_IMG_DETAIL& detail)
	{
		QString extra;
		if (detail.title.size)
			extra = " title=\""_L1 + decode(detail.title).toHtmlEscaped() + '"';
		body += picture(decode(detail.src), alternative, extra);
	}
	QString formula(const QString& tex, bool display) const
	{
		if (options.math)
		{
			const auto drawn = options.math(tex, display);
			if (!drawn.isEmpty())
				return drawn;
		}
		QStringList lines;
		for (const auto& line : tex.split('\n'))
			lines.append(md::mathText(line).toHtmlEscaped());
		if (display)
			return "<div align=\"center\">"_L1 + lines.join("<br>"_L1) +
				   "</div>\n"_L1;
		return "<span class=\"math\">"_L1 + lines.join(' ') + "</span>"_L1;
	}
	void text(MD_TEXTTYPE type, QByteArrayView raw)
	{
		if (type == MD_TEXT_HTML)
		{
			html += QString::fromUtf8(raw);
			return;
		}
		flushHtml();
		QString value;
		switch (type)
		{
			case MD_TEXT_NULLCHAR:
				value = QChar::ReplacementCharacter;
				break;
			case MD_TEXT_BR:
			case MD_TEXT_SOFTBR:
				if (imageDepth)
					alternative += ' ';
				else if (inMath)
					content += ' ';
				else
				{
					body += type == MD_TEXT_BR				 ? "<br>\n"_L1
							: preferences().softBreakAsSpace ? " "_L1
															 : "\n"_L1;
					if (inHeading)
						heading += ' ';
					if (!scripts.isEmpty())
						scripts.last().second = true;
				}
				return;
			case MD_TEXT_ENTITY:
				value = decodeEntity(raw);
				break;
			default:
				value = QString::fromUtf8(raw);
		}
		if (inCode || inMath)
		{
			if (raw != "\n")
				lastText = raw.data() + raw.size();
			content += value;
			return;
		}
		if (value.startsWith(mark) && value.endsWith(mark) &&
			value.size() > 2 && block(value.sliced(1, value.size() - 2)))
			return;
		if (type == MD_TEXT_NORMAL)
			value = md::withEmoji(value);
		if (imageDepth)
		{
			alternative += value;
			return;
		}
		if (inHeading)
			heading += value;
		if (!scripts.isEmpty() && !inlineCode &&
			std::any_of(value.cbegin(),
						value.cend(),
						[](QChar c) { return c.isSpace(); }))
			scripts.last().second = true;
		body += value.toHtmlEscaped();
	}
	bool block(QStringView token)
	{
		QString shown;
		if (token == u"T")
		{
			shown = QString(mark) + "T\n"_L1;
			++contentsCount;
		}
		else if (token.startsWith('F'))
		{
			const auto note = footnotes.value(token.sliced(1).toInt());
			Renderer nested(options, diagram, layout, theme);
			nested.inner = true;
			body += nested.render(note + '\n' + references.join('\n'));
			return true;
		}
		else
		{
			bool valid = false;
			const auto index = token.sliced(1).toInt(&valid);
			if (!valid || !token.startsWith('M') || index < 0 ||
				index >= formulas.size())
				return false;
			shown = formula(formulas.at(index), true);
		}
		if (body.endsWith("<p>"_L1) && body.size() == blockStart + 3)
		{
			body.truncate(blockStart);
			placeholder = true;
		}
		body += shown;
		return true;
	}
	// Raw HTML may use tags that only format text. Everything else is shown as
	// text, so nothing in a note can run or load anything.
	void flushHtml()
	{
		if (html.isEmpty())
			return;
		const auto raw = std::exchange(html, {});
		const auto& tag = tagPattern();
		qsizetype at = 0;
		while (at < raw.size())
		{
			const auto open = raw.indexOf('<', at);
			const auto plain =
			  raw.sliced(at, (open < 0 ? raw.size() : open) - at);
			if (imageDepth)
				alternative += plain;
			else
				body += QString(plain).replace('>', "&gt;"_L1);
			if (open < 0)
				return;
			if (QStringView(raw).sliced(open).startsWith(u"<!--"))
			{
				const auto end = raw.indexOf("-->"_L1, open + 4);
				at = end < 0 ? raw.size() : end + 3;
				continue;
			}
			// Checking the whole string for every tag would be quadratic.
			const auto match = tag.match(
			  raw,
			  open,
			  QRegularExpression::NormalMatch,
			  QRegularExpression::AnchorAtOffsetMatchOption |
				QRegularExpression::DontCheckSubjectStringMatchOption);
			const auto name = match.captured(2).toLower();
			if (!match.hasMatch() || !safeTags().contains(name))
			{
				if (!imageDepth)
					body += "&lt;"_L1;
				at = open + 1;
				continue;
			}
			at = match.capturedEnd();
			if (!imageDepth)
				element(name,
						!match.capturedView(1).isEmpty(),
						match.captured(3),
						inHtml && tags.isEmpty() && fillsLine(raw, open, at));
		}
	}
	static bool fillsLine(const QString& text, qsizetype start, qsizetype end)
	{
		const auto before = text.lastIndexOf('\n', start) + 1;
		const auto after = text.indexOf('\n', end);
		return QStringView(text).sliced(before, start - before).trimmed().isEmpty() &&
			   QStringView(text)
				 .sliced(end, (after < 0 ? text.size() : after) - end)
				 .trimmed()
				 .isEmpty();
	}
	void element(const QString& name,
				 bool closing,
				 const QString& attributes,
				 bool alone)
	{
		if (closing)
		{
			for (auto i = tags.size() - 1; i >= 0 && tags.at(i).depth >= depth;
				 --i)
				if (tags.at(i).name == name)
				{
					while (tags.size() > i)
						body += "</"_L1 + tags.takeLast().name + '>';
					return;
				}
			return;
		}
		if (tags.size() >= maxDepth && !voidTag(name))
			return;
		static const QRegularExpression pair(
		  R"re(([A-Za-z_:][\w:.-]*+)(?:\s*+=\s*+(?:"([^"]*+)"|'([^']*+)'|([^\s"'=<>`]++)))?+)re");
		static const QSet<QString> allowed{ "align",   "colspan", "height",
											"id",	   "name",	  "open",
											"rowspan", "start",	  "title",
											"width",   "valign" };
		QString extra, source, label, width, height, align;
		auto it = pair.globalMatch(attributes);
		while (it.hasNext())
		{
			const auto attribute = it.next();
			const auto key = attribute.captured(1).toLower();
			const auto value =
			  unescaped(attribute.captured(2) + attribute.captured(3) +
						attribute.captured(4));
			if (key == "href"_L1 && name == "a"_L1)
			{
				if (const auto address = md::safeLink(value))
					extra += " href=\""_L1 + address->toHtmlEscaped() + '"';
			}
			else if (name == "img"_L1 && key == "src"_L1)
				source = value;
			else if (name == "img"_L1 && key == "alt"_L1)
				label = value;
			else if (name == "img"_L1 && key == "width"_L1 && options.imageBox)
				width = value;
			else if (name == "img"_L1 && key == "height"_L1 && options.imageBox)
				height = value;
			else if (name == "img"_L1 && key == "align"_L1 && alone)
				align = value.trimmed().toLower();
			else if (key == "style"_L1)
			{
				if (const auto style = safeStyle(value); !style.isEmpty())
					extra += " style=\""_L1 + style + '"';
			}
			else if (allowed.contains(key))
				extra += ' ' + key + "=\""_L1 + value.toHtmlEscaped() + '"';
		}
		if (name == "img"_L1)
		{
			if (const auto size =
				  options.imageBox && !(width.isEmpty() && height.isEmpty())
					? options.imageBox(source, width, height)
					: QSize{};
				!size.isEmpty())
				extra += " width=\"%1\" height=\"%2\""_L1.arg(
				  QString::number(size.width()), QString::number(size.height()));
			const auto shown = picture(source, label, extra);
			// The attribute of the image would let the text flow around it.
			body += align == "left"_L1 || align == "center"_L1 ||
						align == "right"_L1
					  ? "<p align=\""_L1 + align + "\">"_L1 + shown + "</p>\n"_L1
					  : shown;
			return;
		}
		body += '<' + name + extra + '>';
		if (!voidTag(name))
			tags.append({ name, depth });
	}
	static QString unescaped(const QString& value)
	{
		static const QRegularExpression entity(
		  "&(?:#[0-9]{1,7}|#[xX][0-9a-fA-F]{1,6}|[A-Za-z][A-Za-z0-9]{1,47});");
		QString result;
		qsizetype start = 0;
		auto it = entity.globalMatch(value);
		while (it.hasNext())
		{
			const auto match = it.next();
			result += value.sliced(start, match.capturedStart() - start) +
					  decodeEntity(match.captured().toLatin1());
			start = match.capturedEnd();
		}
		return result + value.sliced(start);
	}
	QString withContents()
	{
		if (!contentsCount)
			return body;
		QString contents;
		if (options.contents)
			contents = contentsList();
		else
			for (const auto& entry : std::as_const(headings))
				contents += QString(entry.depth - 1, QChar(0xa0)) +
							"<a href=\"#"_L1 + entry.anchor + "\">"_L1 +
							md::withEmoji(entry.text).toHtmlEscaped() +
							"</a><br>\n"_L1;
		// Repeated [TOC] markers must not multiply a large outline without
		// bound.
		qsizetype budget = TextFile::maxBytes / qsizetype(sizeof(QChar));
		QString result;
		qsizetype start = 0;
		const auto token = QString(mark) + "T\n"_L1;
		for (int i = 0; i < contentsCount; ++i)
		{
			const auto at = body.indexOf(token, start);
			if (at < 0)
				break;
			result += QStringView(body).sliced(start, at - start);
			if (i > 0 && contents.size() > budget)
				result += "<p>[TOC]</p>\n"_L1;
			else
			{
				if (i > 0)
					budget -= contents.size();
				result += contents;
			}
			start = at + token.size();
		}
		return result + QStringView(body).sliced(start);
	}

	const md::HtmlOptions& options;
	const md::DiagramHtml& diagram;
	md::Layout layout;
	// Set when the page has colors.
	const Theme* theme;
	QString body, html, content, heading, alternative;
	QStringList formulas, footnotes, references;
	// End of the input when its last fence is still open.
	const char* openFence = nullptr;
	const char* lastText = nullptr;
	QList<OpenTag> tags;
	QList<Entry> headings;
	QList<bool> openLinks;
	QList<std::pair<qsizetype, bool>> scripts;
	md::Anchors anchors;
	qsizetype blockStart = 0;
	int depth = 0, nesting = 0, imageDepth = 0, contentsCount = 0;
	int remainingDiagrams = md::maxDiagrams;
	bool inCode = false, inMath = false, inHeading = false, inlineCode = false;
	bool placeholder = false, inHtml = false;
	// For the text of a footnote.
	bool inner = false;
	// Length of what comes before the text of the note.
	qsizetype preface = 0;
};

QString styleSheet(const Theme& theme, md::Layout layout)
{
	auto css =
	  QStringLiteral(
		"body{%8"
		"font:16px%9 '%1',sans-serif;color:%2;background:%3}a{color:%4}"
		"h1,h2{border-bottom:1px solid "
		"%5}h1{font-size:2.25em;line-height:1.2}h2{font-size:1.75em;line-height:1.225}"
		"h3{font-size:1.5em;line-height:1.43}h4{font-size:1.25em}p,table,ul,ol{margin:0.8em 0}"
		"li>ul,li>ol,li>p{margin:0.2em 0}"
		"blockquote{border-left:4px solid %5;padding-left:15px;margin-left:0;color:%6}"
		"pre,code,th,tr:nth-child(even){background:%7}pre,td,th{padding:6px 13px}"
		"pre{overflow-x:auto}kbd{border:1px solid %5;border-radius:4px;padding:1px 5px}"
		"mark{background:#fbe6a2;color:#333333}"
		"img.mermaid{background:white;border-radius:4px}"
		"img,table{max-width:100%%}table{border-collapse:collapse}"
		"th,td{border:1px solid %5}")
		.arg(theme.family,
			 theme.ink.name(),
			 theme.paper.name(),
			 theme.link.name(),
			 theme.border.name(),
			 theme.muted.name(),
			 theme.stripe.name(),
			 layout == md::Layout::Print
			   ? "margin:0;padding:0;"
			   : "margin:30px auto;max-width:860px;padding:0 30px;",
			 // Paper keeps the natural height of the lines.
			 layout == md::Layout::Print ? "" : "/1.6")
		.replace("100%%", "100%");
	// QTextDocument draws no border beside a quote, so indent it.
	if (layout == md::Layout::Print)
		css += "blockquote{margin-left:24px}";
	for (const auto& alert : md::alerts())
		css += "blockquote." + alert.name +
			   "{border-color:" + alert.color.name() +
			   ";color:" + theme.ink.name() + "}";
	return css;
}
} // namespace

namespace md
{
QString Anchors::next(const QString& title)
{
	const auto base = slug(title);
	auto& uses = used[base];
	auto anchor = uses ? base + '-' + QString::number(uses) : base;
	++uses;
	return anchor;
}
std::optional<QString> safeLink(const QString& address)
{
	// Browsers ignore these characters when they look for the scheme.
	QString clean;
	for (const auto c : address)
		if (c.unicode() > 0x20 && c.unicode() != 0x7f)
			clean += c;
	static const QRegularExpression scheme(R"(^([a-zA-Z][a-zA-Z0-9+.\-]*):)");
	const auto match = scheme.match(clean);
	if (!match.hasMatch())
	{
		if (clean.section('/', 0, 0)
			  .section('#', 0, 0)
			  .section('?', 0, 0)
			  .contains(':'))
			return std::nullopt;
		return address;
	}
	const auto name = match.captured(1).toLower();
	if (name == "http" || name == "https" || name == "mailto")
		return address;
	return std::nullopt;
}
bool showsHtml(const QString& source)
{
	const auto& tag = tagPattern();
	static const QRegularExpression comment(R"(<!--.*?(?:-->|$))",
											QRegularExpression::DotMatchesEverythingOption);
	auto text = source;
	if (text.contains("<!--"_L1))
		text.remove(comment);
	bool shown = false;
	QString rest;
	qsizetype at = 0;
	for (auto it = tag.globalMatch(text); it.hasNext();)
	{
		const auto match = it.next();
		const auto name = match.captured(2).toLower();
		if (!safeTags().contains(name))
			return false;
		shown = shown || name == "img"_L1 || name == "hr"_L1;
		rest += QStringView(text).sliced(at, match.capturedStart() - at);
		at = match.capturedEnd();
	}
	rest += QStringView(text).sliced(at);
	// What still looks like a tag cannot be shown.
	return !rest.contains('<') && (shown || !rest.trimmed().isEmpty());
}
ImageKind imageKind(const QString& source)
{
	static const QRegularExpression embedded(
	  "^data:image/(?:png|jpeg|gif|webp);base64,[A-Za-z0-9+/=\\s]*$");
	if (source.startsWith("data:"))
		return embedded.match(source).hasMatch() ? ImageKind::Local
												 : ImageKind::Blocked;
	const auto address = safeLink(source);
	if (!address || source.trimmed().isEmpty())
		return ImageKind::Blocked;
	if (source.startsWith("//") || source.startsWith("\\\\") ||
		source.startsWith("/\\") || source.startsWith("\\/"))
		return ImageKind::Blocked;
	const auto scheme = QUrl(source).scheme().toLower();
	if (scheme == "http" || scheme == "https")
		return ImageKind::Remote;
	return scheme.isEmpty() ? ImageKind::Local : ImageKind::Blocked;
}
QString inlineHtml(const QString& source)
{
	const HtmlOptions options;
	const DiagramHtml diagram;
	auto markup = Renderer(options, diagram, Layout::Web).render(source);
	if (markup.startsWith("<p>") && markup.endsWith("</p>\n") &&
		markup.count("<p>") == 1)
		markup = markup.sliced(3, markup.size() - 8);
	return markup;
}
QString html(const QString& source,
			 const Theme& theme,
			 bool styled,
			 const DiagramHtml& diagram,
			 Layout layout,
			 const HtmlOptions& options)
{
	QString head = "<!DOCTYPE html><html><head><meta charset=\"utf-8\">";
	if (!options.title.isEmpty())
		head += "<title>" + options.title.toHtmlEscaped() + "</title>";
	if (styled)
	{
		auto css = styleSheet(theme, layout) + options.css;
		if (layout == Layout::Print)
			css = printCss(css);
		// Nothing in the style sheet may end it early.
		head += "<style>" + css.replace("</", "<\\/") + "</style>";
	}
	return head +
		   (styled ? "</head><body class=\"markdown-body\">\n"
				   : "</head><body>\n") +
		   Renderer(options, diagram, layout, styled ? &theme : nullptr)
			 .render(source) +
		   "</body></html>";
}
} // namespace md
