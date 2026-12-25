#include "diagramsource.h"
#include "translation.h"
#include <QColor>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <functional>

namespace
{
using namespace Qt::StringLiterals;

// readNote refuses files with this noncharacter, so no fence can hold it.
constexpr QChar mark(0xfdd0);
const QLatin1StringView alphabet(
  "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-_");

md::DiagramSource failed(qsizetype line, const QString& reason)
{
	//: %1 is a number, %2 what is wrong in that line of a diagram
	return { {}, {}, tr("Line %1 · %2").arg(line + 1).arg(reason) };
}
// Mermaid reads its own syntax, Markdown and HTML inside labels. A numeric code
// is always text.
QString label(const QString& text)
{
	QString result;
	const auto shown = text.trimmed();
	for (const auto code : shown.toUcs4())
	{
		const auto c = char32_t(code);
		if (c == '\n')
			result += "<br/>"_L1;
		else if (c < 0x20)
			result += ' ';
		else if (c >= 0x80 || QChar(c).isLetterOrNumber() ||
				 QLatin1StringView(" ,!?'=/").contains(QChar(c)))
			result += QString::fromUcs4(&c, 1);
		else
			result += '#' + QString::number(uint(c)) + ';';
	}
	return result;
}

struct Node
{
	QString type, text;
};
struct Edge
{
	QString from, slot, to;
	qsizetype line;
	// Set by a line such as a@>b({"stroke":"red"}).
	QString color;
	int width = 0;
};
struct Part
{
	QString key;
	QStringList options;
};
// key or key(option, option)
std::optional<Part> flowPart(const QString& text)
{
	static const QRegularExpression form(R"(^\s*([^\s()]+)\s*(?:\(([^()]*)\))?\s*$)");
	const auto match = form.match(text);
	if (!match.hasMatch())
		return std::nullopt;
	Part part{ match.captured(1), {} };
	for (const auto& option : match.captured(2).split(',', Qt::SkipEmptyParts))
		part.options.append(option.trimmed());
	return part;
}
QString shape(const Node& node, const QString& id)
{
	const auto text = '"' + label(node.text) + '"';
	if (node.type == "start"_L1 || node.type == "end"_L1)
		return id + "(["_L1 + text + "])"_L1;
	if (node.type == "condition"_L1)
		return id + '{' + text + '}';
	if (node.type == "subroutine"_L1)
		return id + "[["_L1 + text + "]]"_L1;
	if (node.type == "inputoutput"_L1 || node.type == "input"_L1 ||
		node.type == "output"_L1)
		return id + "[/"_L1 + text + "/]"_L1;
	return id + '[' + text + ']';
}

QString unescaped(QString text)
{
	text = text.trimmed();
	if (text.size() >= 2 && text.startsWith('"') && text.endsWith('"'))
		text = text.sliced(1, text.size() - 2);
	return text.replace("\\n"_L1, "\n"_L1);
}
} // namespace

namespace md
{
QString diagramKind(QStringView info)
{
	const auto tag = info.trimmed();
	const auto end = std::find_if(
	  tag.begin(), tag.end(), [](QChar c) { return c.isSpace(); });
	const auto name = tag.first(end - tag.begin());
	for (const auto kind : { u"mermaid", u"flowchart", u"sequence", u"plantuml", u"vega-lite" })
		if (name.compare(kind, Qt::CaseInsensitive) == 0)
			return QString(kind);
	return {};
}
QString diagramName(QStringView kind)
{
	return kind == u"flowchart"	  ? tr("Flowchart")
		   : kind == u"sequence"  ? tr("Sequence diagram")
		   : kind == u"plantuml"  ? u"PlantUML"_s
		   : kind == u"vega-lite" ? u"Vega-Lite"_s
								  : u"Mermaid"_s;
}
DiagramSource diagramSource(QStringView info, const QString& text)
{
	const auto kind = diagramKind(info);
	DiagramSource result;
	if (kind == "flowchart"_L1)
		result = translateFlowchart(text);
	else if (kind == "sequence"_L1)
		result = translateSequence(text);
	else if (kind == "plantuml"_L1)
		result.source = mark + "plantuml\n"_L1 + text;
	else if (kind == "vega-lite"_L1)
		result.source = mark + "vega-lite\n"_L1 + text;
	else if (!kind.isEmpty())
		result.source = text;
	result.kind = kind;
	return result;
}

DiagramSource translateFlowchart(const QString& text)
{
	// A line without an arrow continues the text of the line before it.
	struct Statement
	{
		QString text;
		qsizetype line;
	};
	QList<Statement> statements;
	const auto lines = text.split('\n');
	for (qsizetype i = 0; i < lines.size(); ++i)
	{
		const auto& line = lines.at(i);
		const bool continued =
		  !statements.isEmpty() && statements.last().text.endsWith('\\');
		if (continued)
			statements.last().text.chop(1);
		if (!continued && (line.contains("=>"_L1) || line.contains("->"_L1) ||
						   line.contains("@>"_L1)))
			statements.append({ line, i });
		else if (!statements.isEmpty())
			statements.last().text += '\n' + line;
		else if (!line.trimmed().isEmpty())
			return failed(i, tr("this is not a symbol or a connection."));
	}

	static const QRegularExpression definition(
	  R"(^\s*([^\s()=>]+)\s*(?:\([^()]*\))?\s*=>\s*([a-z]+)\s*(?::(.*))?$)",
	  QRegularExpression::DotMatchesEverythingOption);
	static const QSet<QString> types{ "start",		"end",		  "operation",
									  "subroutine", "condition",  "inputoutput",
									  "input",		"output",	  "parallel" };
	static const QSet<QString> sides{ "left", "right", "top", "bottom" };
	QHash<QString, Node> nodes;
	QList<Edge> edges;
	QString first;
	const auto connect = [&](const Edge& edge)
	{
		// Each exit of a symbol has one target. The last line that sets it wins.
		for (auto& other : edges)
			if (other.from == edge.from && other.slot == edge.slot)
			{
				other = edge;
				return;
			}
		edges.append(edge);
	};
	for (const auto& [statement, line] : std::as_const(statements))
	{
		if (statement.contains("=>"_L1))
		{
			const auto match = definition.match(statement.trimmed());
			const auto type = match.captured(2);
			if (!match.hasMatch() || !types.contains(type))
				return failed(line,
							  tr("this kind of symbol is not supported."));
			auto shown = match.captured(3);
			// Links and functions do not show in the picture.
			for (const auto suffix : { ":$"_L1, ":>"_L1 })
				if (const auto at = (':' + shown).indexOf(suffix); at >= 0)
				{
					shown.truncate(qMax(qsizetype(0), at - 1));
					break;
				}
			if (const auto state = shown.lastIndexOf('|'); state >= 0)
				shown.truncate(state);
			shown = shown.trimmed();
			if (shown.isEmpty())
				shown = type == "start"_L1 ? u"Start"_s
						: type == "end"_L1 ? u"End"_s
										   : QString{};
			nodes.insert(match.captured(1), { type, shown });
			continue;
		}
		if (statement.contains("->"_L1))
		{
			const auto names = statement.split("->"_L1);
			std::optional<Edge> open;
			for (qsizetype i = 0; i < names.size(); ++i)
			{
				const auto part = flowPart(names.at(i));
				if (!part)
					return failed(line,
								  tr("this connection is not supported."));
				const auto node = nodes.constFind(part->key);
				if (node == nodes.cend())
					return failed(line,
								  tr("%1 is not defined.").arg(part->key));
				if (first.isEmpty())
					first = part->key;
				if (open)
				{
					open->to = part->key;
					connect(*open);
					open.reset();
				}
				QString exit;
				for (auto option : part->options)
				{
					if (option == "true"_L1)
						option = "yes"_L1;
					else if (option == "false"_L1)
						option = "no"_L1;
					// The sides only place the lines.
					if (sides.contains(option))
						continue;
					const bool known =
					  node->type == "condition"_L1
						? option == "yes"_L1 || option == "no"_L1
						: node->type == "parallel"_L1 &&
							(option == "path1"_L1 || option == "path2"_L1 ||
							 option == "path3"_L1);
					if (!known || !exit.isEmpty())
						return failed(
						  line, tr("%1 is not supported here.").arg(option));
					exit = option;
				}
				if (i + 1 == names.size())
					break;
				if (exit.isEmpty() && node->type == "condition"_L1)
					return failed(
					  line, tr("write %1(yes) or %1(no).").arg(part->key));
				if (exit.isEmpty() && node->type == "parallel"_L1)
					return failed(line, tr("write %1(path1).").arg(part->key));
				open = Edge{ part->key, exit, {}, line, {}, 0 };
			}
			continue;
		}
		// Line styles. Their JSON may contain commas.
		static const QRegularExpression styled(
		  R"(^\s*([^\s()]+)\s*(?:\((\{.*\})\))?\s*$)");
		const auto names = statement.split("@>"_L1);
		QString from;
		for (const auto& name : names)
		{
			const auto match = styled.match(name.trimmed());
			const auto key = match.captured(1);
			if (!match.hasMatch() || !nodes.contains(key))
				return failed(line, tr("this line style is not supported."));
			if (!from.isEmpty() && match.capturedLength(2))
			{
				const auto style =
				  QJsonDocument::fromJson(match.captured(2).toUtf8());
				if (!style.isObject())
					return failed(line,
								  tr("this line style is not supported."));
				const auto color =
				  QColor::fromString(style["stroke"_L1].toString());
				for (auto& edge : edges)
					if (edge.from == from && edge.to == key)
					{
						edge.color = color.isValid() ? color.name() : QString{};
						edge.width =
						  qBound(0, qRound(style["stroke-width"_L1].toDouble()), 12);
					}
			}
			from = key;
		}
	}
	if (first.isEmpty())
		return failed(0, tr("connect at least two symbols with ->."));

	// Only what the first symbol leads to is part of the chart.
	QStringList reached{ first };
	QList<Edge> shown;
	for (qsizetype i = 0; i < reached.size(); ++i)
		for (const auto& edge : std::as_const(edges))
			if (edge.from == reached.at(i))
			{
				shown.append(edge);
				if (!reached.contains(edge.to))
					reached.append(edge.to);
			}
	if (shown.isEmpty())
		return failed(0, tr("connect at least two symbols with ->."));
	const auto id = [&](const QString& key)
	{ return 'n' + QString::number(reached.indexOf(key)); };
	QString result = u"flowchart TD\n"_s;
	for (const auto& key : std::as_const(reached))
		result += "  "_L1 + shape(nodes.value(key), id(key)) + '\n';
	QString styles;
	for (qsizetype i = 0; i < shown.size(); ++i)
	{
		const auto& edge = shown.at(i);
		const bool named = edge.slot == "yes"_L1 || edge.slot == "no"_L1;
		result += "  "_L1 + id(edge.from) + " -->"_L1 +
				  (named ? '|' + edge.slot + '|' : QString{}) + ' ' +
				  id(edge.to) + '\n';
		QStringList style;
		if (!edge.color.isEmpty())
			style.append("stroke:"_L1 + edge.color);
		if (edge.width)
			style.append("stroke-width:"_L1 + QString::number(edge.width) +
						 "px"_L1);
		if (!style.isEmpty())
			styles += "  linkStyle "_L1 + QString::number(i) + ' ' +
					  style.join(',') + '\n';
	}
	return { {}, result + styles, {} };
}

DiagramSource translateSequence(const QString& text)
{
	const auto actor = u"(\"[^\"]+\"|[^->:,\"]+)"_s;
	static const auto words = QRegularExpression::CaseInsensitiveOption;
	static const QRegularExpression title(R"(^title\b.(.*)$)", words);
	static const QRegularExpression participant(
	  "^participant\\s+" + actor + "\\s*$", words);
	static const QRegularExpression alias(R"(^(.+) as (\S+)$)", words);
	static const QRegularExpression note(
	  "^note\\s+(left of|right of|over)\\s+" + actor + "(?:,\\s*" + actor +
		")?\\s*:(.+)$",
	  words);
	static const QRegularExpression signal(
	  '^' + actor + "(--?)(>>|>)?\\s*" + actor + ":(.+)$");
	QHash<QString, QString> ids;
	QString actors, body, heading;
	const auto known = [&](const QString& key, const QString& name)
	{
		if (const auto id = ids.constFind(key); id != ids.cend())
			return id.value();
		const auto id = 'p' + QString::number(ids.size());
		ids.insert(key, id);
		actors += "  participant "_L1 + id + " as "_L1 + label(name) + '\n';
		return id;
	};
	const auto named = [&](const QString& name)
	{
		const auto key = unescaped(name).trimmed();
		return known(key, key);
	};
	const auto lines = text.split('\n');
	for (qsizetype i = 0; i < lines.size(); ++i)
	{
		const auto line = lines.at(i).trimmed();
		if (line.isEmpty() || line.startsWith('#'))
			continue;
		if (const auto match = title.match(line); match.hasMatch())
			heading = unescaped(match.captured(1));
		else if (const auto one = participant.match(line); one.hasMatch())
		{
			const auto name = unescaped(one.captured(1)).trimmed();
			const auto both = alias.match(name);
			if (both.hasMatch())
				known(both.captured(2), both.captured(1).trimmed());
			else
				known(name, name);
		}
		else if (const auto hint = note.match(line); hint.hasMatch())
		{
			const auto place = hint.captured(1).toLower();
			const auto from = named(hint.captured(2));
			auto to = QString{};
			if (hint.capturedLength(3))
			{
				to = named(hint.captured(3));
				if (place != "over"_L1 || to == from)
					return failed(i, tr("a note spans two different actors."));
				to.prepend(',');
			}
			body += "  Note "_L1 + place + ' ' + from + to + ": "_L1 +
					label(unescaped(hint.captured(4))) + '\n';
		}
		else if (const auto call = signal.match(line); call.hasMatch())
		{
			const bool dotted = call.capturedLength(2) == 2;
			const auto head = call.capturedView(3);
			const auto from = named(call.captured(1));
			const auto to = named(call.captured(4));
			const auto arrow = head.isEmpty() ? ">"_L1
							   : head == u">" ? ">>"_L1
											  : ")"_L1;
			body += "  "_L1 + from + (dotted ? "--"_L1 : "-"_L1) + arrow + to +
					": "_L1 + label(unescaped(call.captured(5))) + '\n';
		}
		else
			return failed(i, tr("this statement is not supported."));
	}
	if (ids.isEmpty())
		return failed(0, tr("add a line such as A->B: Hello."));
	return { {},
			 "sequenceDiagram\n"_L1 +
			   (heading.trimmed().isEmpty()
				  ? QString{}
				  : "  title "_L1 + label(heading) + '\n') +
			   actors + body,
			 {} };
}

bool isVegaLite(const QString& source)
{
	return source.startsWith(mark + "vega-lite\n"_L1);
}
QString plantumlText(const QString& source)
{
	const auto start = mark + "plantuml\n"_L1;
	return source.startsWith(start) ? source.sliced(start.size()) : QString{};
}
QString plantumlEncoded(const QString& text)
{
	// Without the length that Qt adds and the header and checksum of zlib.
	const auto packed = qCompress(text.toUtf8(), 9);
	const auto data = packed.sliced(6, packed.size() - 10);
	QString result;
	result.reserve((data.size() + 2) / 3 * 4);
	for (qsizetype i = 0; i < data.size(); i += 3)
	{
		unsigned bits = 0;
		for (qsizetype k = i; k < i + 3; ++k)
			bits = bits << 8 | (k < data.size() ? uchar(data.at(k)) : 0U);
		for (int shift = 18; shift >= 0; shift -= 6)
			result += alphabet.at(bits >> shift & 63);
	}
	return result;
}
} // namespace md
