#pragma once
#include "translation.h"
#include <QColor>
#include <QFile>
#include <QFont>
#include <QHash>
#include <QPagedPaintDevice>
#include <QRegularExpression>
#include <QTextDocument>
#include <functional>
#include <optional>
#include <variant>

struct Theme
{
	QString name;
	QString family;
	QColor paper, sidebar, ink, muted, link, rule, border, stripe, accent,
	  active, selected;
	// Colors for source code. Without them the usual ones are used.
	QColor keyword{}, string{}, number{}, type{}, meta{}, added{}, removed{};
	[[nodiscard]] QFont font(qreal pixels = 16, bool mono = false) const;
};
const QList<Theme>& themes();
double restoredZoom(double factor, int legacyIndex);
double nextZoom(double factor, int direction);
struct Heading
{
	int depth;
	int position;
	QString text;
};
struct Counts
{
	int words{};
	int characters{};
	int lines{};
	static constexpr int defaultSpeed = 382;
	[[nodiscard]] int minutes(int speed = defaultSpeed) const
	{
		return qRound(double(words) /
					  (speed >= 1 && speed <= 999 ? speed : defaultSpeed));
	}
};
enum class LineEnding
{
	Unix,
	Windows,
	Return,
	Line,
	Paragraph
};
struct TextFile
{
	// Western is Windows-1252, a superset of Latin-1. Every byte sequence is
	// valid in it, so a file that is not Unicode is saved back unchanged.
	enum Encoding
	{
		Utf8,
		Utf16Little,
		Utf16Big,
		Western,
		// Any other one. The codec has its name.
		Named
	};
	static constexpr qsizetype maxBytes = 8 * 1024 * 1024;
	static constexpr qsizetype maxLineBreaks = 250000;
	QString text;
	bool crlf = false;
	bool bom = false;
	QByteArray original;
	bool finalNewline = false;
	Encoding encoding = Utf8;
	// Lines whose ending differs from the usual one in a mixed file.
	QHash<int, LineEnding> endings{};
	QString codec{};
	[[nodiscard]] LineEnding usualEnding() const
	{
		return crlf ? LineEnding::Windows : LineEnding::Unix;
	}
	[[nodiscard]] QByteArray encoded() const;
	// Whether the encoding has every character in the text.
	[[nodiscard]] bool encodable() const;
};
struct Failure
{
	QString reason;
};
using FileResult = std::variant<TextFile, Failure>;
// Without the name of an encoding it is found out from the contents.
[[nodiscard]] FileResult readNote(const QString& path,
								  const QString& encoding = {});
// Reads a file again that was open in some encoding. Another one counts only
// when the file is Unicode now or does not fit anymore.
[[nodiscard]] FileResult readAgain(const QString& path, const TextFile& before);
// Replaces a file in one step. Without permissions it keeps those it has.
[[nodiscard]] std::optional<Failure> writeBytes(
  const QString& path,
  const QByteArray& bytes,
  std::optional<QFile::Permissions> access = {});
namespace md
{
inline const QRegularExpression header(R"(^(#{1,6})[ \t]+(.*)$)");
// The marks before the text of a list item or quote. The groups are what comes
// before the innermost mark, with the marks around it, then the innermost mark,
// the space after it and a check box. The preferences decide what is a mark.
struct ListPattern
{
	[[nodiscard]] static const QRegularExpression& pattern();
	[[nodiscard]] QRegularExpressionMatch match(const QString& line) const
	{
		return pattern().match(line);
	}
	[[nodiscard]] QRegularExpressionMatch matchView(QStringView line) const
	{
		return pattern().matchView(line);
	}
};
inline constexpr ListPattern list;
inline const QRegularExpression task(
  R"(^(\s*(?:>[ \t]*)*[-+*]\s+\[)([ xX])\](?:\s+|$))");
inline const QRegularExpression imageLine(
  R"(^\s*(!\[[^\]]*+\](?:\((?:[^()]++|\([^()]*+\))++\)|\[[^\]\[]*+\])?+)\s*$)");
inline const QRegularExpression links(
  R"((!?)\[([^\]\n]*+)\]\(((?:[^()\n]++|\([^()\n]*+\))++)\))");
inline const QRegularExpression rule(R"(^\s*(?:-{3,}|\*{3,}|_{3,})\s*$)");
inline const QRegularExpression divider(
  R"(^\s*\|?(?:\s*:?-+:?\s*\|)+\s*:?-*:?\s*$)");
inline const QRegularExpression marker(
  R"(^\s{0,3}(`{3,}(?=[^`]*$)|~{3,})(.*)$)");
inline const QRegularExpression urlToken(R"(^[a-zA-Z][\w+.-]*:)");
// Block states 0 and 4 are prose and math, 2 and 3 are math after \[ and \\[.
// Fences encode length and delimiter in these bits. The highlighter keeps the
// language and its state above them.
inline constexpr int fenceBits = 0xfff;
// The states above this one are HTML blocks. The rest is what ends the block.
inline constexpr int htmlState = fenceBits - 7;
// Prose in a quote between >>> lines. Other states there have the bit.
inline constexpr int quotedProse = -2;
inline constexpr int quotedBit = 1 << 24;
inline bool quoted(int state)
{
	return state == quotedProse || (state > 0 && state & quotedBit);
}
inline int lineState(int state)
{
	return state > 0 ? state & fenceBits : 0;
}
// Inside fenced code.
inline bool fenceState(int state)
{
	return lineState(state) > 4 && lineState(state) <= htmlState;
}
inline bool mathState(int state)
{
	return lineState(state) > 1 && lineState(state) < 5;
}
// A line with only the mark that begins or ends a formula.
bool mathMark(QStringView line);
// The begin or end of a fence. Most lines need no search.
QRegularExpressionMatch fenceAt(QStringView line);
int nextState(int previous,
			  QStringView line,
			  const QRegularExpressionMatch& markerMatch);
inline constexpr int maxDiagrams = 32;
struct Diagram
{
	int first, last;
	QString source;
	bool math = false;
	// The language of the fence, and why its source cannot be drawn.
	QString kind = {};
	QString error = {};
	bool operator==(const Diagram&) const = default;
	bool html = false;
};
QList<Diagram> diagrams(const QString& text, int limit);
// Formulas between $$ or \[ and \] lines or in a math fence.
inline constexpr int maxFormulas = 1000;
QList<Diagram> formulas(const QString& text, int limit);
using DiagramHtml = std::function<QString(const QString&)>;
inline constexpr int maxTableColumns = 64;
QList<qsizetype> cellDelimiters(const QString& line);
bool tableLine(const QString& line);
QStringList cells(const QString& line);
QString row(const QStringList& content);
QString plain(QString text);
QString slug(QString text);
QList<Heading> outline(const QString& source);
Counts count(const QString& source,
			 bool crlf = false,
			 bool finalNewline = false);
struct Details
{
	// Runs of lines between blank ones. A code block is one.
	int paragraphs = 0;
	// Characters that are not spaces or line breaks.
	int solid = 0;
};
Details details(const QString& source);
// Number of lines that hold YAML, TOML or JSON metadata at the top of a note.
qsizetype frontMatter(const QString& source);
// Level of a heading that is underlined with = or -, or 0.
int underlined(QStringView line, QStringView next);
QString headingText(QString text);
struct Alert
{
	QString name;
	Marked title;
	QColor color;
};
const QList<Alert>& alerts();
const Alert* alert(QStringView name);
// Names and symbols in the order of the bundled list.
const QList<std::pair<QString, QString>>& emojis();
QString emoji(QStringView name);
QString withEmoji(const QString& text);
enum class Inline
{
	Link,
	Address,
	Footnote,
	Code,
	Strong,
	Emphasis,
	StrongEmphasis,
	Underline,
	Strike,
	Mark,
	Superscript,
	Subscript,
	Emoji,
	Math,
	Escape,
	Image,
	Inserted,
	Deleted,
	// HTML with a style, which is in the target.
	Styled
};
struct InlineToken
{
	Inline kind;
	int start, length;
	// Lengths of the markup before and after the visible text.
	int left, right;
	// The address, footnote label, emoji or formula.
	QString target;
	// A formula that takes its own line in TeX.
	bool display = false;
	// Of an image, in pixels, or 0.
	int width = 0;
};
// Where inline Markdown begins, after the marker of a heading, list or label.
int inlineStart(const QString& line);
// Tokens by position, each before the ones inside it. The text may have several
// lines of one paragraph.
QList<InlineToken> inlineTokens(const QString& text,
								int from,
								const QHash<QString, QString>& references);
// Addresses by label from lines such as [label]: address.
QHash<QString, QString> references(const QString& source);
// A color from a style attribute, or an invalid one.
QColor styleColor(QStringView style, const QString& property);
QString referenceLabel(QStringView text);
// The address of a link without its title and angle brackets.
QString address(QStringView destination);
// An address as it is written in a link, in angle brackets when it needs them.
QString linkTarget(const QString& address);
// Repeated headings get the suffixes that GitHub uses.
class Anchors
{
  public:
	QString next(const QString& title);

  private:
	QHash<QString, int> used;
};
std::optional<QString> safeLink(const QString& address);
enum class ImageKind
{
	Local,
	Remote,
	Blocked
};
ImageKind imageKind(const QString& source);
QString inlineHtml(const QString& source);
QString mathText(QString input);
bool isContents(const QString& line);
enum class Layout
{
	Web,
	Print
};
struct HtmlOptions
{
	// Added after the theme in a styled document.
	QString css;
	// Returns the address to use for an image in the exported document.
	std::function<QString(const QString& source)> image;
	// Returns markup for a formula, or nothing to fall back to plain symbols.
	std::function<QString(const QString& tex, bool display)> math;
	// Returns the size of an <img> tag with these attributes, for a page that
	// cannot shrink pictures itself. Browsers can.
	std::function<QSize(const QString& source,
						const QString& width,
						const QString& height)>
	  imageBox;
	QString title{};
	bool frontMatter = false;
	bool headingNumbers = false;
	// Adds a table of contents, or changes the one the note has.
	bool contents = false;
	QString contentsTitle{};
	int contentsDepth = 6;
};
QString html(const QString& source,
			 const Theme& theme,
			 bool styled,
			 const DiagramHtml& diagram = {},
			 Layout layout = Layout::Web,
			 const HtmlOptions& options = {});
QString example();
} // namespace md
struct PdfSettings
{
	std::optional<QSizeF> paperMm;
	QPageSize::PageSizeId paper = QPageSize::A4;
	bool landscape = false;
	std::optional<QMarginsF> marginsMm;
	[[nodiscard]] QMarginsF marginsPt() const;
	[[nodiscard]] QPageSize pageSize() const;
	[[nodiscard]] bool apply(QPagedPaintDevice& device) const;
};
class PrintDocument final : public QTextDocument
{
  public:
	explicit PrintDocument(QObject* parent,
						   const QPagedPaintDevice* device = nullptr);
	[[nodiscard]] QSize imageBounds() const;

  protected:
	QVariant loadResource(int type, const QUrl& url) override;
};
