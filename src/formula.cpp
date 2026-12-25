#include "formula.h"
#include "chemistry.h"
#include "texsymbols.h"
#include <QCache>
#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QPainter>
#include <QRawFont>
#include <QRegularExpression>
#include <QSet>
#include <QTransform>
#include <algorithm>
#include <array>
#include <optional>
#include <utility>

using namespace Qt::StringLiterals;

namespace
{
using math::em;
using math::Layer;
using tex::Class;
using tex::Face;

constexpr int maxLength = 8000;
constexpr int maxNesting = 60;
constexpr int maxCells = 2000;
// Macros can make a short formula long.
constexpr int maxExpansions = 10000;
constexpr int maxTokens = 100000;
constexpr int maxAtoms = 20000;
constexpr double axis = 250;
constexpr double rule = 40;
constexpr double xHeight = 431;

const QRawFont& font(Face face)
{
	static const auto all = []
	{
		static const std::array names{
			"Main-Regular",	   "Main-Bold",			"Math-Italic",
			"AMS-Regular",	   "Size1-Regular",		"Size2-Regular",
			"Size3-Regular",   "Size4-Regular",		"Caligraphic-Regular",
			"Fraktur-Regular", "SansSerif-Regular", "Typewriter-Regular"
		};
		std::array<QRawFont, names.size()> fonts;
		for (size_t i = 0; i < names.size(); ++i)
		{
			QFile file(QStringLiteral(":/third_party/katex-fonts/KaTeX_%1.ttf")
						 .arg(names.at(i)));
			if (file.open(QIODevice::ReadOnly))
				fonts[i].loadFromData(
				  file.readAll(), em, QFont::PreferNoHinting);
		}
		return fonts;
	}();
	return all.at(size_t(face));
}

struct Box
{
	QList<Layer> layers;
	double width = 0, ascent = 0, descent = 0;
	Class kind = Class::Ordinary;
	// The class of what a group in braces holds.
	Class core = Class::Ordinary;
	// Scripts sit above and below, as for a sum in display style.
	bool limits = false;
	// How far a slanted glyph reaches past its width, and how much of the
	// width makes room for that.
	double slant = 0, leaning = 0;
	// Accents move this much to the right over a slanted letter.
	double skew = 0;
	// The size and style that decide the space before it in a line.
	double unit = 1;
	bool tight = false;
	[[nodiscard]] double height() const { return ascent + descent; }
	void add(const QPainterPath& path, const QColor& color = {})
	{
		if (path.isEmpty())
			return;
		if (layers.isEmpty() || layers.constLast().color != color)
			layers.append({ {}, color });
		auto& target = layers.last().path;
		target.addPath(path);
		target.setFillRule(Qt::WindingFill);
	}
	[[nodiscard]] QRectF bounds() const
	{
		QRectF all;
		for (const auto& layer : layers)
			all |= layer.path.boundingRect();
		return all;
	}
};
enum Style
{
	Display,
	Text,
	Script,
	Tiny
};
double scaleOf(Style style)
{
	return style <= Text ? 1 : style == Script ? 0.7 : 0.5;
}
Style smaller(Style style)
{
	return style <= Text ? Script : Tiny;
}
// How a letter is drawn. The fonts have no bold or slanted cut for every
// alphabet, so those are made from the regular one.
struct Look
{
	Face face = Face::Main;
	bool heavy = false;
	bool slanted = false;
};

struct Failure
{
	QString reason;
};

void place(Box& target, const Box& part, double x, double y)
{
	for (const auto& layer : part.layers)
		target.add(layer.path.translated(x, y), layer.color);
	target.ascent = std::max(target.ascent, part.ascent - y);
	target.descent = std::max(target.descent, part.descent + y);
}
// Outlines run counterclockwise here. Overlapping parts must agree, or they
// would cut holes into each other.
void addBar(QPainterPath& path, double x, double y, double w, double h)
{
	path.moveTo(x, y);
	path.lineTo(x, y + h);
	path.lineTo(x + w, y + h);
	path.lineTo(x + w, y);
	path.closeSubpath();
}
QPainterPath bar(double x, double y, double w, double h)
{
	QPainterPath path;
	addBar(path, x, y, w, h);
	return path;
}
// A straight line between two points, the first one on the left.
QPainterPath line(QPointF from, QPointF to, double thick)
{
	const auto along = to - from;
	const double length = std::hypot(along.x(), along.y());
	if (length <= 0)
		return {};
	const QPointF across(-along.y() / length * thick / 2,
						 along.x() / length * thick / 2);
	QPainterPath path(from - across);
	path.lineTo(from + across);
	path.lineTo(to + across);
	path.lineTo(to - across);
	path.closeSubpath();
	return path;
}
Box scaled(const Box& box, double x, double y)
{
	auto result = box;
	const auto change = QTransform::fromScale(x, y);
	for (auto& layer : result.layers)
	{
		layer.path = change.map(layer.path);
		layer.path.setFillRule(Qt::WindingFill);
	}
	result.width *= x;
	result.slant *= x;
	result.leaning *= x;
	result.skew *= x;
	result.ascent *= y;
	result.descent *= y;
	return result;
}
// Flips or rotates outlines and keeps the direction in which they run.
QPainterPath turned(const QPainterPath& path, const QTransform& change)
{
	auto result = change.map(path);
	if (change.determinant() < 0)
		result = result.toReversed();
	result.setFillRule(Qt::WindingFill);
	return result;
}
// Lengthens a glyph by moving what lies past its straight middle.
QPainterPath pulled(QPainterPath path, double by, bool vertical)
{
	const auto middle = path.boundingRect().center();
	for (int i = 0; i < path.elementCount(); ++i)
	{
		const auto element = path.elementAt(i);
		if (vertical && element.y > middle.y())
			path.setElementPositionAt(i, element.x, element.y + by);
		else if (!vertical && element.x > middle.x())
			path.setElementPositionAt(i, element.x + by, element.y);
	}
	return path;
}
// The outlines of the fonts do not all run in the same direction.
QPainterPath counterclockwise(const QPainterPath& path)
{
	double area = 0;
	QPointF start, last;
	const auto step = [&](QPointF to)
	{
		area += last.x() * to.y() - to.x() * last.y();
		last = to;
	};
	for (int i = 0; i < path.elementCount(); ++i)
	{
		const auto element = path.elementAt(i);
		if (element.type != QPainterPath::MoveToElement)
		{
			step(element);
			continue;
		}
		step(start);
		start = last = element;
	}
	step(start);
	return area > 0 ? path.toReversed() : path;
}
struct Outline
{
	QPainterPath path;
	double width = 0;
};
// The glyph of a font, or nothing if the font lacks it.
const Outline* outlineOf(char32_t code, Face face)
{
	static QHash<std::pair<int, char32_t>, std::optional<Outline>> all;
	const std::pair key(int(face), code);
	auto found = all.constFind(key);
	if (found == all.cend())
	{
		const auto& raw = font(face);
		std::optional<Outline> outline;
		if (!raw.isValid() || !raw.supportsCharacter(code))
			return nullptr;
		const auto index =
		  raw.glyphIndexesForString(QString::fromUcs4(&code, 1));
		if (!index.isEmpty() && index.first())
			outline = { counterclockwise(raw.pathForGlyph(index.first())),
						raw.advancesForGlyphIndexes(index).first().x() };
		found = all.insert(key, outline);
	}
	return *found ? &**found : nullptr;
}
Box glyph(char32_t code, Look look)
{
	Box box;
	QPainterPath path;
	const auto fit = [&](Face candidate)
	{
		const auto* outline = outlineOf(code, candidate);
		if (!outline)
			return false;
		path = outline->path;
		box.width = outline->width;
		return true;
	};
	if (!fit(look.face) && !fit(Face::Main) && !fit(Face::Italic) &&
		!fit(Face::Symbols) && !fit(Face::Size1))
	{
		// Letters such as д are not in the math fonts.
		QFont fallback;
		fallback.setPixelSize(int(em));
		const auto text = QString::fromUcs4(&code, 1);
		path.addText(0, 0, fallback, text);
		path = counterclockwise(path);
		box.width = QFontMetricsF(fallback).horizontalAdvance(text);
	}
	if (look.slanted)
		path = QTransform().shear(-0.21, 0).map(path);
	if (look.heavy)
	{
		const auto thin = path;
		path.addPath(thin.translated(18, 0));
		path.addPath(thin.translated(36, 0));
		box.width += 36;
	}
	const auto bounds = path.boundingRect();
	box.ascent = std::max(0.0, -bounds.top());
	box.descent = std::max(0.0, bounds.bottom());
	box.slant = std::max(0.0, bounds.right() - box.width);
	box.add(path);
	return box;
}
Box glyph(char32_t code, Face face)
{
	return glyph(code, Look{ face });
}
// Where the top of a slanted letter is, to the right of its center.
double skewOf(char32_t code)
{
	static const auto all = []
	{
		QHash<char32_t, double> table;
		const std::pair<const char*, double> groups[]{
			{ "h", -28 },
			{ "LUguvxΥαμντ", 28 },
			{ "cersyzoDHKδηιχ", 56 },
			{ "BCEFGMNOPQRSTZjlpqtwΓΘΣΦβεζθρφϑϕΞΠΩ", 83 },
			{ "IξψΨ", 111 },
			{ "A", 139 },
			{ "JdfΔΛ", 167 }
		};
		for (const auto& [letters, amount] : groups)
			for (const auto letter : QString::fromUtf8(letters).toUcs4())
				table.insert(letter, amount);
		return table;
	}();
	return all.value(code);
}

const QSet<QString>& stackedOperators()
{
	static const QSet<QString> all{ "det", "gcd", "inf", "lim",
									"max", "min", "Pr",	 "sup" };
	return all;
}
const QSet<QString>& uprightOperators()
{
	static const QSet<QString> all{
		"arccos", "arcsin", "arctan", "arg",   "cos",	"cosh", "cot",
		"coth",	  "csc",	"deg",	  "dim",   "exp",	"hom",	"ker",
		"lg",	  "ln",		"log",	  "sec",   "sin",	"sinh", "tan",
		"tanh",	  "cosec",	"cotg",	  "ctg",   "cth",	"ch",	"sh",
		"tg",	  "th",		"arctg",  "arcctg"
	};
	return all;
}
double spaceBetween(Class left, Class right, bool tight)
{
	// Rows and columns follow the order of Class. 1 is thin, 2 medium and 3
	// thick. A minus sign marks space that scripts leave out.
	static constexpr int table[8][8]{
		{ 0, 1, -2, -3, 0, 0, 0, -1 },	   { 1, 1, 0, -3, 0, 0, 0, -1 },
		{ -2, -2, 0, 0, -2, 0, 0, -2 },	   { -3, -3, 0, 0, -3, 0, 0, -3 },
		{ 0, 0, 0, 0, 0, 0, 0, 0 },		   { 0, 1, -2, -3, 0, 0, 0, -1 },
		{ -1, -1, 0, -1, -1, -1, -1, -1 }, { -1, 1, -2, -3, -1, 0, -1, -1 }
	};
	if (left == Class::Space || right == Class::Space)
		return 0;
	const int entry = table[int(left)][int(right)];
	if (entry < 0 && tight)
		return 0;
	static constexpr double widths[]{ 0, em / 6, em * 4 / 18, em * 5 / 18 };
	return widths[std::abs(entry)];
}

// Joins the pieces of a tall delimiter. The gaps are filled with the profile
// of the extension piece.
QPainterPath assembled(char32_t top,
					   char32_t middle,
					   char32_t bottom,
					   char32_t extension,
					   double wanted)
{
	const auto outline = [](char32_t code)
	{ return glyph(code, Face::Size4).layers.value(0).path; };
	auto head = outline(top), foot = outline(bottom);
	auto waist = middle ? outline(middle) : QPainterPath{};
	const auto profile = outline(extension).boundingRect();
	const double total = std::max(wanted,
								  head.boundingRect().height() +
									foot.boundingRect().height() +
									waist.boundingRect().height());
	head.translate(0, -total / 2 - head.boundingRect().top());
	foot.translate(0, total / 2 - foot.boundingRect().bottom());
	if (middle)
		waist.translate(0, -waist.boundingRect().center().y());
	QPainterPath path = head;
	path.addPath(foot);
	path.addPath(waist);
	const auto fill = [&](double from, double to)
	{
		if (to > from)
			addBar(
			  path, profile.left(), from - 10, profile.width(), to - from + 20);
	};
	const double start = head.boundingRect().bottom();
	const double end = foot.boundingRect().top();
	fill(start, middle ? waist.boundingRect().top() : end);
	if (middle)
		fill(waist.boundingRect().bottom(), end);
	return path;
}
struct Pieces
{
	char32_t top, middle, bottom, extension;
};
const Pieces* piecesOf(char32_t code)
{
	static const QHash<char32_t, Pieces> all{
		{ U'(', { U'⎛', 0, U'⎝', U'⎜' } },
		{ U')', { U'⎞', 0, U'⎠', U'⎟' } },
		{ U'{', { U'⎧', U'⎨', U'⎩', U'⎪' } },
		{ U'}', { U'⎫', U'⎬', U'⎭', U'⎪' } },
		{ U'⟮', { U'⎧', 0, U'⎩', U'⎪' } },
		{ U'⟯', { U'⎫', 0, U'⎭', U'⎪' } },
		{ U'⎰', { U'⎧', 0, U'⎭', U'⎪' } },
		{ U'⎱', { U'⎫', 0, U'⎩', U'⎪' } }
	};
	const auto found = all.constFind(code);
	return found == all.cend() ? nullptr : &*found;
}

// Takes a height for normal text size. The result is centered on the axis.
Box delimiter(char32_t code, double wanted)
{
	Box box;
	if (code == U'.')
	{
		box.width = 120;
		return box;
	}
	if (code == U'∣' || code == U'∥')
	{
		const double height = std::max(wanted, 1000.0);
		const int bars = code == U'∥' ? 2 : 1;
		for (int i = 0; i < bars; ++i)
			box.add(bar(120 + 170 * i, -height / 2 - axis, 42, height));
		box.width = 280 + 170 * (bars - 1);
		box.ascent = height / 2 + axis;
		box.descent = height / 2 - axis;
		return box;
	}
	// These two pairs are not in the fonts and are drawn as two marks.
	if (code == U'⟦' || code == U'⟧' || code == U'⦃' || code == U'⦄')
	{
		const bool left = code == U'⟦' || code == U'⦃';
		const auto bracket = delimiter(left ? U'[' : U']', wanted);
		const auto other = code == U'⟦' || code == U'⟧' ? bracket
						   : left ? delimiter(U'{', wanted)
								  : delimiter(U'}', wanted);
		const auto &first = left ? other : bracket,
				   &second = left ? bracket : other;
		const double overlap = 178;
		place(box, first, 0, 0);
		place(box, second, first.width - overlap, 0);
		box.width = first.width + second.width - overlap;
		return box;
	}
	// Corners keep their size and place.
	if (code >= U'┌' && code <= U'┘')
		return glyph(code, Face::Symbols);
	for (const auto face :
		 { Face::Main, Face::Size1, Face::Size2, Face::Size3, Face::Size4 })
	{
		if (!font(face).supportsCharacter(code))
			continue;
		box = glyph(code, face);
		if (box.height() >= wanted || (code >= U'↑' && code <= U'⇕'))
			break;
	}
	const auto fit = [&](const QPainterPath& path)
	{
		const double width = box.width;
		box = {};
		box.width = width;
		box.add(path);
		box.ascent = -path.boundingRect().top();
		box.descent = path.boundingRect().bottom();
	};
	if (box.height() < wanted && box.height() > 0)
	{
		static const auto straight = QStringLiteral("[]⌊⌋⌈⌉↑↓↕⇑⇓⇕").toUcs4();
		if (const auto* pieces = piecesOf(code))
		{
			box.width = glyph(pieces->top, Face::Size4).width;
			fit(assembled(pieces->top,
						  pieces->middle,
						  pieces->bottom,
						  pieces->extension,
						  wanted));
		}
		else if (straight.contains(code))
			fit(pulled(
			  box.layers.value(0).path, wanted - box.height(), true));
		else
			box = scaled(box, 1, wanted / box.height());
	}
	const double shift = (box.ascent - box.descent) / 2 - axis;
	Box centered;
	centered.width = box.width;
	place(centered, box, 0, shift);
	return centered;
}
// A horizontal brace of the given width. Its path starts at x = 0.
QPainterPath levelBrace(double width, bool above)
{
	const auto piece = [](char32_t code)
	{ return glyph(code, Face::Size4).layers.value(0).path; };
	// From left to right, with the ends pointing to the formula.
	const std::array codes =
	  above ? std::array<char32_t, 4>{ 0xE150, 0xE153, 0xE152, 0xE151 }
			: std::array<char32_t, 4>{ 0xE152, 0xE151, 0xE150, 0xE153 };
	constexpr double each = 450;
	const double total = std::max(width, 4 * each);
	const double starts[]{ 0, total / 2 - each, total / 2, total - each };
	QPainterPath path;
	for (size_t i = 0; i < codes.size(); ++i)
		path.addPath(piece(codes.at(i)).translated(starts[i], 0));
	const double gap = total / 2 - 2 * each;
	if (gap > 0)
	{
		addBar(path, each - 10, -120, gap + 20, 120);
		addBar(path, total / 2 + each - 10, -120, gap + 20, 120);
	}
	if (width < total)
		path = QTransform::fromScale(width / total, 1).map(path);
	return path;
}

// Ends what \edef expands. No input has a token of this kind.
const auto endOfExpansion = QStringLiteral("\\end of expansion");

struct Token
{
	QString text;
	// The meaning from before any macro, as \let keeps it.
	bool fixed = false;
	// The number of the argument that a macro puts here.
	int argument = 0;
};
using Tokens = QList<Token>;
bool isWord(const QString& token)
{
	return token.size() > 1 && token.at(0) == '\\' && token.at(1).isLetter();
}
// Tokens are single characters or commands with their backslash. A run of
// spaces is one token.
Tokens tokensOf(const QString& source)
{
	Tokens tokens;
	const auto letter = [&](qsizetype i)
	{
		return i < source.size() && source.at(i).unicode() < 128 &&
			   source.at(i).isLetter();
	};
	for (qsizetype at = 0; at < source.size();)
	{
		const auto c = source.at(at);
		if (c == '%')
		{
			while (at < source.size() && source.at(at) != '\n')
				++at;
			while (at < source.size() && source.at(at).isSpace())
				++at;
			continue;
		}
		if (c.isSpace())
		{
			while (at < source.size() && source.at(at).isSpace())
				++at;
			tokens.append({ " " });
			continue;
		}
		if (c != '\\')
		{
			const int size = c.isHighSurrogate() ? 2 : 1;
			tokens.append({ source.mid(at, size) });
			at += size;
			continue;
		}
		auto end = at + 1;
		while (letter(end))
			++end;
		if (end == at + 1)
		{
			auto text = source.mid(at, 2);
			at += text.size();
			if (text.size() == 2 && text.at(1).isSpace())
				text = "\\ ";
			tokens.append({ text });
			continue;
		}
		auto word = source.sliced(at, end - at);
		at = end;
		if (word == "\\verb" && at < source.size())
		{
			if (source.at(at) == '*')
				++at;
			const auto close = at < source.size()
								 ? source.indexOf(source.at(at), at + 1)
								 : -1;
			if (close < 0)
				throw Failure{ "Missing end of \\verb" };
			tokens.append({ word + source.sliced(at, close - at) });
			at = close + 1;
			continue;
		}
		tokens.append({ word });
		while (at < source.size() && source.at(at).isSpace())
			++at;
		// Addresses may contain any character.
		if ((word == "\\url" || word == "\\href") && at < source.size() &&
			source.at(at) == '{')
		{
			int depth = 0;
			for (; at < source.size(); ++at)
			{
				tokens.append({ source.at(at) });
				if (source.at(at) == '{')
					++depth;
				else if (source.at(at) == '}' && !--depth)
				{
					++at;
					break;
				}
			}
		}
	}
	return tokens;
}
QString joined(const Tokens& tokens)
{
	QString text;
	bool word = false;
	for (const auto& token : tokens)
	{
		if (word && token.text.at(0).isLetter())
			text += ' ';
		text += token.text;
		word = isWord(token.text);
	}
	return text;
}
struct Macro
{
	int arguments = 0;
	Tokens body;
	// What stands before the first argument and after each one.
	QList<Tokens> marks;
	// The value of a first argument in brackets that is left out.
	std::optional<Tokens> standard;
};
// Marks the arguments in the body of a macro.
Tokens withArguments(const Tokens& body, int arguments)
{
	Tokens result;
	for (qsizetype i = 0; i < body.size(); ++i)
	{
		if (body.at(i).text != "#" || body.at(i).argument)
		{
			result.append(body.at(i));
			continue;
		}
		const auto next =
		  i + 1 < body.size() ? body.at(++i).text : QString{};
		const int number = next.size() == 1 ? next.at(0).digitValue() : 0;
		if (next == "#")
			result.append({ "#" });
		else if (number > 0 && number <= arguments)
			result.append({ next, false, number });
		else
			throw Failure{ "Wrong argument #" + next };
	}
	return result;
}
const Macro* shorthand(const QString& name)
{
	static const auto all = []
	{
		QHash<QString, Macro> table;
		const auto& source = tex::shorthands();
		for (auto it = source.cbegin(); it != source.cend(); ++it)
		{
			Macro macro;
			for (int i = 1; i <= 9; ++i)
				if (it.value().contains('#' + QString::number(i)))
					macro.arguments = i;
			macro.body =
			  withArguments(tokensOf(it.value()), macro.arguments);
			table.insert(it.key(), macro);
		}
		return table;
	}();
	const auto found = all.constFind(name);
	return found == all.cend() ? nullptr : &*found;
}

// The letters that Unicode has as ⁿ or ₙ, or an empty string.
QString plainScript(const QString& token, bool above)
{
	static const auto tables = []
	{
		std::array<QHash<QString, QString>, 2> all;
		const auto add = [&](size_t which, const char* from, const char* to)
		{
			const auto left = QString::fromUtf8(from),
					   right = QString::fromUtf8(to);
			for (qsizetype i = 0; i < left.size(); ++i)
				all.at(which).insert(left.at(i), right.at(i));
		};
		add(1,
			"⁺⁻⁼⁽⁾⁰¹²³⁴⁵⁶⁷⁸⁹ᵃᵇᶜᵈᵉᶠᵍʰⁱʲᵏˡᵐⁿᵒᵖʳˢᵗᵘʷˣʸᶻᵛᵝᵞᵟᵠᵡ",
			"+-=()0123456789abcdefghijklmnoprstuwxyzvβγδφχ");
		add(0,
			"₊₋₌₍₎₀₁₂₃₄₅₆₇₈₉ₐₑₕᵢⱼₖₗₘₙₒₚᵣₛₜᵤᵥₓᵦᵧᵨᵩᵪ",
			"+-=()0123456789aehijklmnoprstuvxβγρφχ");
		return all;
	}();
	return tables.at(above ? 1 : 0).value(token);
}
enum class Alphabet
{
	Normal,
	Roman,
	Bold,
	Italic,
	Blackboard,
	Calligraphic,
	Fraktur,
	Sans,
	SlantedSans,
	Mono
};
struct Plain
{
	char32_t code;
	Alphabet alphabet;
	bool heavy = false;
};
// Turns a letter such as 𝐀 or ℝ into the plain one and its alphabet.
std::optional<Plain> plainLetter(char32_t code)
{
	static const QHash<char32_t, Plain> single{
		{ U'ℂ', { U'C', Alphabet::Blackboard } },
		{ U'ℍ', { U'H', Alphabet::Blackboard } },
		{ U'ℕ', { U'N', Alphabet::Blackboard } },
		{ U'ℙ', { U'P', Alphabet::Blackboard } },
		{ U'ℚ', { U'Q', Alphabet::Blackboard } },
		{ U'ℝ', { U'R', Alphabet::Blackboard } },
		{ U'ℤ', { U'Z', Alphabet::Blackboard } },
		{ U'ℬ', { U'B', Alphabet::Calligraphic } },
		{ U'ℰ', { U'E', Alphabet::Calligraphic } },
		{ U'ℱ', { U'F', Alphabet::Calligraphic } },
		{ U'ℋ', { U'H', Alphabet::Calligraphic } },
		{ U'ℐ', { U'I', Alphabet::Calligraphic } },
		{ U'ℒ', { U'L', Alphabet::Calligraphic } },
		{ U'ℳ', { U'M', Alphabet::Calligraphic } },
		{ U'ℛ', { U'R', Alphabet::Calligraphic } },
		{ U'ℭ', { U'C', Alphabet::Fraktur } },
		{ U'ℌ', { U'H', Alphabet::Fraktur } },
		{ U'ℨ', { U'Z', Alphabet::Fraktur } },
		{ U'ℎ', { U'h', Alphabet::Italic } }
	};
	if (const auto found = single.constFind(code); found != single.cend())
		return *found;
	static constexpr Plain letters[]{
		{ 0, Alphabet::Bold },		   { 0, Alphabet::Italic },
		{ 0, Alphabet::Normal, true }, { 0, Alphabet::Calligraphic },
		{ 0, Alphabet::Calligraphic, true },
		{ 0, Alphabet::Fraktur },	   { 0, Alphabet::Blackboard },
		{ 0, Alphabet::Fraktur, true }, { 0, Alphabet::Sans },
		{ 0, Alphabet::Sans, true },   { 0, Alphabet::SlantedSans },
		{ 0, Alphabet::SlantedSans, true }, { 0, Alphabet::Mono }
	};
	if (code >= 0x1D400 && code < 0x1D400 + 13 * 52)
	{
		auto plain = letters[(code - 0x1D400) / 52];
		const auto place = (code - 0x1D400) % 52;
		plain.code = place < 26 ? U'A' + place : U'a' + place - 26;
		return plain;
	}
	static constexpr Plain digits[]{ { 0, Alphabet::Bold },
									 { 0, Alphabet::Blackboard },
									 { 0, Alphabet::Sans },
									 { 0, Alphabet::Sans, true },
									 { 0, Alphabet::Mono } };
	if (code >= 0x1D7CE && code <= 0x1D7FF)
	{
		auto plain = digits[(code - 0x1D7CE) / 10];
		plain.code = U'0' + (code - 0x1D7CE) % 10;
		return plain;
	}
	return std::nullopt;
}
// The accents of letters such as é, for text and for \'{e}.
char32_t textAccent(QChar mark)
{
	static const QHash<QChar, char32_t> all{
		{ u'\u0300', U'ˋ' }, { u'\u0301', U'ˊ' }, { u'\u0302', U'ˆ' },
		{ u'\u0303', U'˜' }, { u'\u0304', U'ˉ' }, { u'\u0306', U'˘' },
		{ u'\u0307', U'˙' }, { u'\u0308', U'¨' }, { u'\u030a', U'˚' },
		{ u'\u030b', U'˝' }, { u'\u030c', U'ˇ' }
	};
	return all.value(mark);
}
QColor colorOf(const QString& name)
{
	static const QRegularExpression hex(
	  "^#?([0-9a-fA-F]{6})$|^#([0-9a-fA-F]{3,4}|[0-9a-fA-F]{8})$");
	const auto text = name.trimmed();
	QColor color;
	if (const auto match = hex.match(text); match.hasMatch())
	{
		auto digits = match.hasCaptured(1) ? match.captured(1)
										   : match.captured(2);
		if (digits.size() < 6)
		{
			QString twice;
			for (const auto digit : std::as_const(digits))
				twice += QString(2, digit);
			digits = twice;
		}
		color = QColor('#' + digits.first(6));
		if (digits.size() == 8)
			color.setAlpha(digits.last(2).toInt(nullptr, 16));
	}
	else if (!text.startsWith('#'))
		color = QColor::fromString(text.toLower());
	if (!color.isValid())
		throw Failure{ "Unknown color " + text };
	return color;
}
void tint(Box& box, const QColor& color)
{
	for (auto& layer : box.layers)
		if (!layer.color.isValid())
			layer.color = color;
}

// How an environment lays out its cells.
struct Layout
{
	// The alignment of each column. The last one repeats.
	QString columns = QStringLiteral("c");
	// Rules before each column and after the last, as '|' and ':'.
	QStringList rules;
	Style cell = Text;
	// The space between columns, and before and after an array.
	double gap = em, margin = 0;
	// Columns form pairs that meet at a relation sign.
	bool pairs = false;
	double pairGap = 0;
	double stretch = 1;
	double leading = 0;
	bool columnsAllowed = true;
	bool multline = false;
	// Each row can have its own \\tag.
	bool tags = false;
};

class Parser
{
  public:
	explicit Parser(const QString& text)
	{
		const auto source = text.normalized(QString::NormalizationForm_C);
		static const QRegularExpression infix(
		  "\\\\(?:over|atop|above|choose|brace|brack)(?![A-Za-z])");
		infixes = infix.match(source).hasMatch();
		push(tokensOf(source));
	}
	Box formula(Style style)
	{
		displayed = style == Display;
		Layout lines;
		lines.columnsAllowed = false;
		lines.cell = style;
		lines.leading = 300;
		lines.tags = true;
		auto box = table(style, lines);
		if (!peek().isEmpty())
			throw Failure{ "Unexpected " + peek() };
		if (tag)
		{
			const auto label = *std::exchange(tag, std::nullopt);
			place(box, label, box.width + 2 * em, 0);
			box.width += 2 * em + label.width;
		}
		return box;
	}

  private:
	using Handler = Box (Parser::*)(const QString&, Style);

	// Input. The next token is the last one of the stack.
	void push(const Tokens& tokens)
	{
		pushed += tokens.size();
		if (pushed > maxTokens)
			throw Failure{ "Macros make this formula too long" };
		for (auto i = tokens.size(); i-- > 0;)
			stack.append(tokens.at(i));
	}
	void push(const QString& text) { push(tokensOf(text)); }
	bool finished() const { return stack.isEmpty(); }
	Token raw()
	{
		if (stack.isEmpty())
			throw Failure{ "Missing argument" };
		return stack.takeLast();
	}
	void skipSpaces()
	{
		while (!stack.isEmpty() && stack.constLast().text == " ")
			stack.removeLast();
	}
	const Macro* macroFor(const Token& token) const
	{
		if (token.text.size() < 2 || token.text.at(0) != '\\')
			return nullptr;
		const auto name = token.text.sliced(1);
		if (!token.fixed)
			if (const auto found = macros.constFind(name);
				found != macros.cend())
				return &*found;
		return shorthand(name);
	}
	// The next token once macros are expanded and definitions are carried
	// out. Text keeps its spaces.
	const QString& peek()
	{
		static const QString nothing;
		for (;;)
		{
			if (!inText)
				skipSpaces();
			if (stack.isEmpty())
				return nothing;
			if (stack.constLast().text.at(0) != '\\')
				return stack.constLast().text;
			if (const auto* macro = macroFor(stack.constLast()))
			{
				(void)raw();
				expand(*macro);
			}
			else if (!define(stack.constLast().text))
				return stack.constLast().text;
		}
	}
	QString next()
	{
		if (peek().isEmpty())
			return {};
		return raw().text;
	}
	bool accept(const QString& token)
	{
		if (peek() != token)
			return false;
		(void)raw();
		return true;
	}
	// One argument without its braces and without expanding anything.
	Tokens rawArgument()
	{
		skipSpaces();
		if (stack.isEmpty() || stack.constLast().text == "}")
			throw Failure{ "Missing argument" };
		const auto first = raw();
		if (first.text != "{")
			return { first };
		Tokens content;
		for (int depth = 1;;)
		{
			if (stack.isEmpty())
				throw Failure{ "Missing }" };
			const auto token = raw();
			if (token.text == "{")
				++depth;
			else if (token.text == "}" && !--depth)
				return content;
			else if (token.text == endOfExpansion)
				throw Failure{ "Missing }" };
			content.append(token);
		}
	}
	QString rawGroup()
	{
		skipSpaces();
		if (stack.isEmpty() || stack.constLast().text != "{")
			throw Failure{ "Missing {" };
		return joined(rawArgument());
	}
	// What stands in brackets, or nothing.
	std::optional<Tokens> rawOptional()
	{
		skipSpaces();
		if (stack.isEmpty() || stack.constLast().text != "[")
			return std::nullopt;
		(void)raw();
		Tokens content;
		for (int depth = 0;;)
		{
			if (stack.isEmpty())
				throw Failure{ "Missing ]" };
			const auto token = raw();
			if (token.text == "]" && depth <= 0)
				return content;
			depth += token.text == "{" ? 1 : token.text == "}" ? -1 : 0;
			content.append(token);
		}
	}
	std::optional<Box> optional(Style style)
	{
		const auto content = rawOptional();
		if (!content)
			return std::nullopt;
		return typeset(*content, style);
	}
	// Typesets tokens as if they stood here in braces.
	Box typeset(const Tokens& content, Style style)
	{
		push(Tokens{ { "}" } });
		push(content);
		push(Tokens{ { "{" } });
		return argument(style);
	}
	Box typeset(const QString& text, Style style)
	{
		return typeset(tokensOf(text), style);
	}

	// Macros.
	void expand(const Macro& given)
	{
		if (++expansions > maxExpansions)
			throw Failure{ "Macros expand without end" };
		// Reading arguments can change the table that holds it.
		const Macro macro = given;
		QList<Tokens> values;
		const auto expect = [&](const Tokens& marks)
		{
			for (const auto& mark : marks)
				if (stack.isEmpty() || raw().text != mark.text)
					throw Failure{ "Wrong use of a macro" };
		};
		expect(macro.marks.value(0));
		for (int i = 1; i <= macro.arguments; ++i)
		{
			const auto end = macro.marks.value(i);
			if (i == 1 && macro.standard)
				values.append(rawOptional().value_or(*macro.standard));
			else if (end.isEmpty())
				values.append(rawArgument());
			else
				values.append(delimitedArgument(end));
		}
		Tokens body;
		for (const auto& token : macro.body)
		{
			if (token.argument)
				body += values.at(token.argument - 1);
			else
				body.append(token);
			if (body.size() > maxTokens)
				throw Failure{ "Macros make this formula too long" };
		}
		push(body);
	}
	Tokens delimitedArgument(const Tokens& end)
	{
		Tokens content;
		for (int depth = 0;;)
		{
			bool found = !depth && stack.size() >= end.size();
			for (qsizetype i = 0; found && i < end.size(); ++i)
				found = stack.at(stack.size() - 1 - i).text == end.at(i).text;
			if (found)
			{
				stack.resize(stack.size() - end.size());
				return content;
			}
			if (stack.isEmpty())
				throw Failure{ "Wrong use of a macro" };
			const auto token = raw();
			depth += token.text == "{" ? 1 : token.text == "}" ? -1 : 0;
			if (depth < 0)
				throw Failure{ "Unexpected }" };
			content.append(token);
		}
	}
	QString macroName()
	{
		skipSpaces();
		if (stack.isEmpty())
			throw Failure{ "Missing macro name" };
		Tokens name;
		if (stack.constLast().text == "{")
			name = rawArgument();
		else
			name = { raw() };
		if (name.size() != 1 || name.first().text.size() < 2 ||
			name.first().text.at(0) != '\\')
			throw Failure{ "Wrong macro name" };
		return name.first().text.sliced(1);
	}
	bool known(const QString& name) const
	{
		static const QSet<QString> definitions{
			"def",	 "gdef",	   "edef",		  "xdef",
			"let",	 "newcommand", "renewcommand", "providecommand",
			"right", "end",		   "middle",	  "cr",
			"\\"
		};
		return macros.contains(name) || shorthand(name) ||
			   commands().contains(name) || definitions.contains(name) ||
			   switches().contains(name);
	}
	void store(const QString& name, const Macro& macro, bool global)
	{
		macros.insert(name, macro);
		if (global)
			globals.append({ name, macro });
	}
	// Carries out a definition. Returns whether the token was one.
	bool define(const QString& token)
	{
		static const QSet<QString> all{
			"\\def",		  "\\gdef",			"\\edef",
			"\\xdef",		  "\\let",			"\\newcommand",
			"\\renewcommand", "\\providecommand", "\\global",
			"\\long",		  "\\relax",		"\\DeclareMathOperator",
			"\\expandafter",  "\\noexpand"
		};
		if (!all.contains(token))
			return false;
		const auto name = raw().text;
		if (name == "\\relax" || name == "\\long")
			return true;
		if (name == "\\global")
		{
			nextIsGlobal = true;
			return true;
		}
		const bool global = std::exchange(nextIsGlobal, false) ||
							name == "\\gdef" || name == "\\xdef";
		if (name == "\\noexpand")
		{
			auto kept = raw();
			kept.fixed = true;
			stack.append(kept);
		}
		else if (name == "\\expandafter")
		{
			const auto first = raw();
			skipSpaces();
			if (!stack.isEmpty())
				if (const auto* macro = macroFor(stack.constLast()))
				{
					(void)raw();
					expand(*macro);
				}
			stack.append(first);
			// Two of these in turn would otherwise run without a limit.
			if (++expansions > maxExpansions)
				throw Failure{ "Macros expand without end" };
		}
		else if (name == "\\let")
			let(global);
		else if (name.endsWith("def"))
			primitive(name == "\\edef" || name == "\\xdef", global);
		else if (name == "\\DeclareMathOperator")
		{
			skipSpaces();
			const bool star =
			  !stack.isEmpty() && stack.constLast().text == "*";
			if (star)
				(void)raw();
			const auto command = macroName();
			Macro macro;
			macro.body = tokensOf(star ? "\\operatorname*" : "\\operatorname");
			macro.body.append({ "{" });
			macro.body += rawArgument();
			macro.body.append({ "}" });
			store(command, macro, false);
		}
		else
			command(name);
		return true;
	}
	void let(bool global)
	{
		const auto name = macroName();
		skipSpaces();
		if (!stack.isEmpty() && stack.constLast().text == "=")
		{
			(void)raw();
			skipSpaces();
		}
		auto target = raw();
		Macro macro;
		if (const auto* old = macroFor(target))
			macro = *old;
		else
		{
			target.fixed = true;
			macro.body = { target };
		}
		store(name, macro, global);
	}
	void primitive(bool expanded, bool global)
	{
		const auto name = macroName();
		Macro macro;
		macro.marks.append(Tokens{});
		while (!stack.isEmpty() && stack.constLast().text != "{")
		{
			const auto token = raw();
			if (token.text != "#")
			{
				macro.marks.last().append(token);
				continue;
			}
			if (raw().text != QString::number(++macro.arguments) ||
				macro.arguments > 9)
				throw Failure{ "Wrong arguments of \\" + name };
			macro.marks.append(Tokens{});
		}
		// The space before the body is not part of the pattern.
		if (!macro.marks.last().isEmpty() &&
			macro.marks.last().constLast().text == " ")
			macro.marks.last().removeLast();
		auto body = rawArgument();
		if (expanded)
		{
			push(Tokens{ { endOfExpansion } });
			push(body);
			body.clear();
			while (stack.constLast().text != endOfExpansion)
			{
				if (stack.constLast().text == "\\noexpand")
				{
					(void)raw();
					body.append(raw());
				}
				else if (const auto* inner = macroFor(stack.constLast()))
				{
					(void)raw();
					expand(*inner);
				}
				else
					body.append(raw());
				if (stack.isEmpty())
					throw Failure{ "Wrong use of a macro" };
			}
			(void)raw();
		}
		macro.body = withArguments(body, macro.arguments);
		store(name, macro, global);
	}
	void command(const QString& kind)
	{
		skipSpaces();
		if (!stack.isEmpty() && stack.constLast().text == "*")
			(void)raw();
		const auto name = macroName();
		const bool exists = known(name);
		// Shorthands such as \\R are not in LaTeX, where many define them.
		if (exists && kind == "\\newcommand" &&
			(macros.contains(name) || !shorthand(name)))
			throw Failure{ "\\" + name + " exists. Use \\renewcommand" };
		if (!exists && kind == "\\renewcommand")
			throw Failure{ "\\" + name + " does not exist. Use \\newcommand" };
		Macro macro;
		if (const auto count = rawOptional())
		{
			bool number = false;
			macro.arguments = joined(*count).trimmed().toInt(&number);
			if (!number || macro.arguments < 0 || macro.arguments > 9)
				throw Failure{ "Wrong number of arguments for \\" + name };
			if (macro.arguments)
				macro.standard = rawOptional();
		}
		macro.body = withArguments(rawArgument(), macro.arguments);
		if (!exists || kind != "\\providecommand")
			store(name, macro, false);
	}
	// Definitions end with the group they are in.
	struct Scope
	{
		explicit Scope(Parser& owner)
		  : parser(owner)
		  , macros(owner.macros)
		  , known(owner.globals.size())
		{
		}
		~Scope()
		{
			parser.macros = macros;
			for (auto i = known; i < parser.globals.size(); ++i)
				parser.macros.insert(parser.globals.at(i).first,
									 parser.globals.at(i).second);
		}
		Scope(const Scope&) = delete;
		Scope& operator=(const Scope&) = delete;
		Parser& parser;
		const QHash<QString, Macro> macros;
		const qsizetype known;
	};

	// Lengths.
	double length(const QString& text, double size) const
	{
		static const QRegularExpression pattern(
		  "^\\s*([+-]?)\\s*(\\d+\\.?\\d*|\\.\\d+)\\s*([a-z]{2})\\s*$");
		const auto match = pattern.match(text);
		// Points and the units based on them, with 10 points to an em.
		static const QHash<QString, double> units{
			{ "pt", 1 },			 { "mm", 2.84528 },
			{ "cm", 28.4528 },		 { "in", 72.27 },
			{ "bp", 1.00375 },		 { "px", 1.00375 },
			{ "pc", 12 },			 { "dd", 1238.0 / 1157 },
			{ "cc", 14856.0 / 1157 }, { "nd", 685.0 / 642 },
			{ "nc", 1370.0 / 107 },	 { "sp", 1 / 65536.0 }
		};
		const auto unit = match.captured(3);
		const bool relative = unit == "em" || unit == "ex" || unit == "mu";
		if (!match.hasMatch() || (!relative && !units.contains(unit)))
			throw Failure{ "Wrong length " + text };
		const double number =
		  match.captured(2).toDouble() * (match.captured(1) == "-" ? -1 : 1);
		const double each = unit == "em"   ? em
							: unit == "ex" ? xHeight
							: unit == "mu" ? em / 18 * size
										   : units.value(unit) * 100 / sizing;
		if (std::abs(number * each) > 500 * em)
			throw Failure{ "This length is too large" };
		return number * each;
	}
	// Reads {1em} or 1em.
	double dimension(double size)
	{
		if (peek() == "{")
			return length(joined(rawArgument()), size);
		QString text;
		static const QRegularExpression whole(
		  "^[+-]?(?:\\d+\\.?\\d*|\\.\\d+)[a-z]{2}$");
		while (!peek().isEmpty() && text.size() < 40)
		{
			if (peek().size() != 1 || !(peek().at(0).isDigit() ||
										peek().at(0).isLower() ||
										QStringLiteral("+-.").contains(peek())))
				break;
			text += next();
			if (whole.match(text).hasMatch())
				return length(text, size);
		}
		throw Failure{ "Wrong length " + text };
	}

	bool atEnd(const QString& token) const
	{
		static const QSet<QString> all{
			"}",	 "&",	   "\\\\",	  "\\cr", "\\right",
			"\\end", "\\middle", "\\endgroup", "\\)"
		};
		return token.isEmpty() || (token == "$" && !inText) ||
			   all.contains(token);
	}
	struct Nesting
	{
		explicit Nesting(int& depth, int most)
		  : level(depth)
		{
			if (level >= most)
				throw Failure{ "Too deeply nested" };
			++level;
		}
		~Nesting() { --level; }
		Nesting(const Nesting&) = delete;
		Nesting& operator=(const Nesting&) = delete;
		int& level;
	};
	// \over and its relatives divide the whole group that they stand in.
	void moveInfix()
	{
		static const QHash<QString, QString> all{
			{ "\\over", "\\frac" },
			{ "\\atop", "\\genfrac{}{}{0pt}{}" },
			{ "\\above", "\\genfrac{}{}" },
			{ "\\choose", "\\binom" },
			{ "\\brace", "\\genfrac\\{\\}{0pt}{}" },
			{ "\\brack", "\\genfrac[]{0pt}{}" }
		};
		int depth = 0;
		auto split = qsizetype(-1), i = stack.size() - 1;
		for (; i >= 0; --i)
		{
			const auto& token = stack.at(i).text;
			if (!depth && (token == "}" || token == "&" || token == "$" ||
						   token == "\\\\" || token == "\\cr" ||
						   token == "\\right" || token == "\\end" ||
						   token == "\\middle" || token == "\\)"))
				break;
			if (token == "{" || token == "\\left" || token == "\\begin")
				++depth;
			else if (token == "}" || token == "\\right" || token == "\\end")
				--depth;
			else if (!depth && all.contains(token) &&
					 !macros.contains(token.sliced(1)))
			{
				if (split >= 0)
					throw Failure{ "Only one \\over in a group" };
				split = i;
			}
		}
		if (split < 0)
			return;
		const auto cut = [&](qsizetype from, qsizetype to)
		{
			Tokens part;
			for (auto k = from; k > to; --k)
				part.append(stack.at(k));
			return part;
		};
		const auto top = cut(stack.size() - 1, split);
		const auto kind = stack.at(split).text;
		stack.resize(split);
		auto head = tokensOf(all.value(kind));
		if (kind == "\\above")
		{
			const auto thick = dimension(1);
			head += tokensOf("{" + QString::number(thick / em, 'f', 4) + "em}{}");
		}
		for (auto& token : head)
			token.fixed = true;
		const auto bottom = cut(stack.size() - 1, i);
		stack.resize(i + 1);
		push(head + Tokens{ { "{" } } + top + Tokens{ { "}" }, { "{" } } +
			 bottom + Tokens{ { "}" } });
	}

	// Commands that change what follows in the same group.
	static const QSet<QString>& switches()
	{
		static const QSet<QString> all{
			"displaystyle", "textstyle",   "scriptstyle",
			"scriptscriptstyle", "color",  "rm",
			"bf",			"it",		   "sf",
			"tt",			"cal",		   "tag",
			"nonumber",
			"notag",		"label",	   "nobreak",
			"allowbreak",	"limits",	   "nolimits",
			"displaylimits", "tiny",	   "sixptsize",
			"scriptsize",	"footnotesize", "small",
			"normalsize",	"large",	   "Large",
			"LARGE",		"huge",		   "Huge"
		};
		return all;
	}
	static double sizeOf(const QString& name)
	{
		static const QHash<QString, double> all{
			{ "tiny", 0.5 },		 { "sixptsize", 0.6 },
			{ "scriptsize", 0.7 },	 { "footnotesize", 0.8 },
			{ "small", 0.9 },		 { "normalsize", 1 },
			{ "large", 1.2 },		 { "Large", 1.44 },
			{ "LARGE", 1.728 },		 { "huge", 2.074 },
			{ "Huge", 2.488 }
		};
		return all.value(name);
	}
	bool change(const QString& token, Style& style, QColor& color)
	{
		if (token.size() < 3 || token.at(0) != '\\' ||
			!switches().contains(token.sliced(1)))
			return false;
		const auto name = token.sliced(1);
		(void)raw();
		if (name == "displaystyle")
			style = Display;
		else if (name == "textstyle")
			style = Text;
		else if (name == "scriptstyle")
			style = Script;
		else if (name == "scriptscriptstyle")
			style = Tiny;
		else if (name == "color")
			color = colorOf(joined(rawArgument()));
		else if (sizeOf(name) > 0)
			sizing = sizeOf(name);
		else if (name == "tag")
			readTag();
		else if (name == "label")
			(void)rawGroup();
		else if (name == "limits" || name == "nolimits" ||
				 name == "displaylimits")
			throw Failure{ "Unexpected \\" + name };
		else
		{
			static const QHash<QString, Alphabet> fonts{
				{ "rm", Alphabet::Roman },	{ "bf", Alphabet::Bold },
				{ "it", Alphabet::Italic }, { "sf", Alphabet::Sans },
				{ "tt", Alphabet::Mono },	{ "cal", Alphabet::Calligraphic }
			};
			if (const auto found = fonts.constFind(name);
				found != fonts.cend())
			{
				alphabet = *found;
				words = { *found == Alphabet::Sans	 ? Face::Sans
						  : *found == Alphabet::Mono ? Face::Mono
													 : Face::Main,
						  *found == Alphabet::Bold,
						  *found == Alphabet::Italic };
			}
		}
		return true;
	}
	void readTag()
	{
		if (!displayed)
			throw Failure{ "\\tag needs a formula on its own line" };
		if (tag)
			throw Failure{ "Only one \\tag in a line" };
		const bool star = accept("*");
		const auto outer = std::exchange(words, {});
		const auto size = std::exchange(sizing, 1);
		auto label = textArgument(Text);
		sizing = size;
		words = outer;
		if (star)
			tag = label;
		else
			tag = fencedText(label);
	}
	static Box fencedText(const Box& label)
	{
		Box box;
		const auto open = glyph('(', Face::Main), close = glyph(')', Face::Main);
		place(box, open, 0, 0);
		place(box, label, open.width, 0);
		place(box, close, open.width + label.width, 0);
		box.width = open.width + label.width + close.width;
		return box;
	}
	// A line of parts up to the end of the group. A lead gives the first
	// part an empty left neighbor.
	Box list(Style style, bool lead = false, bool scoped = true)
	{
		const Nesting nesting(level, maxNesting);
		std::optional<Scope> scope;
		if (scoped)
			scope.emplace(*this);
		if (infixes)
			moveInfix();
		const auto outerAlphabet = alphabet;
		const auto outerWords = words;
		const bool outerHeavy = heavy;
		const double outerSizing = sizing;
		QList<Box> parts;
		if (lead)
			parts.append(Box{});
		Style now = style;
		QColor color;
		for (auto token = peek(); !atEnd(token); token = peek())
		{
			if (change(token, now, color))
				continue;
			auto part = inText ? atom(now) : scripted(now);
			const double factor = sizing / outerSizing;
			if (factor != 1)
				part = scaled(part, factor, factor);
			if (color.isValid())
				tint(part, color);
			if (inText)
				part.kind = Class::Space;
			part.unit = factor * scaleOf(now);
			part.tight = now >= Script;
			parts.append(part);
		}
		alphabet = outerAlphabet;
		words = outerWords;
		heavy = outerHeavy;
		sizing = outerSizing;
		auto box = join(parts);
		if (inText)
			box.kind = Class::Ordinary;
		return box;
	}
	static Box join(QList<Box>& parts)
	{
		// A sign without a left operand is not a binary operator.
		Class before = Class::Opening;
		qsizetype last = -1;
		for (qsizetype i = 0; parts.size() > 1 && i < parts.size(); ++i)
		{
			auto& kind = parts[i].kind;
			if (kind == Class::Space)
				continue;
			if (kind == Class::Binary &&
				(before == Class::Opening || before == Class::Binary ||
				 before == Class::Relation || before == Class::Operator ||
				 before == Class::Punctuation))
				kind = Class::Ordinary;
			if (before == Class::Binary && last >= 0 &&
				(kind == Class::Relation || kind == Class::Closing ||
				 kind == Class::Punctuation))
				parts[last].kind = Class::Ordinary;
			before = kind;
			last = i;
		}
		if (before == Class::Binary && last >= 0)
			parts[last].kind = Class::Ordinary;
		Box line;
		std::optional<Class> left;
		for (const auto& part : std::as_const(parts))
		{
			if (part.kind != Class::Space)
			{
				if (left)
					line.width +=
					  spaceBetween(*left, part.kind, part.tight) * part.unit;
				left = part.kind;
			}
			place(line, part, line.width, 0);
			line.width += part.width;
		}
		if (parts.size() == 1)
		{
			line.kind = parts.first().kind;
			line.core = parts.first().core;
			line.slant = parts.first().slant;
			line.leaning = parts.first().leaning;
			line.skew = parts.first().skew;
		}
		return line;
	}

	Box scripted(Style style)
	{
		const auto script = [&]
		{
			const auto& token = peek();
			return token == "^" || token == "_" || token == "'" ||
				   token == u"′" || token == u"″" || token == u"‴" ||
				   !plainScript(token, true).isEmpty() ||
				   !plainScript(token, false).isEmpty();
		};
		auto base = script() ? Box{} : atom(style);
		std::optional<Box> above, below;
		for (;;)
		{
			const auto mark = peek();
			if (mark == "\\limits" || mark == "\\nolimits" ||
				mark == "\\displaylimits")
			{
				(void)raw();
				if (mark != "\\displaylimits")
					base.limits = mark == "\\limits";
				continue;
			}
			if (!script())
				break;
			if (mark == u"″" || mark == u"‴")
			{
				(void)raw();
				push(mark == u"″" ? "''" : "'''");
				continue;
			}
			if (mark == "'" || mark == u"′")
			{
				QList<Box> primes;
				if (above)
					throw Failure{ "Double superscript" };
				while (accept("'") || accept(u"′"_s))
					primes.append(scaled(glyph(U'′', Face::Main),
										 scaleOf(smaller(style)),
										 scaleOf(smaller(style))));
				if (accept("^"))
					primes.append(argument(smaller(style)));
				above = join(primes);
				continue;
			}
			bool raised = mark == "^";
			if (raised || mark == "_")
				(void)raw();
			else
			{
				// A run of characters such as ²⁺ is one script.
				raised = !plainScript(mark, true).isEmpty();
				QString run;
				while (!plainScript(peek(), raised).isEmpty())
					run += plainScript(next(), raised);
				push("{" + run + "}");
			}
			auto& target = raised ? above : below;
			if (target)
				throw Failure{ raised ? "Double superscript"
									  : "Double subscript" };
			target = argument(smaller(style));
		}
		if (!above && !below)
		{
			base.leaning += base.slant;
			base.width += std::exchange(base.slant, 0);
			return base;
		}
		return base.limits ? overUnder(base, above, below, scaleOf(style))
						   : attach(base, above, below, style);
	}
	// Puts scripts above and below the base.
	static Box overUnder(const Box& base,
					  const std::optional<Box>& above,
					  const std::optional<Box>& below,
					  double size)
	{
		Box box;
		box.kind = base.kind;
		box.core = base.core;
		box.width = std::max(
		  { base.width, above ? above->width : 0, below ? below->width : 0 });
		place(box, base, (box.width - base.width) / 2, 0);
		if (above)
			place(box,
				  *above,
				  (box.width - above->width) / 2 + base.slant / 2,
				  -base.ascent - above->descent -
					std::max(111 * size, 200 * size - above->descent));
		if (below)
			place(box,
				  *below,
				  (box.width - below->width) / 2 - base.slant / 2,
				  base.descent + below->ascent +
					std::max(167 * size, 600 * size - below->ascent));
		return box;
	}
	static Box attach(const Box& base,
					  const std::optional<Box>& above,
					  const std::optional<Box>& below,
					  Style style)
	{
		const double size = scaleOf(style), small = scaleOf(smaller(style));
		Box box = base;
		// Tall bases carry their scripts at their corners.
		const bool tall = base.height() > 1100 * size;
		double up = tall ? base.ascent - 386 * small : 0;
		double down = tall ? base.descent + 50 * small : 0;
		if (above)
			up = std::max({ up,
							(style == Display ? 413 : 363) * size,
							above->descent + xHeight * size / 4 });
		if (below)
			down =
			  std::max({ down,
						 (above ? 247 : 150) * size,
						 above ? 0 : below->ascent - xHeight * size * 4 / 5 });
		if (above && below)
		{
			const double gap = (up - above->descent) - (below->ascent - down);
			if (gap < 4 * rule * size)
				down += 4 * rule * size - gap;
		}
		double width = base.width;
		// The slant of a letter or an integral moves only the upper script.
		if (above)
		{
			place(box, *above, base.width + base.slant, -up);
			width = std::max(width, base.width + base.slant + above->width);
		}
		if (below)
		{
			place(box, *below, base.width, down);
			width = std::max(width, base.width + below->width);
		}
		box.width = width + 50 * size;
		box.slant = box.leaning = box.skew = 0;
		return box;
	}

	// One argument, in braces or a single symbol.
	Box argument(Style style)
	{
		skipSpaces();
		const auto& token = peek();
		if (atEnd(token) || token == "^" || token == "_")
			throw Failure{ "Missing argument" };
		auto box = atom(style);
		box.kind = Class::Ordinary;
		box.limits = false;
		return box;
	}
	Box atom(Style style)
	{
		// Commands take arguments without braces, so \hat\hat... nests too.
		const Nesting nesting(atoms, 2 * maxNesting);
		if (++drawn > maxAtoms)
			throw Failure{ "This formula is too large." };
		const auto token = next();
		if (token.isEmpty())
			throw Failure{ "Missing argument" };
		if (token == "{" || token == "\\begingroup")
		{
			auto inner = list(style);
			if (!accept(token == "{" ? "}" : "\\endgroup"))
				throw Failure{ token == "{" ? "Missing }"
											: "Missing \\endgroup" };
			inner.core = inner.kind;
			inner.kind = Class::Ordinary;
			return inner;
		}
		const double size = scaleOf(style);
		Box box;
		if (token == "~" || token == " ")
			box = space(em / 3 * size);
		else if (token.startsWith("\\verb") && !isLetterAt(token, 5))
			box = monospaced(token.sliced(std::min<qsizetype>(6, token.size())),
							 size);
		else if (token.startsWith('\\'))
			box = run(token.sliced(1), style);
		else if (inText)
			box = textCharacter(token, style);
		else
			box = character(token, style);
		box.core = box.kind;
		return box;
	}
	static bool isLetterAt(const QString& text, qsizetype i)
	{
		return i >= text.size() || text.at(i).isLetter();
	}
	Box run(const QString& name, Style style)
	{
		const auto handler = commands().constFind(name);
		if (handler == commands().cend())
			throw Failure{ switches().contains(name)
							 ? "Unexpected \\" + name
							 : "Unknown command \\" + name };
		return (this->**handler)(name, style);
	}
	static Box sized(const Box& box, Class kind, double size)
	{
		auto result = scaled(box, size, size);
		result.kind = kind;
		return result;
	}
	Box character(const QString& token, Style style)
	{
		const double size = scaleOf(style);
		const auto code = token.toUcs4().first();
		const auto c = token.at(0);
		if (code < 128 && c.isLetterOrNumber())
			return sized(letter(code), Class::Ordinary, size);
		const auto main = [&](char32_t drawnCode, Class kind)
		{
			return sized(
			  glyph(drawnCode, symbolLook(drawnCode, Face::Main)), kind, size);
		};
		switch (code)
		{
			case U'+':
				return main(code, Class::Binary);
			case U'-':
				return operatorText ? main(U'-', Class::Ordinary)
									: main(U'−', Class::Binary);
			case U'*':
				return operatorText ? main(U'*', Class::Ordinary)
									: main(U'∗', Class::Binary);
			case U'=':
			case U'<':
			case U'>':
			case U':':
				return main(code, Class::Relation);
			case U'(':
			case U'[':
				return main(code, Class::Opening);
			case U')':
			case U']':
			case U'!':
			case U'?':
				return main(code, Class::Closing);
			case U',':
			case U';':
				return main(code, Class::Punctuation);
			case U'|':
				return main(U'∣', Class::Ordinary);
			case U'`':
				return main(U'‘', Class::Ordinary);
			case U'"':
				return main(U'”', Class::Ordinary);
			case U'#':
			case U'$':
			case U'^':
			case U'_':
			case U'}':
			case U'&':
				throw Failure{ "Unexpected " + token };
			default:
				break;
		}
		if (const auto plain = plainLetter(code))
		{
			const auto outer = std::exchange(alphabet, plain->alphabet);
			const bool before = std::exchange(heavy, plain->heavy);
			auto box = sized(letter(plain->code), Class::Ordinary, size);
			alphabet = outer;
			heavy = before;
			return box;
		}
		if (const auto command = tex::commandFor(code); !command.isEmpty())
		{
			push(command);
			return atom(style);
		}
		if (const auto* symbol = tex::symbolFor(code))
			return sized(glyph(symbol->code, symbolLook(symbol->code, symbol->face)),
						 symbol->kind,
						 size);
		for (auto it = tex::bigOperators().cbegin();
			 it != tex::bigOperators().cend();
			 ++it)
			if (it.value() == code)
				return bigOperator(it.key() == "intop" ? "int" : it.key(),
								   style);
		return sized(anyLetter(token, symbolLook(code, Face::Main)),
					 Class::Ordinary,
					 size);
	}
	Look symbolLook(char32_t code, Face face) const
	{
		const bool bold = heavy || (alphabet == Alphabet::Bold &&
									face == Face::Main && heavyLetter(code));
		if (!bold)
			return { face };
		return face == Face::Main && font(Face::Bold).supportsCharacter(code)
				 ? Look{ Face::Bold }
				 : Look{ face, true };
	}
	static bool heavyLetter(char32_t code)
	{
		return code >= U'Α' && code <= U'Ω';
	}
	Look letterLook(char32_t code) const
	{
		const bool digit = code >= U'0' && code <= U'9';
		const bool capital = code >= U'A' && code <= U'Z';
		const Look upright =
		  heavy ? Look{ Face::Bold } : Look{ Face::Main };
		switch (alphabet)
		{
			case Alphabet::Normal:
				return digit ? upright : Look{ Face::Italic, heavy };
			case Alphabet::Roman:
				return upright;
			case Alphabet::Bold:
				return { Face::Bold };
			case Alphabet::Italic:
				return digit ? Look{ Face::Main, heavy, true }
							 : Look{ Face::Italic, heavy };
			case Alphabet::Blackboard:
				return capital || code == U'k' ? Look{ Face::Symbols, heavy }
											   : upright;
			case Alphabet::Calligraphic:
				return capital ? Look{ Face::Calligraphic, heavy }
							   : Look{ Face::Italic, heavy };
			case Alphabet::Fraktur:
				return { Face::Fraktur, heavy };
			case Alphabet::Sans:
				return { Face::Sans, heavy };
			case Alphabet::SlantedSans:
				return { Face::Sans, heavy, true };
			case Alphabet::Mono:
				return { Face::Mono, heavy };
		}
		return {};
	}
	Box letter(char32_t code) const
	{
		const auto look = letterLook(code);
		auto box = glyph(code, look);
		if (look.face == Face::Italic || look.face == Face::Calligraphic)
			box.skew = skewOf(code);
		return box;
	}
	// Draws é as e with an accent, since the fonts have no accented letters.
	static Box anyLetter(const QString& token, Look look)
	{
		const auto parts = token.normalized(QString::NormalizationForm_D);
		const auto code = token.toUcs4().first();
		const auto mark =
		  parts.size() == 2 ? textAccent(parts.at(1)) : char32_t(0);
		if (!mark || !font(Face::Main).supportsCharacter(parts.at(0).unicode()))
			return glyph(code, look);
		return accented(parts.at(0).unicode(), mark, look);
	}
	static Box accented(char32_t base, char32_t mark, Look look)
	{
		const bool dotless = mark != U'¸' && (base == U'i' || base == U'j');
		auto body =
		  dotless && look.face != Face::Italic
			? glyph(base == U'i' ? U'ı' : U'ȷ', look)
		  : dotless ? glyph(base == U'i' ? 0xE131 : 0xE237, look)
					: glyph(base, look);
		return capped(body, glyph(mark, Look{ look.face == Face::Bold
												? Face::Bold
												: Face::Main }), 1);
	}
	// Centers a mark that is drawn for the height of an x over the body.
	static Box capped(const Box& body, const Box& cap, double size)
	{
		const auto drawn = cap.bounds();
		Box box = body;
		const double lift = std::max(0.0, body.ascent - xHeight * size);
		const double x =
		  (body.width - body.leaning - drawn.width()) / 2 - drawn.left() +
		  body.skew;
		for (const auto& layer : cap.layers)
			box.add(layer.path.translated(x, -lift), layer.color);
		box.ascent = std::max(box.ascent, lift - drawn.top());
		return box;
	}
	static Box space(double width)
	{
		Box box;
		box.kind = Class::Space;
		box.width = width;
		return box;
	}

	// Text.
	Look textLook() const
	{
		if (words.face != Face::Main)
			return words;
		if (words.slanted)
			return { Face::Italic, words.heavy };
		return { words.heavy ? Face::Bold : Face::Main };
	}
	Box textCharacter(const QString& token, Style style)
	{
		const double size = scaleOf(style);
		if (token == "$")
			return mathInText("$", style);
		if (token == "^" || token == "_" || token == "#" || token == "}" ||
			token == "&")
			throw Failure{ "Unexpected " + token + " in text" };
		const auto repeats = [&](const char* mark)
		{
			if (words.face == Face::Mono || token != mark || peek() != mark)
				return false;
			(void)raw();
			return true;
		};
		QString shown = token;
		if (repeats("-"))
		{
			shown = u"–"_s;
			if (accept("-"))
				shown = u"—"_s;
		}
		else if (repeats("`"))
			shown = u"“"_s;
		else if (repeats("'") || token == "\"")
			shown = u"”"_s;
		else if (token == "`")
			shown = u"‘"_s;
		else if (token == "'")
			shown = u"’"_s;
		auto look = textLook();
		if (look.face == Face::Italic && !token.at(0).isLetter())
			look = { Face::Main, look.heavy, true };
		auto box = anyLetter(shown, look);
		// Letters in words stand closer than in products.
		if (look.face == Face::Italic)
			box.width -= 20;
		box.slant = 0;
		return sized(box, Class::Ordinary, size);
	}
	Box mathInText(const QString& end, Style style)
	{
		const auto letters = std::exchange(alphabet, Alphabet::Normal);
		const bool bold = std::exchange(heavy, false);
		inText = false;
		auto box = list(style);
		if (!accept(end))
			throw Failure{ "Missing " + end };
		inText = true;
		alphabet = letters;
		heavy = bold;
		return box;
	}
	Box openMath(const QString&, Style style)
	{
		if (!inText)
			throw Failure{ "Unexpected \\(" };
		return mathInText("\\)", style);
	}
	// Reads an argument as text.
	Box textArgument(Style style)
	{
		const bool outer = std::exchange(inText, true);
		auto box = argument(style);
		inText = outer;
		return box;
	}
	Box text(const QString& name, Style style)
	{
		const auto outer = words;
		if (!inText || name == "textnormal")
			words = {};
		if (name == "textbf")
			words.heavy = true;
		else if (name == "textmd")
			words.heavy = false;
		else if (name == "textit" || name == "emph")
			words.slanted = name == "textit" || !words.slanted;
		else if (name == "textup")
			words.slanted = false;
		else if (name == "textsf")
			words.face = Face::Sans;
		else if (name == "texttt")
			words.face = Face::Mono;
		else if (name == "textrm")
			words.face = Face::Main;
		auto box = textArgument(style);
		words = outer;
		return box;
	}
	Box textMark(const QString& name, Style style)
	{
		static const QHash<QString, char32_t> all{
			{ "'", U'ˊ' }, { "`", U'ˋ' }, { "^", U'ˆ' }, { "\"", U'¨' },
			{ "~", U'˜' }, { "=", U'ˉ' }, { ".", U'˙' }, { "u", U'˘' },
			{ "v", U'ˇ' }, { "H", U'˝' }, { "r", U'˚' }
		};
		if (!inText)
			throw Failure{ "\\" + name + " needs \\text" };
		const auto value = rawArgument();
		const auto content = value.size() == 1 ? value.first().text : QString{};
		const auto base = content == "\\i"			  ? QStringLiteral("i")
						  : content == "\\j"		  ? QStringLiteral("j")
						  : content.startsWith('\\') ? QString{}
													 : content;
		if (base.size() != 1 || !base.at(0).isLetter())
			throw Failure{ "\\" + name + " needs one letter" };
		return sized(
		  accented(base.at(0).unicode(), all.value(name), textLook()),
		  Class::Ordinary,
		  scaleOf(style));
	}
	Box circled(const QString&, Style style)
	{
		const auto body = textArgument(style);
		const double size = scaleOf(style);
		const auto ring = scaled(glyph(U'◯', Face::Main), size, size);
		Box box = ring;
		box.kind = Class::Ordinary;
		place(box, scaled(body, 0.8, 0.8),
			  (ring.width - 0.8 * body.width) / 2,
			  -axis * size + 0.8 * (body.ascent - body.descent) / 2);
		return box;
	}
	static Box monospaced(const QString& text, double size)
	{
		Box box;
		for (const auto code : text.toUcs4())
		{
			const auto part = glyph(code == U' ' ? U'\u00a0' : code, Face::Mono);
			place(box, part, box.width, 0);
			box.width += part.width;
		}
		return scaled(box, size, size);
	}

	// Commands without a layout of their own.
	Box symbol(const QString& name, Style style)
	{
		const auto found = tex::symbols().constFind(name);
		const double size = scaleOf(style);
		if (found->code >= U'⟦' && (found->code <= U'⟧' || found->code == U'⦃' ||
									found->code == U'⦄'))
			return sized(delimiter(found->code, 1000), found->kind, size);
		auto look = symbolLook(found->code, found->face);
		if (alphabet == Alphabet::Italic && found->code >= U'Γ' &&
			found->code <= U'Ω')
			look = { Face::Italic, heavy };
		auto box = glyph(found->code, look);
		if (look.face == Face::Italic)
			box.skew = skewOf(found->code);
		return sized(box, found->kind, size);
	}
	Box fixedSpace(const QString& name, Style style)
	{
		return space(spaces().value(name) * scaleOf(style));
	}
	static const QHash<QString, double>& spaces()
	{
		static const QHash<QString, double> all{
			{ ",", em / 6 },		  { ":", em * 4 / 18 },
			{ ">", em * 4 / 18 },	  { ";", em * 5 / 18 },
			{ "!", -em / 6 },		  { " ", em / 3 },
			{ "quad", em },			  { "qquad", 2 * em },
			{ "thinspace", em / 6 },  { "medspace", em * 4 / 18 },
			{ "enspace", em / 2 },	  { "thickspace", em * 5 / 18 },
			{ "space", em / 3 },	  { "nobreakspace", em / 3 },
			{ "negthinspace", -em / 6 }, { "negmedspace", -em * 4 / 18 },
			{ "negthickspace", -em * 5 / 18 }
		};
		return all;
	}
	Box kern(const QString&, Style style)
	{
		(void)accept("*");
		return space(dimension(scaleOf(style)));
	}
	Box styled(const QString& name, Style style)
	{
		if (inText)
			throw Failure{ "\\" + name + " needs math" };
		const auto outer = alphabet;
		const bool before = heavy;
		if (name == "boldsymbol" || name == "bm")
			heavy = true;
		else
			alphabet = alphabets().value(name);
		auto box = argument(style);
		alphabet = outer;
		heavy = before;
		return box;
	}
	static const QHash<QString, Alphabet>& alphabets()
	{
		static const QHash<QString, Alphabet> all{
			{ "mathrm", Alphabet::Roman },
			{ "mathbf", Alphabet::Bold },
			{ "mathit", Alphabet::Italic },
			{ "mathnormal", Alphabet::Normal },
			{ "mathbb", Alphabet::Blackboard },
			{ "mathcal", Alphabet::Calligraphic },
			{ "mathscr", Alphabet::Calligraphic },
			{ "mathfrak", Alphabet::Fraktur },
			{ "mathsf", Alphabet::Sans },
			{ "mathsfit", Alphabet::SlantedSans },
			{ "mathtt", Alphabet::Mono }
		};
		return all;
	}
	Box poorBold(const QString&, Style style)
	{
		const auto body = argument(style);
		const double step = 18 * scaleOf(style);
		// Nested in itself, this triples the outline each time.
		int elements = 0;
		for (const auto& layer : body.layers)
			elements += layer.path.elementCount();
		if (elements > 100000)
			throw Failure{ "This formula is too large." };
		Box box;
		for (int i = 0; i < 3; ++i)
			place(box, body, i * step, 0);
		box.width = body.width + 2 * step;
		return box;
	}
	Box bigOperator(const QString& name, Style style)
	{
		const double size = scaleOf(style);
		const bool large = style == Display;
		const bool ring = name == "oiint" || name == "oiiint";
		const char32_t code = name == "oiint"	 ? U'∬'
							  : name == "oiiint" ? U'∭'
												 : tex::bigOperators().value(name);
		auto box = glyph(code, large ? Face::Size2 : Face::Size1);
		// Integrals lean, and their glyphs are narrower than they look.
		const bool integral = name.contains("int");
		if (ring)
		{
			const auto bounds = box.bounds();
			const double w = bounds.width() * (large ? 0.72 : 0.8),
						 h = large ? 620 : 420, thick = large ? 48 : 40;
			const QRectF outer(
			  bounds.center().x() - w / 2, bounds.center().y() - h / 2, w, h);
			QPainterPath out, in;
			out.addRoundedRect(outer, h / 2, h / 2);
			in.addRoundedRect(outer.adjusted(thick, thick, -thick, -thick),
							  h / 2 - thick,
							  h / 2 - thick);
			// An outline runs counterclockwise and its hole clockwise.
			box.add(out.toReversed());
			box.add(in);
		}
		const double shift = (box.ascent - box.descent) / 2 - axis;
		Box centered;
		place(centered, box, 0, shift);
		centered.width = box.width;
		centered.slant = integral ? (large ? 445 : 195) : 0;
		auto result = sized(centered, Class::Operator, size);
		result.limits = style == Display && (!integral || name == "intop");
		return result;
	}
	Box plainWords(const QString& text, double size) const
	{
		Box box;
		for (const auto c : text)
		{
			auto part = glyph(c.unicode(), heavy ? Face::Bold : Face::Main);
			place(box, part, box.width, 0);
			box.width += part.width;
		}
		return scaled(box, size, size);
	}
	Box namedOperator(const QString& name, Style style)
	{
		auto box = plainWords(name, scaleOf(style));
		box.kind = Class::Operator;
		box.limits = stackedOperators().contains(name) && style == Display;
		return box;
	}
	Box ownOperator(const QString&, Style style)
	{
		const bool star = accept("*");
		const auto outer = std::exchange(alphabet, Alphabet::Roman);
		const bool before = std::exchange(operatorText, true);
		auto box = argument(style);
		operatorText = before;
		alphabet = outer;
		box.kind = Class::Operator;
		box.limits = star && style == Display;
		return box;
	}
	Box classified(const QString& name, Style style)
	{
		static const QHash<QString, Class> all{
			{ "mathord", Class::Ordinary },	 { "mathop", Class::Operator },
			{ "mathbin", Class::Binary },	 { "mathrel", Class::Relation },
			{ "mathopen", Class::Opening },	 { "mathclose", Class::Closing },
			{ "mathpunct", Class::Punctuation }, { "mathinner", Class::Inner }
		};
		auto box = argument(style);
		box.kind = all.value(name);
		box.limits = box.kind == Class::Operator && style == Display;
		return box;
	}
	Box dots(const QString&, Style style)
	{
		// Between operators the dots stand on the axis.
		const auto token = peek();
		static const QSet<QString> signs{ "+", "-", "*", "=", "<", ">" };
		bool centered = signs.contains(token);
		if (token.startsWith('\\'))
		{
			const auto found = tex::symbols().constFind(token.sliced(1));
			centered = found != tex::symbols().cend()
						 ? found->kind == Class::Binary ||
							 found->kind == Class::Relation
						 : tex::bigOperators().contains(token.sliced(1)) ||
							 token == "\\mathrel" || token == "\\mathbin";
		}
		return symbol(centered && !inText ? "cdots" : "ldots", style);
	}
	Box character16(const QString&, Style style)
	{
		// A number after \char is decimal, 'octal or "hexadecimal.
		QString digits;
		int base = 10;
		const auto first = peek();
		if (first == "`")
		{
			(void)raw();
			auto token = raw().text;
			if (token.startsWith('\\'))
				token.remove(0, 1);
			return sized(glyph(token.toUcs4().value(0), Face::Main),
						 Class::Ordinary,
						 scaleOf(style));
		}
		const bool braces = accept("{");
		if (peek() == "\"" || peek() == "'")
			base = next() == "'" ? 8 : 16;
		static const QRegularExpression digit("^[0-9a-fA-F]$");
		while (digits.size() < 7 && digit.match(peek()).hasMatch())
			digits += next();
		bool number = false;
		const auto code = digits.toUInt(&number, base);
		if (!number || code < 32 || code > 0x10FFFF ||
			(code >= 0xD800 && code < 0xE000) || (braces && !accept("}")))
			throw Failure{ "Wrong number after \\char" };
		return sized(glyph(code, Face::Main), Class::Ordinary, scaleOf(style));
	}

	// Fractions.
	Box divided(Style style, double thick, char32_t left, char32_t right,
				bool strut = false)
	{
		const auto inner = style == Display ? Text : smaller(style);
		auto top = argument(inner);
		const auto bottom = argument(inner);
		const double size = scaleOf(style);
		if (strut)
		{
			top.ascent = std::max(top.ascent, 850 * size);
			top.descent = std::max(top.descent, 350 * size);
		}
		const double middle = axis * size;
		const double gap = (style == Display ? 3 : 1) * rule * size +
						   (style == Display ? 0 : 20 * size);
		Box box;
		const double pad = 120 * size;
		box.width = std::max(top.width, bottom.width) + 2 * pad;
		const double up =
		  std::max((style == Display ? 677 : thick > 0 ? 394 : 444) * size,
				   middle + thick / 2 + gap + top.descent);
		const double down = std::max((style == Display ? 686 : 345) * size,
									 bottom.ascent + gap + thick / 2 - middle);
		place(box, top, (box.width - top.width) / 2, -up);
		place(box, bottom, (box.width - bottom.width) / 2, down);
		if (thick > 0)
			box.add(bar(pad / 2, -middle - thick / 2, box.width - pad, thick));
		// The empty delimiters of a plain fraction are part of its padding.
		if (left != U'.' || right != U'.')
			box = fenced(box, left, right, size);
		box.kind = Class::Inner;
		return box;
	}
	Box fraction(const QString& name, Style style)
	{
		const bool binomial = name.endsWith("binom");
		if (name == "cfrac")
			(void)rawOptional();
		if (name.startsWith('d') || name == "cfrac")
			style = Display;
		else if (name.startsWith('t'))
			style = Text;
		return divided(style,
					   binomial ? 0 : rule * scaleOf(style),
					   binomial ? U'(' : U'.',
					   binomial ? U')' : U'.',
					   name == "cfrac");
	}
	Box generalFraction(const QString&, Style style)
	{
		const auto side = [this]
		{
			const auto content = rawArgument();
			if (content.isEmpty())
				return U'.';
			const auto code = content.size() == 1
								? tex::delimiterCode(content.first().text)
								: char32_t(0);
			if (!code)
				throw Failure{ "Unknown delimiter " + joined(content) };
			return code;
		};
		const auto left = side(), right = side();
		const auto thickness = joined(rawArgument()).trimmed();
		const auto styleName = joined(rawArgument()).trimmed();
		if (!styleName.isEmpty())
		{
			if (styleName.size() != 1 || styleName.at(0) < '0' || styleName.at(0) > '3')
				throw Failure{ "Wrong style " + styleName };
			style = Style(styleName.toInt());
		}
		const double size = scaleOf(style);
		const double thick = thickness.isEmpty()
							   ? rule * size
							   : std::max(0.0, length(thickness, size));
		return divided(style, thick, left, right);
	}

	// Delimiters.
	static Box fenced(const Box& body,
					  char32_t left,
					  char32_t right,
					  double size)
	{
		const double reach =
		  std::max(body.ascent - axis * size, body.descent + axis * size);
		const double wanted =
		  std::max(2 * reach * 0.901, 2 * reach - 500 * size) / size;
		const auto open = scaled(delimiter(left, wanted), size, size);
		const auto close = scaled(delimiter(right, wanted), size, size);
		Box box;
		place(box, open, 0, 0);
		place(box, body, open.width, 0);
		place(box, close, open.width + body.width, 0);
		box.width = open.width + body.width + close.width;
		box.kind = Class::Inner;
		return box;
	}
	char32_t fence()
	{
		const bool braces = accept("{");
		const auto token = next();
		const auto code = tex::delimiterCode(token);
		if (!code)
			throw Failure{ token.isEmpty() ? "Missing delimiter"
										   : "Unknown delimiter " + token };
		if (braces && !accept("}"))
			throw Failure{ "Missing }" };
		return code;
	}
	Box leftRight(const QString&, Style style)
	{
		const double size = scaleOf(style);
		const auto open = fence();
		QList<Box> parts{ list(style) };
		QList<char32_t> middles;
		while (accept("\\middle"))
		{
			middles.append(fence());
			parts.append(list(style));
		}
		if (!accept("\\right"))
			throw Failure{ "Missing \\right" };
		const auto close = fence();
		Box body = parts.first();
		for (const auto& part : std::as_const(parts))
		{
			body.ascent = std::max(body.ascent, part.ascent);
			body.descent = std::max(body.descent, part.descent);
		}
		const double reach =
		  std::max(body.ascent - axis * size, body.descent + axis * size);
		for (qsizetype i = 0; i < middles.size(); ++i)
		{
			const auto mark =
			  scaled(delimiter(middles.at(i), 2 * reach / size), size, size);
			place(body, mark, body.width, 0);
			body.width += mark.width;
			place(body, parts.at(i + 1), body.width, 0);
			body.width += parts.at(i + 1).width;
		}
		return fenced(body, open, close, size);
	}
	Box bigDelimiter(const QString& name, Style style)
	{
		const auto step =
		  name.last(1) == "l" || name.last(1) == "r" || name.last(1) == "m"
			? name.chopped(1)
			: name;
		const auto side = name.sliced(step.size());
		const double size = scaleOf(style);
		auto box = scaled(delimiter(fence(),
									step == "big"	 ? 1200
									: step == "Big"	 ? 1800
									: step == "bigg" ? 2400
													 : 3000),
						  size,
						  size);
		box.kind = side == "l"	 ? Class::Opening
				   : side == "r" ? Class::Closing
				   : side == "m" ? Class::Relation
								 : Class::Ordinary;
		return box;
	}
	// \set{x|...} and \braket{a|b} take a plain bar as their divider.
	Box divider(const QString& name, Style style)
	{
		auto content = rawArgument();
		const bool stretched = name.at(0).isUpper();
		const bool set = name.toLower() == "set";
		Tokens divided;
		int depth = 0;
		bool first = true;
		for (const auto& token : std::as_const(content))
		{
			depth += token.text == "{" ? 1 : token.text == "}" ? -1 : 0;
			const bool plain = token.text == "|" || token.text == "\\vert" ||
							   token.text == "\\VERT";
			if (depth || !plain || (set && !first))
			{
				divided.append(token);
				continue;
			}
			first = false;
			divided += tokensOf(!stretched ? "\\mid "
								: set	   ? "\\;\\middle\\vert\\; "
										   : "\\,\\middle\\vert\\, ");
		}
		push(tokensOf(!stretched ? "\\,\\}}"
					  : set		 ? "\\:\\right\\}}"
								 : "\\right\\rangle}"));
		push(divided);
		push(tokensOf(!stretched ? "{\\{\\,"
					  : set		 ? "{\\left\\{\\:"
								 : "{\\left\\langle "));
		return argument(style);
	}

	// Roots, lines and marks around a formula.
	Box root(const QString&, Style style)
	{
		const auto degree = optional(Tiny);
		const auto body = argument(style);
		const double size = scaleOf(style), thick = rule * size;
		const double gap =
		  thick + (style == Display ? xHeight * size : thick) / 4;
		const double wanted = (body.height() + gap + thick) / size;
		Box sign;
		for (const auto face :
			 { Face::Main, Face::Size1, Face::Size2, Face::Size3, Face::Size4 })
		{
			sign = glyph(U'√', face);
			if (sign.height() >= wanted)
				break;
		}
		if (sign.height() < wanted)
		{
			const auto path =
			  assembled(0xE001, 0, U'⎷', 0xE000, wanted);
			sign = {};
			sign.add(path);
			sign.width = 1056;
			sign.ascent = -path.boundingRect().top();
			sign.descent = path.boundingRect().bottom();
		}
		sign = scaled(sign, size, size);
		const double extra = std::max(0.0, sign.height() - wanted * size) / 2;
		const double top = body.ascent + gap + thick + extra;
		Box box;
		double x = 0;
		if (degree)
		{
			// The degree ends a little before the long stroke of the sign.
			const double reach = em * 10 / 18 * size;
			x = std::max(0.0, em * 5 / 18 * size + degree->width - reach);
			place(box,
				  *degree,
				  x + reach - degree->width,
				  -0.6 * top + 0.4 * body.descent);
		}
		const double corner = sign.bounds().right();
		place(box, sign, x, sign.ascent - top);
		// Overlap a little, so that no seam shows.
		const double edge = x + corner - 6 * size;
		box.add(bar(edge, -top, body.width + 12 * size, thick));
		place(box, body, edge + 6 * size, 0);
		box.width = edge + body.width + 60 * size;
		box.ascent = std::max(box.ascent, top + thick);
		return box;
	}
	Box accent(const QString& name, Style style)
	{
		const auto body = argument(style);
		const double size = scaleOf(style);
		return capped(
		  body, scaled(glyph(accents().value(name), Face::Main), size, size), size);
	}
	static const QHash<QString, char32_t>& accents()
	{
		static const QHash<QString, char32_t> all{
			{ "hat", U'ˆ' },   { "bar", U'ˉ' },		  { "dot", U'˙' },
			{ "ddot", U'¨' },  { "tilde", U'˜' },	  { "check", U'ˇ' },
			{ "breve", U'˘' }, { "acute", U'ˊ' },	  { "grave", U'ˋ' },
			{ "mathring", U'˚' }, { "vec", U'\u20d7' }
		};
		return all;
	}
	Box manyDots(const QString& name, Style style)
	{
		const auto body = argument(style);
		const double size = scaleOf(style);
		Box cap;
		const auto dot = glyph(U'˙', Face::Main);
		for (int i = 0; i < (name == "dddot" ? 3 : 4); ++i)
			place(cap, dot, 210 * i, 0);
		return capped(body, scaled(cap, size, size), size);
	}
	// The hat or tilde that fits the width, from several sizes of glyphs.
	static QPainterPath wideMark(char32_t code, double width)
	{
		Box best = glyph(code, Face::Main);
		for (const auto face : { Face::Size1,
								 Face::Size2,
								 Face::Size3,
								 Face::Size4,
								 Face::Symbols })
		{
			const auto larger = glyph(code, face);
			if (larger.bounds().width() > width * 1.1)
				break;
			best = larger;
		}
		auto path = best.layers.value(0).path;
		const auto bounds = path.boundingRect();
		if (width > bounds.width())
			path = QTransform::fromScale(width / bounds.width(), 1).map(path);
		return path;
	}
	Box wideAccent(const QString& name, Style style)
	{
		const auto body = argument(style);
		const double size = scaleOf(style);
		auto path = wideMark(name == "widetilde" || name == "utilde" ? U'˜'
																	 : U'ˆ',
							 body.width / size);
		if (name == "widecheck")
		{
			const double middle = path.boundingRect().center().y();
			path = turned(path,
						  QTransform(1, 0, 0, -1, 0, 2 * middle));
		}
		if (name == "utilde")
		{
			Box box = body;
			beside(box, path, size, false, 80);
			return box;
		}
		Box cap;
		cap.add(path);
		return capped(body, scaled(cap, size, size), size);
	}
	// Centers a path over or under the box and makes room for it.
	static void beside(Box& box,
					   const QPainterPath& path,
					   double size,
					   bool above,
					   double gap)
	{
		const auto drawn = QTransform::fromScale(size, size).map(path);
		const auto bounds = drawn.boundingRect();
		const double extra = std::max(0.0, bounds.width() - box.width);
		if (extra > 0)
		{
			Box wider;
			place(wider, box, extra / 2, 0);
			wider.width = box.width + extra;
			wider.kind = box.kind;
			box = wider;
		}
		const double top = above
							 ? -box.ascent - gap * size - bounds.height()
							 : box.descent + gap * size;
		box.add(drawn.translated((box.width - bounds.width()) / 2 - bounds.left(),
								 top - bounds.top()));
		(above ? box.ascent : box.descent) += gap * size + bounds.height();
	}
	struct Arrow
	{
		char32_t code;
		Face face = Face::Main;
	};
	// An arrow of at least the given width, with its shaft pulled out.
	static QPainterPath arrowPath(Arrow arrow, double width)
	{
		const auto path = glyph(arrow.code, arrow.face).layers.value(0).path;
		const double by = width - path.boundingRect().width();
		return by > 0 ? pulled(path, by, false) : path;
	}
	Box arrowMark(const QString& name, Style style)
	{
		static const QHash<QString, char32_t> all{
			{ "overrightarrow", U'→' },
			{ "overleftarrow", U'←' },
			{ "overleftrightarrow", U'↔' },
			{ "Overrightarrow", U'⇒' },
			{ "overrightharpoon", U'⇀' },
			{ "overleftharpoon", U'↼' },
			{ "underrightarrow", U'→' },
			{ "underleftarrow", U'←' },
			{ "underleftrightarrow", U'↔' }
		};
		const double size = scaleOf(style);
		auto box = argument(style);
		const bool above = !name.startsWith("under");
		// A light arrow suits a short formula better than a wide one.
		beside(box,
			   arrowPath({ all.value(name) }, box.width / size),
			   size,
			   above,
			   above ? 40 : 60);
		box.slant = box.leaning = box.skew = 0;
		return box;
	}
	Box lined(const QString& name, Style style)
	{
		auto box = argument(style);
		const double size = scaleOf(style), gap = 3 * rule * size;
		if (name == "overline")
		{
			box.add(bar(0,
						-box.ascent - gap - rule * size,
						box.width,
						rule * size));
			box.ascent += gap + 2 * rule * size;
		}
		else
		{
			box.add(bar(0, box.descent + gap, box.width, rule * size));
			box.descent += gap + 2 * rule * size;
		}
		return box;
	}
	Box brace(const QString& name, Style style)
	{
		auto box = argument(style);
		const double size = scaleOf(style);
		const bool above = name.startsWith("over");
		const double width = std::max(box.width / size, 800.0);
		QPainterPath path;
		if (name.endsWith("brace"))
			path = levelBrace(width, above);
		else if (name.endsWith("group"))
		{
			const auto side =
			  assembled(U'⎛', 0, U'⎝', U'⎜', std::max(width, 3700.0));
			path = turned(
			  side,
			  QTransform().rotate(above ? 90 : -90).scale(0.55, 1));
			const double natural = path.boundingRect().width();
			path = QTransform::fromScale(width / natural, 1).map(path);
		}
		else
		{
			// Brackets and segments differ in where their ends point.
			const bool bracket = name.endsWith("bracket");
			const double tick = bracket ? 200 : 240;
			const double barTop = bracket ? (above ? 0 : tick - 50) : tick / 2 - 25;
			addBar(path, 0, barTop, width, 50);
			addBar(path, 0, 0, 50, tick);
			addBar(path, width - 50, 0, 50, tick);
		}
		beside(box, path, size, above, 100);
		const bool labels =
		  name.endsWith("brace") || name.endsWith("bracket");
		box.limits = labels;
		box.kind = labels ? Class::Operator : Class::Ordinary;
		return box;
	}
	Box struck(const QString& name, Style style)
	{
		auto box = argument(style);
		const double size = scaleOf(style), thick = 46 * size;
		// Lines over a single letter reach a little past it.
		const double more = box.height() < 800 * size ? 120 * size : 0;
		const double top = -box.ascent - more, bottom = box.descent + more;
		if (name != "bcancel")
			box.add(line({ 0, bottom }, { box.width, top }, thick));
		if (name != "cancel")
			box.add(line({ 0, top }, { box.width, bottom }, thick));
		box.ascent += more;
		box.descent += more;
		return box;
	}
	Box struckText(const QString&, Style style)
	{
		auto box = argument(style);
		const double size = scaleOf(style);
		box.add(bar(0, -xHeight / 2 * size - 25 * size, box.width, 50 * size));
		return box;
	}
	Box angle(const QString&, Style style)
	{
		// The corner over a term in actuarial notation.
		const auto body = argument(style);
		const double size = scaleOf(style), thick = 49 * size;
		Box box;
		place(box, body, 30 * size, 0);
		box.width = body.width + 130 * size;
		const double top = body.ascent + 110 * size;
		box.add(bar(0, -top, box.width, thick));
		box.add(bar(box.width - thick, -top, thick, top + body.descent));
		box.ascent = top;
		box.width += 30 * size;
		return box;
	}
	Box phase(const QString&, Style style)
	{
		const auto body = argument(style);
		const double size = scaleOf(style), thick = 60 * size;
		const double bottom = body.descent + 160 * size;
		const double height = body.ascent + bottom;
		Box box;
		place(box, body, height / 2, 0);
		box.width = height / 2 + body.width + 40 * size;
		box.add(line({ thick / 2, bottom },
					 { height / 2 + thick / 2, -body.ascent },
					 thick));
		box.add(bar(0, bottom - thick / 2, box.width, thick));
		box.descent = bottom + thick / 2;
		return box;
	}
	Box framed(const Box& body, double size, const QColor& edge, const QColor& fill)
	{
		const double pad = 300 * size, thick = edge.isValid() || !fill.isValid()
												 ? rule * size
												 : 0;
		Box box;
		box.width = body.width + 2 * pad;
		const double top = -body.ascent - pad,
					 tall = body.height() + 2 * pad;
		if (fill.isValid())
			box.add(bar(0, top, box.width, tall), fill);
		if (thick > 0)
		{
			box.add(bar(0, top, thick, tall), edge);
			box.add(bar(box.width - thick, top, thick, tall), edge);
			box.add(bar(0, top, box.width, thick), edge);
			box.add(bar(0, top + tall - thick, box.width, thick), edge);
		}
		place(box, body, pad, 0);
		box.ascent = body.ascent + pad;
		box.descent = body.descent + pad;
		return box;
	}
	Box boxed(const QString& name, Style style)
	{
		const double size = scaleOf(style);
		return framed(name == "fbox" ? textArgument(style)
									 : argument(style == Text ? Display : style),
					  size,
					  {},
					  {});
	}
	Box colorBox(const QString& name, Style style)
	{
		QColor edge;
		if (name == "fcolorbox")
			edge = colorOf(joined(rawArgument()));
		const auto fill = colorOf(joined(rawArgument()));
		return framed(textArgument(style), scaleOf(style), edge, fill);
	}
	Box colored(const QString&, Style style)
	{
		const auto color = colorOf(joined(rawArgument()));
		auto box = argument(style);
		tint(box, color);
		// Color does not change what a sign is.
		box.kind = box.core;
		return box;
	}

	// Labels over and under.
	Box labeled(const QString& name, Style style)
	{
		const auto script = argument(smaller(style));
		skipSpaces();
		auto base = argument(style);
		base.kind = base.core;
		base.slant = 0;
		return name == "overset"
				 ? overUnder(base, script, std::nullopt, scaleOf(style))
				 : overUnder(base, std::nullopt, script, scaleOf(style));
	}
	Box longArrow(const QString& name, Style style)
	{
		static const QHash<QString, Arrow> all{
			{ "xrightarrow", { U'→' } },
			{ "xleftarrow", { U'←' } },
			{ "xleftrightarrow", { U'↔' } },
			{ "xRightarrow", { U'⇒' } },
			{ "xLeftarrow", { U'⇐' } },
			{ "xLeftrightarrow", { U'⇔' } },
			{ "xhookrightarrow", { U'↪' } },
			{ "xhookleftarrow", { U'↩' } },
			{ "xtwoheadrightarrow", { U'↠', Face::Symbols } },
			{ "xtwoheadleftarrow", { U'↞', Face::Symbols } },
			{ "xrightharpoonup", { U'⇀' } },
			{ "xrightharpoondown", { U'⇁' } },
			{ "xleftharpoonup", { U'↼' } },
			{ "xleftharpoondown", { U'↽' } },
			{ "xrightleftharpoons", { U'⇌' } },
			{ "xleftrightharpoons", { U'⇋', Face::Symbols } },
			{ "xtofrom", { U'⇄', Face::Symbols } },
			{ "xmapsto", { U'↦' } },
			{ "xlongequal", { U'=' } }
		};
		const double size = scaleOf(style);
		const auto below = optional(smaller(style));
		const auto over = argument(smaller(style));
		const double width =
		  std::max((std::max(over.width, below ? below->width : 0) +
					560 * scaleOf(style)) /
					 size,
				   1469.0);
		QPainterPath path;
		if (name.endsWith("equilibrium"))
		{
			// The favored direction has the longer arrow.
			const bool right = name == "xrightequilibrium";
			auto up = arrowPath({ U'⇀' }, right ? width : width * 0.65);
			auto down = arrowPath({ U'↽' }, right ? width * 0.65 : width);
			const auto top = up.boundingRect(), bottom = down.boundingRect();
			up.translate(width / 2 - top.center().x(), -290 - top.bottom());
			down.translate(width / 2 - bottom.center().x(),
						   -210 - bottom.top());
			path = up;
			path.addPath(down);
		}
		else
			path = arrowPath(all.value(name), width);
		const auto bounds = path.boundingRect();
		Box arrow;
		constexpr double side = 56;
		arrow.add(path.translated(side - bounds.left(), 0));
		arrow.ascent = std::max(0.0, -bounds.top());
		arrow.descent = std::max(0.0, bounds.bottom());
		arrow.width = bounds.width() + 2 * side;
		arrow = scaled(arrow, size, size);
		Box box = arrow;
		place(box,
			  over,
			  (arrow.width - over.width) / 2,
			  -arrow.ascent - 111 * size - over.descent);
		if (below)
			place(box,
				  *below,
				  (arrow.width - below->width) / 2,
				  arrow.descent + 167 * size + below->ascent);
		box.kind = Class::Relation;
		return box;
	}
	Box prescript(const QString&, Style style)
	{
		const auto small = smaller(style);
		skipSpaces();
		const auto above = argument(small), below = argument(small);
		const auto base = argument(style);
		const double size = scaleOf(style);
		const double wide = std::max(above.width, below.width);
		Box box;
		place(box, above, wide - above.width, -413 * size);
		place(box, below, wide - below.width, 247 * size);
		place(box, base, wide, 0);
		box.width = wide + base.width;
		return box;
	}
	Box negated(const QString&, Style style)
	{
		auto body = atom(style);
		const double size = scaleOf(style);
		const auto kind = body.kind == Class::Ordinary ? body.core : body.kind;
		const auto slash = scaled(glyph(0xE020, Face::Main), size, size);
		place(body,
			  slash,
			  body.width / 2 - slash.bounds().center().x(),
			  0);
		body.kind = kind;
		return body;
	}
	Box modulo(const QString& name, Style style)
	{
		const double size = scaleOf(style);
		auto box = name == "pod" ? Box{} : plainWords("mod", size);
		if (name == "bmod")
		{
			box.kind = Class::Binary;
			return box;
		}
		const auto value = argument(style);
		const double gap = name == "pod" ? 0 : em / 3 * size;
		Box inner = box;
		place(inner, value, box.width + gap, 0);
		inner.width = box.width + gap + value.width;
		if (name != "mod")
		{
			const auto open = scaled(glyph('(', Face::Main), size, size),
					   close = scaled(glyph(')', Face::Main), size, size);
			Box round;
			place(round, open, 0, 0);
			place(round, inner, open.width, 0);
			place(round, close, open.width + inner.width, 0);
			round.width = open.width + inner.width + close.width;
			inner = round;
		}
		const double before = (style == Display ? em : em * 8 / 18) * size;
		Box spaced;
		place(spaced, inner, before, 0);
		spaced.width = inner.width + before;
		return spaced;
	}

	// Space and position.
	Box phantom(const QString& name, Style style)
	{
		auto box = argument(style);
		box.layers.clear();
		if (name == "hphantom")
			box.ascent = box.descent = 0;
		if (name == "vphantom")
			box.width = box.slant = box.leaning = 0;
		return box;
	}
	Box smash(const QString&, Style style)
	{
		const auto side = joined(rawOptional().value_or(Tokens{}));
		auto box = argument(style);
		if (!side.contains('b'))
			box.ascent = 0;
		if (!side.contains('t'))
			box.descent = 0;
		return box;
	}
	Box overlap(const QString& name, Style style)
	{
		const auto body =
		  name.startsWith("math") ? argument(style) : textArgument(style);
		Box box;
		place(box,
			  body,
			  name.endsWith("llap")	  ? -body.width
			  : name.endsWith("clap") ? -body.width / 2
									  : 0,
			  0);
		return box;
	}
	Box raised(const QString&, Style style)
	{
		const double by = dimension(scaleOf(style));
		const auto body = textArgument(style);
		return moved(body, -by);
	}
	static Box moved(const Box& body, double y)
	{
		Box box;
		place(box, body, 0, y);
		box.width = body.width;
		return box;
	}
	Box centered(const QString&, Style style)
	{
		const auto body = argument(style);
		return moved(body,
					 (body.ascent - body.descent) / 2 - axis * scaleOf(style));
	}
	Box ruled(const QString&, Style style)
	{
		const double size = scaleOf(style);
		const auto lift = rawOptional();
		const double up = lift ? length(joined(*lift), size) : 0;
		const double width = dimension(size), height = dimension(size);
		Box box;
		box.width = std::max(0.0, width);
		if (width > 0 && height > 0)
			box.add(bar(0, -up - height, width, height));
		box.ascent = std::max(0.0, up + height);
		box.descent = std::max(0.0, -up);
		return box;
	}
	Box mirrored(const QString& name, Style style)
	{
		const auto body =
		  name == "reflectbox" ? textArgument(style) : argument(style);
		Box box = body;
		for (auto& layer : box.layers)
			layer.path =
			  turned(layer.path, QTransform(-1, 0, 0, 1, body.width, 0));
		box.slant = box.leaning = box.skew = 0;
		return box;
	}
	Box choice(const QString&, Style style)
	{
		QList<Tokens> choices;
		for (int i = 0; i < 4; ++i)
			choices.append(rawArgument());
		return typeset(choices.at(int(style)), style);
	}

	// Commands that write other TeX.
	Box chemical(const QString& name, Style style)
	{
		const auto content = rawGroup();
		const bool outer = std::exchange(inText, false);
		auto box = typeset(name == "ce" ? chemistry::equation(content)
										: chemistry::units(content),
						   style);
		inText = outer;
		return box;
	}
	Box address(const QString& name, Style style)
	{
		const auto target = rawArgument();
		if (name != "url")
			return argument(style);
		QString shown;
		for (const auto& token : target)
			shown += token.text;
		return monospaced(shown, scaleOf(style));
	}

	// Environments.
	Box substack(const QString&, Style style)
	{
		skipSpaces();
		if (!accept("{"))
			throw Failure{ "Missing {" };
		auto box = stackedLines(style, "c");
		if (!accept("}"))
			throw Failure{ "Missing }" };
		return box;
	}
	Box stackedLines(Style style, const QString& columns)
	{
		Layout layout;
		layout.columns = columns;
		layout.cell = std::max(style, Script);
		layout.stretch = 0.5;
		layout.columnsAllowed = false;
		return table(style, layout);
	}
	// Reads the rules before a row and returns whether each is dashed.
	QList<bool> levelRules()
	{
		QList<bool> found;
		while (peek() == "\\hline" || peek() == "\\hdashline")
			found.append(next() == "\\hdashline");
		return found;
	}
	double arrayStretch() const
	{
		const auto found = macros.constFind("arraystretch");
		if (found == macros.cend())
			return 1;
		bool number = false;
		const double value = joined(found->body).trimmed().toDouble(&number);
		if (!number || !(value > 0) || value > 20)
			throw Failure{ "Wrong \\arraystretch" };
		return value;
	}
	struct Row
	{
		QList<Box> cells;
		QList<bool> rules;
		double more = 0;
		std::optional<Box> tag;
	};
	Box table(Style style, const Layout& layout)
	{
		const double size = scaleOf(style);
		// Ends of rows and rules belong to this table and not to the text
		// or the letters around it.
		QList<Row> rows;
		QList<bool> last;
		const bool outermost = !layout.columnsAllowed && level == 0;
		auto outerTag =
		  layout.tags ? std::exchange(tag, std::nullopt) : std::nullopt;
		for (;;)
		{
			const auto rules = outermost ? QList<bool>{} : levelRules();
			if (!rows.isEmpty() && atEnd(peek()) && peek() != "&" &&
				peek() != "\\\\" && peek() != "\\cr")
			{
				last = rules;
				break;
			}
			Row row;
			row.rules = rules;
			for (;;)
			{
				const bool lead = layout.pairs && row.cells.size() % 2;
				row.cells.append(list(layout.cell, lead, !outermost));
				if (++cells > maxCells)
					throw Failure{ "Too many cells" };
				if (peek() != "&" || !layout.columnsAllowed)
					break;
				(void)raw();
			}
			if (layout.tags)
				row.tag = std::exchange(tag, std::nullopt);
			const bool more = peek() == "\\\\" || peek() == "\\cr";
			if (more)
			{
				(void)raw();
				(void)(!stack.isEmpty() && stack.constLast().text == "*" &&
					   accept("*"));
				if (!stack.isEmpty() && stack.constLast().text == "[")
					row.more = length(joined(*rawOptional()), size);
			}
			rows.append(row);
			if (!more)
				break;
		}
		if (layout.tags)
			tag = outerTag;
		if (outermost && rows.size() == 1)
		{
			tag = rows.first().tag;
			return rows.first().cells.first();
		}
		return arranged(rows, last, layout, size);
	}
	static Box arranged(QList<Row>& rows,
						const QList<bool>& last,
						const Layout& layout,
						double size)
	{
		QList<double> widths;
		for (const auto& row : std::as_const(rows))
			for (qsizetype i = 0; i < row.cells.size(); ++i)
			{
				if (i >= widths.size())
					widths.append(0);
				widths[i] = std::max(widths.at(i), row.cells.at(i).width);
			}
		// The left edge of each column, and the rules between them.
		QList<double> starts;
		QList<std::pair<double, bool>> uprights;
		double x = 0;
		const auto rulesAt = [&](qsizetype i)
		{
			const auto marks = layout.rules.value(i);
			for (qsizetype k = 0; k < marks.size(); ++k)
			{
				if (k)
					x += 200 * size;
				uprights.append({ x, marks.at(k) == ':' });
				x += rule * size;
			}
		};
		const auto columns =
		  std::max(widths.size(), layout.rules.size() - 1);
		for (qsizetype i = 0; i < columns; ++i)
		{
			if (i == 0)
			{
				rulesAt(0);
				x += layout.margin * size;
			}
			else if (layout.pairs)
				x += i % 2 ? 0 : layout.pairGap * size;
			else
			{
				x += layout.gap / 2 * size;
				rulesAt(i);
				x += layout.gap / 2 * size;
			}
			starts.append(x);
			x += widths.value(i);
		}
		x += layout.margin * size;
		if (!layout.rules.isEmpty())
			rulesAt(columns);
		double width = x;
		if (layout.multline && rows.size() > 1)
			width += 2 * em * size;

		Box box;
		QList<std::pair<double, bool>> levels;
		QList<double> baselines;
		double y = 0;
		const auto rulesHere = [&](const QList<bool>& rules)
		{
			for (qsizetype i = 0; i < rules.size(); ++i)
			{
				if (i)
					y += 250 * size;
				levels.append({ y, rules.at(i) });
			}
		};
		for (qsizetype r = 0; r < rows.size(); ++r)
		{
			const auto& row = rows.at(r);
			rulesHere(row.rules);
			double ascent = 840 * layout.stretch * size,
				   descent = 360 * layout.stretch * size;
			const auto fit = [&](const Box& cell)
			{
				ascent = std::max(ascent, cell.ascent + 60 * size);
				descent = std::max(descent, cell.descent + 60 * size);
			};
			for (const auto& cell : row.cells)
				fit(cell);
			if (row.tag)
				fit(*row.tag);
			y += ascent;
			baselines.append(y);
			// Room after \\[...] adds to the least depth of a row.
			if (row.more > 0)
				descent = std::max(descent, 360 * layout.stretch * size + row.more);
			else
				y += row.more;
			y += descent;
			if (r + 1 < rows.size())
				y += layout.leading * size;
		}
		rulesHere(last);
		const double shift = y / 2 + axis * size;
		for (const auto& [at, dashed] : std::as_const(uprights))
			box.add(ruler(at, -shift, rule * size, y, dashed, size));
		for (const auto& [at, dashed] : std::as_const(levels))
			box.add(turned(ruler(0, 0, rule * size, width, dashed, size),
						   QTransform(0, 1, 1, 0, 0, at - shift - rule / 2 * size)));
		double tagWidth = 0;
		for (qsizetype r = 0; r < rows.size(); ++r)
		{
			const auto& row = rows.at(r);
			const double base = baselines.at(r) - shift;
			for (qsizetype i = 0; i < row.cells.size(); ++i)
			{
				const auto& cell = row.cells.at(i);
				auto side =
				  layout.pairs
					? (i % 2 ? QChar('l') : QChar('r'))
					: layout.columns.at(std::min(i, layout.columns.size() - 1));
				double room = widths.at(i);
				if (layout.multline)
				{
					room = width;
					side = r == 0					  ? 'l'
						   : r + 1 == rows.size() ? 'r'
												  : 'c';
				}
				const double spare = room - cell.width;
				place(box,
					  cell,
					  starts.at(i) + (side == 'l'	? 0
									  : side == 'r' ? spare
													: spare / 2),
					  base);
			}
			if (row.tag)
			{
				place(box, *row.tag, width + 2 * em, base);
				tagWidth = std::max(tagWidth, row.tag->width);
			}
		}
		box.width = width + (tagWidth > 0 ? 2 * em + tagWidth : 0);
		box.ascent = std::max(box.ascent, shift);
		box.descent = std::max(box.descent, y - shift);
		box.kind = Class::Inner;
		return box;
	}
	// An upright rule. Its x is the left edge.
	static QPainterPath ruler(double x,
							  double y,
							  double thick,
							  double length,
							  bool dashed,
							  double size)
	{
		QPainterPath path;
		if (!dashed)
			addBar(path, x, y, thick, length);
		const double dash = std::max(110 * size, length / 2000);
		for (double at = 0; dashed && at < length; at += 2 * dash)
			addBar(path, x, y + at, thick, std::min(dash, length - at));
		return path;
	}
	void readColumns(Layout& layout)
	{
		const auto spec = rawArgument();
		layout.columns.clear();
		layout.rules = { QString{} };
		for (const auto& token : spec)
		{
			const auto& c = token.text;
			if (c == "l" || c == "c" || c == "r")
			{
				layout.columns += c;
				layout.rules.append(QString{});
			}
			else if (c == "|" || c == ":")
				layout.rules.last() += c;
			else if (c != " ")
				throw Failure{ "Unknown column " + c };
		}
		if (layout.columns.isEmpty())
			layout.columns = "c";
	}
	Box environment(const QString&, Style style)
	{
		const auto name = rawGroup();
		static const QHash<QString, QString> fences{
			{ "pmatrix", "()" }, { "bmatrix", "[]" }, { "Bmatrix", "{}" },
			{ "vmatrix", "∣∣" }, { "Vmatrix", "∥∥" }, { "cases", "{." },
			{ "dcases", "{." },	 { "rcases", ".}" },  { "drcases", ".}" }
		};
		static const QSet<QString> displays{
			"align",   "align*",	"aligned", "alignat",  "alignat*",
			"alignedat", "split",	"gather",  "gather*",  "gathered",
			"equation", "equation*", "multline", "multline*", "eqnarray",
			"eqnarray*"
		};
		const auto plain = name.endsWith('*') ? name.chopped(1) : name;
		const Nesting nesting(level, maxNesting);
		const bool outer = std::exchange(inText, false);
		Layout layout;
		layout.stretch = arrayStretch();
		layout.cell = std::max(style, Text);
		QString sides;
		std::optional<Box> body;
		if (plain.endsWith("matrix") &&
			(plain == "matrix" || fences.contains(plain)))
		{
			sides = fences.value(plain);
			if (const auto column = plain != name ? rawOptional() : std::nullopt)
			{
				layout.columns = joined(*column).trimmed();
				if (layout.columns.size() != 1 ||
					!QStringLiteral("lcr").contains(layout.columns))
					throw Failure{ "Unknown column " + layout.columns };
			}
		}
		else if (name == "smallmatrix")
		{
			layout.cell = std::max(style, Script);
			layout.stretch *= 0.5;
			layout.gap = 2 * em * 5 / 18;
		}
		else if (name.endsWith("cases") && fences.contains(name))
		{
			sides = fences.value(name);
			layout.columns = "l";
			layout.stretch *= 1.2;
			if (name.startsWith('d'))
				layout.cell = Display;
		}
		else if (name == "array" || name == "darray" || name == "subarray")
		{
			// The position of an array on its line is always the middle.
			(void)rawOptional();
			readColumns(layout);
			layout.margin = layout.gap / 2;
			if (name == "darray")
				layout.cell = Display;
			if (name == "subarray")
				body = stackedLines(style, layout.columns);
		}
		else if (displays.contains(name))
		{
			layout.cell = Display;
			layout.leading = 300;
			layout.tags = !plain.endsWith("ed") && plain != "split";
			if (plain.startsWith("align") || plain == "split")
			{
				layout.pairs = true;
				if (plain.contains("at"))
					(void)rawGroup();
				else
					layout.pairGap = em;
			}
			else if (plain == "eqnarray")
				layout.columns = "rcl", layout.gap = em * 5 / 9;
			else
			{
				layout.columnsAllowed = false;
				layout.multline = plain == "multline";
			}
		}
		else if (name == "CD")
			body = commutative(style);
		else
			throw Failure{ "Unknown environment " + name };
		if (!body)
		{
			// The stretch is for this table and not for those in its cells.
			body = table(style, layout);
		}
		if (!accept("\\end") || rawGroup() != name)
			throw Failure{ "Missing \\end{" + name + "}" };
		inText = outer;
		if (sides.isEmpty())
			return *body;
		const auto codes = sides.toUcs4();
		return fenced(*body, codes.at(0), codes.at(1), scaleOf(style));
	}
	// Commutative diagrams. Arrows are written as @>label>label>.
	Box commutative(Style style)
	{
		Layout layout;
		layout.gap = 500;
		layout.leading = 300;
		QList<Row> rows;
		const auto label = [this](QChar end)
		{
			Tokens content;
			for (int depth = 0;;)
			{
				if (stack.isEmpty())
					throw Failure{ "Missing " + QString(end) + " in an arrow" };
				const auto token = raw();
				if (!depth && token.text == end)
					return content;
				depth += token.text == "{" ? 1 : token.text == "}" ? -1 : 0;
				content.append(token);
			}
		};
		const double size = scaleOf(style);
		for (;;)
		{
			Row row;
			while (!atEnd(peek()))
			{
				if (++cells > maxCells)
					throw Failure{ "Too many cells" };
				if (peek() != "@")
				{
					// An object goes up to the next arrow.
					Tokens object;
					for (int depth = 0;;)
					{
						const auto& token = peek();
						if (!depth && (token == "@" || atEnd(token)))
							break;
						if (token.isEmpty())
							throw Failure{ "Missing }" };
						depth += token == "{" ? 1 : token == "}" ? -1 : 0;
						object.append(raw());
					}
					row.cells.append(typeset(object, Display));
					continue;
				}
				(void)raw();
				const auto kind = next();
				Box arrow;
				if (kind == ">" || kind == "<")
				{
					const auto above = label(kind.at(0)),
							   below = label(kind.at(0));
					push(Tokens{ { "{" } } + above + Tokens{ { "}" } });
					push(Tokens{ { "[" }, { "{" } } + below +
						 Tokens{ { "}" }, { "]" } });
					arrow = longArrow(kind == ">" ? "xrightarrow" : "xleftarrow",
									  style);
				}
				else if (kind == "=")
					arrow.add(arrowPath({ U'=' }, 1700)), arrow.width = 1812;
				else if (kind == "V" || kind == "A" || kind == "|")
				{
					Box left, right;
					if (kind != "|")
					{
						left = typeset(label(kind.at(0)), Script);
						right = typeset(label(kind.at(0)), Script);
					}
					arrow = sized(delimiter(kind == "V"	  ? U'↓'
											: kind == "A" ? U'↑'
														  : U'∥',
											1500),
								  Class::Ordinary,
								  size);
					const double width = arrow.width;
					Box both;
					// Equal room on both sides keeps the arrow centered.
					const double side = std::max(left.width, right.width);
					place(both, left, side - left.width, -axis + 200);
					place(both, arrow, side, 0);
					place(both, right, side + width, -axis + 200);
					both.width = 2 * side + width;
					arrow = both;
				}
				else if (kind != ".")
					throw Failure{ "Unknown arrow @" + kind };
				// Rows of vertical arrows have nothing between them.
				if (kind != ">" && kind != "<" && kind != "=" &&
					row.cells.size() % 2)
					row.cells.append(Box{});
				if ((kind == ">" || kind == "<" || kind == "=") &&
					row.cells.size() % 2 == 0)
					row.cells.append(Box{});
				row.cells.append(arrow);
			}
			if (row.cells.isEmpty())
				row.cells.append(Box{});
			const bool more = accept("\\\\") || accept("\\cr");
			rows.append(row);
			if (!more || peek() == "\\end")
				break;
		}
		return arranged(rows, {}, layout, size);
	}

	static const QHash<QString, Handler>& commands()
	{
		static const auto all = []
		{
			QHash<QString, Handler> table;
			const auto add = [&](Handler handler, const char* names)
			{
				for (const auto& name :
					 QString::fromUtf8(names).split(' ', Qt::SkipEmptyParts))
					table.insert(name, handler);
			};
			const auto addKeys = [&](Handler handler, const auto& names)
			{
				for (auto it = names.keyBegin(); it != names.keyEnd(); ++it)
					table.insert(*it, handler);
			};
			addKeys(&Parser::symbol, tex::symbols());
			addKeys(&Parser::fixedSpace, spaces());
			addKeys(&Parser::styled, alphabets());
			addKeys(&Parser::accent, accents());
			addKeys(&Parser::bigOperator, tex::bigOperators());
			for (const auto* names : { &stackedOperators(), &uprightOperators() })
				for (const auto& name : *names)
					table.insert(name, &Parser::namedOperator);
			add(&Parser::kern, "kern mkern hskip mskip hspace");
			add(&Parser::styled, "boldsymbol bm");
			add(&Parser::poorBold, "pmb");
			add(&Parser::text,
				"text textrm textnormal textup textmd textbf textit emph "
				"textsf texttt mbox hbox");
			add(&Parser::textMark, "' ` ^ \" ~ = . u v H r");
			add(&Parser::circled, "textcircled");
			add(&Parser::openMath, "(");
			add(&Parser::ownOperator, "operatorname");
			add(&Parser::classified,
				"mathord mathop mathbin mathrel mathopen mathclose mathpunct "
				"mathinner");
			add(&Parser::dots, "dots");
			add(&Parser::character16, "char");
			add(&Parser::fraction, "frac dfrac tfrac cfrac binom dbinom tbinom");
			add(&Parser::generalFraction, "genfrac");
			add(&Parser::leftRight, "left");
			add(&Parser::bigDelimiter,
				"big Big bigg Bigg bigl Bigl biggl Biggl bigr Bigr biggr "
				"Biggr bigm Bigm biggm Biggm");
			add(&Parser::divider, "set Set Braket");
			add(&Parser::root, "sqrt");
			add(&Parser::manyDots, "dddot ddddot");
			add(&Parser::wideAccent, "widehat widetilde widecheck utilde");
			add(&Parser::arrowMark,
				"overrightarrow overleftarrow overleftrightarrow "
				"Overrightarrow overrightharpoon overleftharpoon "
				"underrightarrow underleftarrow underleftrightarrow");
			add(&Parser::lined, "overline underline");
			add(&Parser::brace,
				"overbrace underbrace overbracket underbracket overgroup "
				"undergroup overlinesegment underlinesegment");
			add(&Parser::struck, "cancel bcancel xcancel");
			add(&Parser::struckText, "sout");
			add(&Parser::angle, "angl");
			add(&Parser::phase, "phase");
			add(&Parser::boxed, "boxed fbox");
			add(&Parser::colorBox, "colorbox fcolorbox");
			add(&Parser::colored, "textcolor");
			add(&Parser::labeled, "overset underset");
			add(&Parser::longArrow,
				"xrightarrow xleftarrow xleftrightarrow xRightarrow "
				"xLeftarrow xLeftrightarrow xhookrightarrow xhookleftarrow "
				"xtwoheadrightarrow xtwoheadleftarrow xrightharpoonup "
				"xrightharpoondown xleftharpoonup xleftharpoondown "
				"xrightleftharpoons xleftrightharpoons xtofrom xmapsto "
				"xlongequal xrightequilibrium xleftequilibrium");
			add(&Parser::prescript, "prescript");
			add(&Parser::negated, "not");
			add(&Parser::modulo, "bmod pmod mod pod");
			add(&Parser::phantom, "phantom hphantom vphantom");
			add(&Parser::smash, "smash");
			add(&Parser::overlap,
				"mathllap mathrlap mathclap llap rlap clap");
			add(&Parser::raised, "raisebox");
			add(&Parser::centered, "vcenter");
			add(&Parser::ruled, "rule");
			add(&Parser::mirrored, "reflectbox mathreflectbox");
			add(&Parser::choice, "mathchoice");
			add(&Parser::chemical, "ce pu");
			add(&Parser::address,
				"href url htmlId htmlClass htmlStyle htmlData");
			add(&Parser::substack, "substack");
			add(&Parser::environment, "begin");
			return table;
		}();
		return all;
	}

	Tokens stack;
	QHash<QString, Macro> macros;
	QList<std::pair<QString, Macro>> globals;
	bool nextIsGlobal = false;
	bool infixes = false;
	bool displayed = false;
	int level = 0, atoms = 0, drawn = 0, cells = 0, expansions = 0;
	qsizetype pushed = 0;
	Alphabet alphabet = Alphabet::Normal;
	bool heavy = false;
	bool inText = false;
	bool operatorText = false;
	// The font of text. A slanted main font is the italic one.
	Look words;
	// The size that \large and its relatives set.
	double sizing = 1;
	std::optional<Box> tag;
};
} // namespace

namespace math
{
std::shared_ptr<const Formula> typeset(const QString& tex, bool display)
{
	using Entry = std::shared_ptr<const Formula>;
	static QCache<QString, Entry> cache(4000);
	const auto key = (display ? "D" : "T") + tex;
	if (const auto known = cache.object(key))
		return *known;
	auto formula = std::make_shared<Formula>();
	int elements = 0;
	if (tex.trimmed().isEmpty() || tex.size() > maxLength)
		formula->error = "Enter a formula of at most 8,000 characters.";
	else
	{
		try
		{
			auto box = Parser(tex).formula(display ? Display : Text);
			// Slanted letters reach past their width.
			const auto bounds = box.bounds();
			formula->width = std::max(box.width, bounds.right());
			formula->ascent = std::max(box.ascent, -bounds.top());
			formula->descent = std::max(box.descent, bounds.bottom());
			formula->layers = std::move(box.layers);
			for (const auto& layer : std::as_const(formula->layers))
				elements += layer.path.elementCount();
		}
		catch (const Failure& failure)
		{
			formula->error = failure.reason;
		}
		if (formula->width > 1000 * em || formula->ascent > 200 * em ||
			formula->descent > 200 * em)
			*formula = { {}, 0, 0, 0, "This formula is too large." };
	}
	Entry result = std::move(formula);
	cache.insert(key, new Entry(result), 1 + elements / 2000);
	return result;
}
void draw(QPainter& painter,
		  const Formula& formula,
		  const QPointF& origin,
		  double scale,
		  const QColor& ink)
{
	painter.save();
	painter.translate(origin);
	painter.scale(scale, scale);
	for (const auto& layer : formula.layers)
		painter.fillPath(layer.path, layer.color.isValid() ? layer.color : ink);
	painter.restore();
}
QString svg(const Formula& formula, const QString& tex)
{
	QString paths;
	for (const auto& layer : formula.layers)
	{
		QString data;
		const auto point = [&](const QPainterPath::Element& element)
		{
			data += QString::number(qRound(element.x)) + ' ' +
					QString::number(qRound(element.y)) + ' ';
		};
		for (int i = 0; i < layer.path.elementCount(); ++i)
		{
			const auto element = layer.path.elementAt(i);
			if (element.type == QPainterPath::MoveToElement)
				data += 'M';
			else if (element.type == QPainterPath::LineToElement)
				data += 'L';
			else if (element.type == QPainterPath::CurveToElement)
				data += 'C';
			point(element);
		}
		auto fill = layer.color.isValid() ? layer.color.name()
										  : QStringLiteral("currentColor");
		if (layer.color.isValid() && layer.color.alpha() < 255)
			fill +=
			  "\" fill-opacity=\"" + QString::number(layer.color.alphaF(), 'f', 3);
		paths +=
		  "<path fill=\"" + fill + "\" d=\"" + data.trimmed() + "\"/>";
	}
	const auto size = [](double value)
	{ return QString::number(value / em, 'f', 3); };
	const int top = qCeil(formula.ascent), bottom = qCeil(formula.descent);
	return "<svg role=\"img\" aria-label=\"" +
		   tex.toHtmlEscaped().replace('\n', ' ') +
		   QStringLiteral("\" viewBox=\"0 %1 %2 %3\" width=\"%4em\" height=\"%5em\" "
						  "style=\"vertical-align:-%6em\">")
			 .arg(-top)
			 .arg(qCeil(formula.width))
			 .arg(top + bottom)
			 .arg(size(formula.width), size(top + bottom), size(bottom)) +
		   paths + "</svg>";
}
} // namespace math
