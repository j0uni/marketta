#include "model.h"
#include "diagramsource.h"
#include "preferences.h"
#include "structure.h"
#include "themes.h"
#include "encodings.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStringConverter>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

#ifdef Q_OS_WIN
// Windows would choose Tahoma for the font of most themes.
static void substituteFonts()
{
	QFont::insertSubstitution("Helvetica Neue", "Segoe UI");
}
Q_COREAPP_STARTUP_FUNCTION(substituteFonts)
#endif

QFont Theme::font(qreal pixels, bool mono) const
{
#ifdef Q_OS_MACOS
	QFont result(mono ? "Menlo" : family);
#else
	QFont result = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont)
						: QFont(family);
#endif
	const auto& chosen =
	  mono ? preferences().codeFontFamily : preferences().fontFamily;
	if (!chosen.isEmpty())
		result = QFont(chosen);
	result.setPixelSize(qMax(1, qRound(pixels)));
	return result;
}
static const QList<Theme>& firstThemes()
{
	static const QList<Theme> all{ { "Paper",
									 "Helvetica Neue",
									 0xffffff,
									 0xfafafa,
									 0x333333,
									 0x696969,
									 0x2f71ad,
									 0xeeeeee,
									 0xdfe2e5,
									 0xf5f6f6,
									 0x2f71ad,
									 0xe5eef8,
									 0xbad9f8 },
								   { "Night",
									 "Helvetica Neue",
									 0x292c33,
									 0x22252b,
									 0xe6e8ed,
									 0xa3aab7,
									 0x87bfec,
									 0x434851,
									 0x535961,
									 0x323640,
									 0x88bfed,
									 0x364961,
									 0x415879 },
								   { "Newsprint",
									 "Georgia",
									 0xf6f2e9,
									 0xeee9dd,
									 0x342e25,
									 0x6a6156,
									 0x85582f,
									 0xdcd6ca,
									 0xd8cdba,
									 0xf0ebde,
									 0x85582f,
									 0xe8dfce,
									 0xe5cfaa },
								   { "Grove",
									 "Palatino",
									 0xfcfcf8,
									 0xf0f4ee,
									 0x243b35,
									 0x546a63,
									 0x23745f,
									 0xdfe8e1,
									 0xcadcd3,
									 0xf0f4ee,
									 0x247860,
									 0xdbece4,
									 0xb9dfd3 },
								   { "Slate",
									 "Avenir Next",
									 0xf8f9fb,
									 0xeff1f5,
									 0x222d43,
									 0x5b667d,
									 0x4768a5,
									 0xdce1eb,
									 0xd0d8e6,
									 0xeff1f5,
									 0x4b699c,
									 0xdde5f2,
									 0xbccdeb },
								   { "Type",
									 "Courier New",
									 0xffffff,
									 0xf7f7f7,
									 0x262626,
									 0x686868,
									 0x2563a6,
									 0xe9e9e9,
									 0xd8d8d8,
									 0xf5f5f5,
									 0x2563a6,
									 0xe1e9f2,
									 0xcbe3fd } };
	return all;
}
const QList<Theme>& themes()
{
	static const auto all = firstThemes() + colorSchemes();
	return all;
}
namespace
{
const QList<double>& zoomSteps()
{
	static const QList<double> levels{ 0.25, 0.33, 0.5, 0.67, 0.8, 0.9, 1,
									   1.1,	 1.25, 1.5, 1.75, 2,   2.5, 3 };
	return levels;
}
// Above 300%, zoom advances in whole multiples up to the rendering limit.
constexpr double maxZoom = 32;
} // namespace
double restoredZoom(double factor, int legacyIndex)
{
	if (factor == 0)
	{
		if (legacyIndex == 14 || legacyIndex == 15)
			return legacyIndex - 10;
		return zoomSteps().value(legacyIndex, 1.0);
	}
	if (zoomSteps().contains(factor) ||
		(factor > 3 && factor <= maxZoom && std::floor(factor) == factor))
		return factor;
	return 1;
}
double nextZoom(double factor, int direction)
{
	if (!direction)
		return 1;
	factor = restoredZoom(factor, 6);
	if (direction > 0 && factor >= 3)
		return qMin(maxZoom, factor + 1);
	if (direction < 0 && factor > 3)
		return factor - 1;
	if (direction < 0 && factor <= 0.33)
		return 0.25;
	const auto& levels = zoomSteps();
	return levels.at(levels.indexOf(factor) + (direction > 0 ? 1 : -1));
}
namespace
{
// The code points of the bytes 0x80 to 0x9f. Undefined bytes map to themselves.
constexpr char16_t westernSymbols[32]{
	0x20ac, 0x81,	0x201a, 0x192,	0x201e, 0x2026, 0x2020, 0x2021,
	0x2c6,	0x2030, 0x160,	0x2039, 0x152,	0x8d,	0x17d,	0x8f,
	0x90,	0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
	0x2dc,	0x2122, 0x161,	0x203a, 0x153,	0x9d,	0x17e,	0x178
};
QString fromWestern(const QByteArray& bytes)
{
	auto text = QString::fromLatin1(bytes);
	for (auto& c : text)
		if (c.unicode() >= 0x80 && c.unicode() < 0xa0)
			c = westernSymbols[c.unicode() - 0x80];
	return text;
}
std::optional<char> toWestern(QChar c)
{
	const auto code = c.unicode();
	if (code < 0x80 || (code >= 0xa0 && code <= 0xff))
		return char(code);
	const auto found =
	  std::find(std::begin(westernSymbols), std::end(westernSymbols), code);
	if (found == std::end(westernSymbols))
		return std::nullopt;
	return char(0x80 + (found - std::begin(westernSymbols)));
}
std::optional<QString> decoded(TextFile& note, const QString& wanted)
{
	const auto& bytes = note.original;
	const auto unicode =
	  [&](QStringDecoder::Encoding encoding) -> std::optional<QString>
	{
		QStringDecoder decoder(encoding, QStringConverter::Flag::Stateless);
		QString text = decoder.decode(bytes);
		if (decoder.hasError())
			return std::nullopt;
		return text;
	};
	const auto named =
	  [&](const encodings::Choice& choice) -> std::optional<QString>
	{
		auto text = encodings::decode(bytes, choice.codec);
		if (text)
			encodings::assign(note, choice);
		return text;
	};
	const auto chosen = wanted.isEmpty() ? nullptr : encodings::find(wanted);
	if (!wanted.isEmpty() && !chosen)
		return std::nullopt;
	for (const auto& [mark, encoding, result] :
		 { std::tuple{ QByteArray("\xff\xfe"),
					   QStringDecoder::Utf16LE,
					   TextFile::Utf16Little },
		   std::tuple{ QByteArray("\xfe\xff"),
					   QStringDecoder::Utf16BE,
					   TextFile::Utf16Big } })
		if ((!chosen || chosen->kind == result) && bytes.startsWith(mark) &&
			bytes.size() % 2 == 0)
			if (auto text = unicode(encoding))
			{
				note.encoding = result;
				return text;
			}
	if (chosen && (chosen->kind == TextFile::Utf16Little ||
				   chosen->kind == TextFile::Utf16Big))
	{
		// Without a byte order mark. The plain codec keeps it that way.
		auto plain = *chosen;
		plain.kind = TextFile::Named;
		plain.codec = chosen->kind == TextFile::Utf16Little
						? QStringLiteral("UTF-16LE")
						: QStringLiteral("UTF-16BE");
		return named(plain);
	}
	const auto usual =
	  chosen ? chosen : encodings::find(preferences().defaultEncoding);
	const bool ascii =
	  std::all_of(bytes.cbegin(),
				  bytes.cend(),
				  [](char c) { return static_cast<unsigned char>(c) < 0x80; });
	// Plain ASCII fits every encoding, so the default one may have it.
	if (usual && ascii && !chosen && !bytes.isEmpty() &&
		!bytes.contains('\0'))
	{
		if (usual->kind == TextFile::Western)
			note.encoding = TextFile::Western;
		else if (usual->kind == TextFile::Named)
			if (auto text = named(*usual))
				return text;
	}
	if (!chosen || chosen->kind == TextFile::Utf8)
		if (auto text = unicode(QStringDecoder::Utf8))
			return text;
	if (chosen && chosen->kind == TextFile::Utf8)
		return std::nullopt;
	// Control characters reveal a binary file.
	const bool binary =
	  std::any_of(bytes.cbegin(),
				  bytes.cend(),
				  [](char c)
				  {
					  const auto code = static_cast<unsigned char>(c);
					  return code < 32 && c != '\t' && c != '\n' && c != '\r' &&
							 c != '\f' && c != '\x1b';
				  });
	if (binary)
		return std::nullopt;
	if (chosen && chosen->kind == TextFile::Named)
		return named(*chosen);
	if (!chosen && preferences().guessEncoding)
		if (const auto likely = encodings::guess(bytes))
			return named(*likely);
	if (!chosen && usual && usual->kind == TextFile::Named)
		if (auto text = named(*usual))
			return text;
	note.encoding = TextFile::Western;
	return fromWestern(bytes);
}
// Leaves only line feeds. Notes the endings that a plain replacement of every
// line feed would not restore.
void normalizeEndings(TextFile& file)
{
	auto& text = file.text;
	const auto windows = text.count("\r\n");
	file.crlf = windows > 0 && 2 * windows >= text.count('\n');
	const auto unusual = [](QChar c)
	{
		return c == '\r' || c == QChar::LineSeparator ||
			   c == QChar::ParagraphSeparator;
	};
	const auto usual = file.usualEnding();
	QString result;
	result.reserve(text.size());
	int line = 0;
	for (qsizetype i = 0; i < text.size(); ++i)
	{
		const auto c = text.at(i);
		if (c != '\n' && !unusual(c))
		{
			result += c;
			continue;
		}
		auto ending = c == '\n'						   ? LineEnding::Unix
					  : c == QChar::LineSeparator	   ? LineEnding::Line
					  : c == QChar::ParagraphSeparator ? LineEnding::Paragraph
													   : LineEnding::Return;
		if (c == '\r' && i + 1 < text.size() && text.at(i + 1) == '\n')
		{
			ending = LineEnding::Windows;
			++i;
		}
		if (ending != usual)
			file.endings.insert(line, ending);
		++line;
		result += '\n';
	}
	text = std::move(result);
}
} // namespace
QByteArray TextFile::encoded() const
{
	QString output = text;
	if (finalNewline && !output.endsWith('\n'))
		output.append('\n');
	if (!endings.isEmpty())
	{
		static const QString tokens[]{ "\n", "\r\n", "\r", "\u2028", "\u2029" };
		QString mixed;
		mixed.reserve(output.size() + output.size() / 16);
		int line = 0;
		for (const auto c : std::as_const(output))
		{
			if (c == '\n')
				mixed += tokens[int(endings.value(line++, usualEnding()))];
			else
				mixed += c;
		}
		output = std::move(mixed);
	}
	else if (crlf)
		output.replace("\n", "\r\n");
	if (encoding == Western)
	{
		QByteArray bytes;
		bytes.reserve(output.size());
		for (const auto c : std::as_const(output))
			bytes += toWestern(c).value_or('?');
		return bytes;
	}
	if (encoding == Named)
		return encodings::encode(output, codec).value_or(QByteArray{});
	if (encoding == Utf8)
		return (bom ? QByteArray::fromHex("efbbbf") : QByteArray{}) +
			   output.toUtf8();
	QStringEncoder encoder(encoding == Utf16Little ? QStringEncoder::Utf16LE
												   : QStringEncoder::Utf16BE);
	return QByteArray::fromHex(encoding == Utf16Little ? "fffe" : "feff") +
		   QByteArray(encoder.encode(output));
}
bool TextFile::encodable() const
{
	if (encoding == Named)
		return text.isEmpty() || !encoded().isEmpty();
	if (encoding != Western)
		return true;
	return std::all_of(text.cbegin(),
					   text.cend(),
					   [](QChar c) { return toWestern(c).has_value(); }) &&
		   std::none_of(endings.cbegin(),
						endings.cend(),
						[](LineEnding ending)
						{
							return ending == LineEnding::Line ||
								   ending == LineEnding::Paragraph;
						});
}
FileResult readNote(const QString& path, const QString& encoding)
{
	QFile file(path);
	if (!QFileInfo(path).isFile())
		return Failure{ tr("Choose a local text document.") };
	if (!file.open(QIODevice::ReadOnly))
		return Failure{ file.errorString() };
	const auto bytes = file.read(TextFile::maxBytes + 1);
	if (file.error() != QFile::NoError)
		return Failure{ file.errorString() };
	if (bytes.size() > TextFile::maxBytes)
		return Failure{ tr("This document exceeds the limit of 8 MiB.") };
	TextFile note;
	note.original = bytes;
	auto content = decoded(note, encoding);
	if (!content && !encoding.isEmpty())
		return Failure{ tr(
		  "The file cannot be read in this encoding without losing text.") };
	// QTextDocument uses two noncharacters for itself and would drop them.
	if (!content || content->contains(QChar::Null) ||
		content->contains(QChar(0xfdd0)) || content->contains(QChar(0xfdd1)))
		return Failure{
			tr(
			  "This file is not a text document. Its contents have been left untouched.")
		};
	note.text = std::move(*content);
	note.bom = bytes.startsWith(QByteArray::fromHex("efbbbf"));
	normalizeEndings(note);
	if (note.text.count('\n') > TextFile::maxLineBreaks)
		return Failure{ tr(
		  "This document exceeds the limit of 250,000 line breaks.") };
	note.finalNewline = note.text.endsWith('\n') && !note.text.endsWith("\n\n");
	return note;
}
FileResult readAgain(const QString& path, const TextFile& before)
{
	auto found = readNote(path);
	if (before.encoding != TextFile::Named &&
		before.encoding != TextFile::Western)
		return found;
	auto same = readNote(path, encodings::of(before).id);
	if (std::holds_alternative<Failure>(same))
		return found;
	const auto text = std::get_if<TextFile>(&found);
	const bool unicode =
	  text && text->encoding != TextFile::Western &&
	  text->encoding != TextFile::Named &&
	  std::any_of(text->text.cbegin(),
				  text->text.cend(),
				  [](QChar c) { return c.unicode() >= 0x80; });
	return unicode ? found : same;
}
std::optional<Failure> writeBytes(const QString& path,
								  const QByteArray& bytes,
								  std::optional<QFile::Permissions> access)
{
#ifdef Q_OS_WIN
	// A file cannot be replaced while a virus scanner or an indexer reads it,
	// which takes only a moment.
	constexpr int longest = 400;
#else
	constexpr int longest = 0;
#endif
	for (int pause = 25;; pause *= 2)
	{
		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly) ||
			(access && !file.setPermissions(*access)) ||
			file.write(bytes) != bytes.size())
			return Failure{ file.errorString() };
		if (file.commit())
			return std::nullopt;
		if (pause > longest)
			return Failure{ file.errorString() };
		QThread::msleep(pause);
	}
}

namespace md
{
QRegularExpressionMatch fenceAt(QStringView line)
{
	for (const auto c : line)
		if (!c.isSpace())
			return c == '`' || c == '~' ? marker.matchView(line)
										: QRegularExpressionMatch{};
	return {};
}
int nextState(int previous,
			  QStringView line,
			  const QRegularExpressionMatch& match)
{
	if (previous == 4)
		return line.trimmed() == u"$$" ? 0 : 4;
	if (previous == 2 || previous == 3)
	{
		// A formula has no empty lines.
		const auto text = line.trimmed();
		return text.isEmpty() || text.endsWith(previous == 2 ? u"\\]" : u"\\\\]")
				 ? 0
				 : previous;
	}
	if (previous > htmlState)
		return htmlEnds(previous - htmlState, line) ? 0 : previous;
	if (match.hasMatch())
	{
		const auto token = match.capturedView(1);
		const int size = int(qMin(token.size(), qsizetype(htmlState / 2 - 1)));
		const int state = 2 * size + int(token.front() == '~');
		if (previous <= 0)
			return state;
		if (state >= previous && state % 2 == previous % 2 &&
			match.capturedView(2).trimmed().isEmpty())
			return 0;
	}
	if (previous > 0)
		return previous;
	const auto text = line.trimmed();
	if (text.isEmpty())
		return 0;
	const auto& wanted = preferences();
	switch (text.front().unicode())
	{
		case '$':
			return text == u"$$" && wanted.mathDollars ? 4 : 0;
		case '\\':
			if (wanted.mathSingleBackslash && text.startsWith(u"\\[") &&
				!text.contains(u"\\]"))
				return 2;
			return wanted.mathDoubleBackslash && text.startsWith(u"\\\\[") &&
					   !text.contains(u"\\\\]")
					 ? 3
					 : 0;
		case '<':
			if (const int kind = wanted.renderHtml ? htmlBegins(line) : 0;
				kind && !htmlEnds(kind, line))
				return htmlState + kind;
			return 0;
		default:
			return 0;
	}
}
bool mathMark(QStringView line)
{
	const auto text = line.trimmed();
	return text == u"$$" || text == u"\\[" || text == u"\\]" ||
		   text == u"\\\\[" || text == u"\\\\]";
}

QList<Diagram> diagrams(const QString& text, int limit)
{
	QList<Diagram> result;
	static const QRegularExpression names(
	  "mermaid|flowchart|sequence|plantuml|vega-lite",
	  QRegularExpression::CaseInsensitiveOption);
	if (!text.contains(names))
		return result;
	const auto lines = text.split('\n');
	int state = 0, start = -1;
	for (int i = int(frontMatter(text));
		 i < lines.size() && result.size() < limit;
		 ++i)
	{
		const auto& line = lines.at(i);
		const auto match = fenceAt(line);
		const int next = nextState(state, line, match);
		if (!state && next > 4 && !diagramKind(match.capturedView(2)).isEmpty())
			start = i;
		if (start >= 0 && !next)
		{
			auto source = lines.mid(start + 1, i - start - 1).join('\n');
			if (!source.trimmed().isEmpty())
			{
				auto drawn = diagramSource(
				  marker.match(lines.at(start)).capturedView(2), source);
				result.append({ start,
								i,
								std::move(drawn.source),
								false,
								std::move(drawn.kind),
								std::move(drawn.error) });
			}
			start = -1;
		}
		state = next;
	}
	return result;
}
QList<Diagram> formulas(const QString& text, int limit)
{
	QList<Diagram> result;
	if (!text.contains("$$") && !text.contains("math") &&
		!text.contains("\\["))
		return result;
	const auto lines = QStringView(text).split('\n');
	int state = 0;
	qsizetype start = -1;
	for (auto i = frontMatter(text); i < lines.size() && result.size() < limit;
		 ++i)
	{
		const auto line = lines.at(i);
		const auto match = fenceAt(line);
		const int next = nextState(state, line, match);
		if (!state &&
			(mathState(next) ||
			 (next > 4 && preferences().mathGfm && match.hasMatch() &&
			  match.capturedView(2).trimmed() == u"math")))
			start = i;
		if (start >= 0 && !next)
		{
			QStringList body;
			// The text of a formula may begin and end beside its marks.
			const auto end = line.trimmed();
			const int mark = state == 2 || state == 3 ? state : 0;
			if (mark)
				body.append(lines.at(start).trimmed().sliced(mark).toString());
			for (auto k = start + 1; k < i; ++k)
				body.append(lines.at(k).toString());
			if (mark)
				body.append(end.chopped(qMin(end.size(), mark)).toString());
			auto source = body.join('\n');
			if (!source.trimmed().isEmpty() && (!mark || !end.isEmpty()))
				result.append({ int(start), int(i), std::move(source), true });
			start = -1;
		}
		state = next;
	}
	return result;
}
QList<qsizetype> cellDelimiters(const QString& line)
{
	const auto trimmed = QStringView(line).trimmed();
	if (trimmed.size() < 2 || !trimmed.startsWith('|') ||
		!trimmed.endsWith('|'))
		return {};
	QList<qsizetype> edges;
	for (auto i = line.indexOf('|'); i >= 0; i = line.indexOf('|', i + 1))
	{
		auto before = i;
		while (before > 0 && line.at(before - 1) == '\\')
			--before;
		if ((i - before) % 2)
			continue;
		if (edges.size() > maxTableColumns)
			return {};
		edges.append(i);
	}
	if (edges.size() < 2 || edges.last() != line.lastIndexOf('|'))
		return {};
	return edges;
}
bool tableLine(const QString& line)
{
	return !cellDelimiters(line).isEmpty();
}
QStringList cells(const QString& line)
{
	const auto edges = cellDelimiters(line);
	QStringList values;
	for (qsizetype i = 1; i < edges.size(); ++i)
	{
		const auto start = edges.at(i - 1) + 1;
		values.append(line.sliced(start, edges.at(i) - start).trimmed());
	}
	return values;
}
QString row(const QStringList& content)
{
	return "| " + content.join(" | ") + " |";
}
QString plain(QString text)
{
	static const QRegularExpression marks(R"((?:\*\*|__|~~|==|`|</?u>|\$))");
	static const QRegularExpression emphasis(
	  R"((?<!\w)[*_](?!\s)([^*_\n]+)(?<!\s)[*_](?!\w))");
	text.replace(links, "\\2");
	text.remove(marks);
	text.replace(emphasis, "\\1");
	return text;
}
QString slug(QString text)
{
	static const QRegularExpression removed(R"([^\p{L}\p{N}\s_-])");
	return plain(text).trimmed().toLower().remove(removed).replace(' ', '-');
}
qsizetype frontMatter(const QString& source)
{
	const QStringView text(source);
	auto end = text.indexOf('\n');
	if (end < 0)
		return 0;
	const auto opening = text.first(end).trimmed();
	const bool json = opening == u"{";
	if (!json && opening != u"---" && opening != u"+++" && opening != u";;;")
		return 0;
	// A document may also begin with a rule. Require something that looks like
	// metadata before hiding text from the reader.
	static const QRegularExpression key(R"(^\s*["']?[\w.\- ]+["']?\s*[:=])");
	constexpr int maxLines = 2000;
	bool found = false;
	for (int line = 1; line < maxLines && end >= 0; ++line)
	{
		const auto start = end + 1;
		end = text.indexOf('\n', start);
		const auto content =
		  text.sliced(start, (end < 0 ? text.size() : end) - start);
		const auto token = content.trimmed();
		if (line == 1 && token.isEmpty())
			return 0;
		if (json ? content == u"}"
				 : token == opening || (opening == u"---" && token == u"..."))
		{
			if (json)
				found = QJsonDocument::fromJson(
						  text.first(start + content.size()).toUtf8())
						  .isObject();
			return found ? line + 1 : 0;
		}
		found = found || key.matchView(content).hasMatch();
	}
	return 0;
}
const QList<Alert>& alerts()
{
	static const QList<Alert> all{
		{ "note", QT_TRANSLATE_NOOP3("", "Note", "alert"), 0x3b82c4 },
		{ "tip", QT_TRANSLATE_NOOP3("", "Tip", "alert"), 0x3f9a5b },
		{ "important", QT_TRANSLATE_NOOP3("", "Important", "alert"), 0x8a63d2 },
		{ "warning", QT_TRANSLATE_NOOP3("", "Warning", "alert"), 0xb7791f },
		{ "caution", QT_TRANSLATE_NOOP3("", "Caution", "alert"), 0xd14343 }
	};
	return all;
}
const Alert* alert(QStringView name)
{
	for (const auto& entry : alerts())
		if (name.compare(entry.name, Qt::CaseInsensitive) == 0)
			return &entry;
	return nullptr;
}
QString headingText(QString text)
{
	static const QRegularExpression closing(R"((?:^|[ \t]+)#+[ \t]*$)");
	static const QRegularExpression tag(
	  R"(</?(?:a|b|big|br|code|del|em|i|img|ins|kbd|mark|s|small|span|strong|sub|sup|u)(?:\s[^<>]*+)?/?>)");
	if (text.contains('<'))
		text.remove(tag);
	return plain(text.remove(closing).trimmed());
}
int underlined(QStringView line, QStringView next)
{
	static const QRegularExpression underline(R"(^ {0,3}(=+|-+)[ \t]*$)");
	const auto match = underline.matchView(next);
	if (!match.hasMatch() || line.trimmed().isEmpty() ||
		line.startsWith(u"    ") || line.startsWith('\t') ||
		line.trimmed().startsWith('|') || header.matchView(line).hasMatch() ||
		list.matchView(line).hasMatch() || rule.matchView(line).hasMatch() ||
		underline.matchView(line).hasMatch() || line.startsWith(u"!["))
		return 0;
	return match.capturedView(1).startsWith('=') ? 1 : 2;
}
QList<Heading> outline(const QString& source)
{
	QList<Heading> result;
	int position = 0;
	int state = 0;
	const auto lines = QStringView(source).split('\n');
	const auto first = frontMatter(source);
	for (qsizetype i = 0; i < lines.size(); ++i)
	{
		const auto line = lines.at(i);
		const int start =
		  std::exchange(position, position + int(line.size()) + 1);
		if (i < first)
			continue;
		const int previous = state;
		state = nextState(state, line, fenceAt(line));
		if (state || previous)
			continue;
		if (line.startsWith('#'))
		{
			const auto h = header.matchView(line);
			if (!h.hasMatch())
				continue;
			const auto text = headingText(h.captured(2));
			if (!text.isEmpty())
				result.append({ int(h.capturedLength(1)), start, text });
		}
		else if (i + 1 < lines.size() &&
				 (i == first || lines.at(i - 1).trimmed().isEmpty() ||
				  lines.at(i - 1).startsWith('#')))
		{
			if (const int depth = underlined(line, lines.at(i + 1)))
				result.append({ depth, start, headingText(line.toString()) });
		}
	}
	return result;
}
Counts count(const QString& source, bool crlf, bool finalNewline)
{
	Counts stats;
	const int extra = int(finalNewline && !source.endsWith('\n'));
	const int breaks = int(source.count('\n')) + extra;
	stats.lines = breaks + 1;
	stats.characters = int(source.size()) + extra + (crlf ? breaks : 0);
	if (source.isEmpty())
		return stats;
	static const QRegularExpression starts(
	  R"((?m)^\s{0,3}(?:#{1,6}\s+|[-*+]\s+(?:\[[xX ]\]\s+)?|>\s*|\d+[.)]\s+))");
	QString shown = plain(QString(source).remove(starts));
	bool word = false;
	for (auto c : shown)
	{
		const auto n = c.unicode();
		if ((n >= 0x3040 && n <= 0xabff) || (n >= 0xd7a4 && n <= 0xfaff))
		{
			++stats.words;
			word = false;
		}
		else if (c.isSpace() || (n >= 0x3000 && n <= 0x303f) ||
				 (n >= 33 && n <= 44) || n == 46 || (n >= 58 && n <= 64) ||
				 (n >= 91 && n <= 96) || (n >= 123 && n <= 126))
			word = false;
		else if (!word && n != 45 && n != 47)
		{
			++stats.words;
			word = true;
		}
	}
	return stats;
}
bool isContents(const QString& line)
{
	return line.trimmed().compare("[toc]", Qt::CaseInsensitive) == 0;
}
QString mathText(QString input)
{
	if (input.size() > 2048)
		return input;
	static const QList<std::pair<QString, QString>> symbols{
		{ "alpha", "α" },	   { "beta", "β" },	   { "gamma", "γ" },
		{ "delta", "δ" },	   { "epsilon", "ε" }, { "theta", "θ" },
		{ "lambda", "λ" },	   { "mu", "μ" },	   { "pi", "π" },
		{ "rho", "ρ" },		   { "sigma", "σ" },   { "omega", "ω" },
		{ "Delta", "Δ" },	   { "Sigma", "Σ" },   { "Omega", "Ω" },
		{ "times", "×" },	   { "cdot", "·" },	   { "sum", "∑" },
		{ "int", "∫" },		   { "infty", "∞" },   { "pm", "±" },
		{ "rightarrow", "→" }, { "approx", "≈" },  { "neq", "≠" },
		{ "geq", "≥" },		   { "leq", "≤" },	   { "sqrt", "√" },
		{ "partial", "∂" },	   { "nabla", "∇" }
	};
	static const QRegularExpression fraction(
	  R"(\\frac\{([^{}]+)\}\{([^{}]+)\})");
	static const QRegularExpression root(R"(\\sqrt\{([^{}]+)\})");
	if (input.contains('\\'))
	{
		input.replace(fraction, "(\\1)⁄(\\2)");
		input.replace(root, "√(\\1)");
	}
	if (input.contains('\\'))
		for (const auto& [key, value] : symbols)
			input.replace("\\" + key, value);
	static const QString normal = "0123456789+-=()";
	static const QString super = "⁰¹²³⁴⁵⁶⁷⁸⁹⁺⁻⁼⁽⁾";
	static const QString sub = "₀₁₂₃₄₅₆₇₈₉₊₋₌₍₎";
	static const QRegularExpression exponent(
	  R"(([\^_])(?:\{([0-9+=()\-]+)\}|([0-9])))");
	QString result;
	auto matches = exponent.globalMatch(input);
	qsizetype start = 0;
	while (matches.hasNext())
	{
		const auto m = matches.next();
		result += input.sliced(start, m.capturedStart() - start);
		const auto& alphabet = m.captured(1) == "^" ? super : sub;
		const auto token = m.captured(2) + m.captured(3);
		for (const auto c : token)
		{
			const auto idx = normal.indexOf(c);
			if (idx >= 0 && idx < alphabet.size())
				result += alphabet.at(idx);
		}
		start = m.capturedEnd();
	}
	result += input.sliced(start);
	return result;
}
QString example()
{
	return QStringLiteral(R"(# The Coastal Trail

![Coastal headlands at sunrise](coastal-trail.png)

## Route overview

The path from **North Bay** to **Beacon Point** follows the water for eight kilometers. Start at the old ferry landing and take the *lower trail* past the dunes.

> Leave before sunrise to catch the first light on the cliffs.

## Packing list

- [x] Water and a light lunch
- [x] Trail map and compass
- [ ] Camera and spare batteries
- [ ] Windproof jacket

## Waypoints

| Stop | Distance | Notes |
| --- | --- | --- |
| North Bay | 0 km | Ferry landing |
| The dunes | 3 km | Follow the blue markers |
| Beacon Point | 8 km | Lighthouse overlook |

## Field notes

At the bend above the cove, the lighthouse comes into view. A pair of terns circles the rocks below.

### On the way back

Take the ridge path to the trailhead. See the [packing list](#packing-list) before heading out again.
)");
}
} // namespace md
QMarginsF PdfSettings::marginsPt() const
{
	if (!marginsMm)
		return { 36, 45, 36, 45 };
	return *marginsMm * (595.0 / 210.0);
}
QPageSize PdfSettings::pageSize() const
{
	if (!paperMm)
		return QPageSize(paper);
	const QSizeF points(paperMm->width() * 595 / 210,
						paperMm->height() * 842 / 297);
	return QPageSize(points, QPageSize::Point, {}, QPageSize::ExactMatch);
}
bool PdfSettings::apply(QPagedPaintDevice& device) const
{
	return device.setPageSize(pageSize()) &&
		   device.setPageOrientation(landscape ? QPageLayout::Landscape
											   : QPageLayout::Portrait) &&
		   device.setPageMargins(marginsPt(), QPageLayout::Point);
}
PrintDocument::PrintDocument(QObject* parent, const QPagedPaintDevice* device)
  : QTextDocument(parent)
{
	setDocumentMargin(0);
	// Paginate explicitly. Otherwise QTextDocument adds its own inset and page
	// numbers.
	if (device)
		setPageSize(device->pageLayout().paintRectPixels(96).size());
}
QSize PrintDocument::imageBounds() const
{
	const QSize limit(610, 850);
	if (!pageSize().isValid())
		return limit;
	return limit.boundedTo(
	  (pageSize().toSize() - QSize(0, 24)).expandedTo(QSize(1, 1)));
}
QVariant PrintDocument::loadResource(int, const QUrl&)
{
	return {};
}
