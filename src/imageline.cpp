// Reads and edits a line that holds only an image.
#include "imageline.h"
#include "model.h"
#include <QUrl>

namespace
{
using namespace Qt::StringLiterals;

const QRegularExpression& tagLine()
{
	static const QRegularExpression tag(
	  R"re(^ {0,3}(<img((?:\s++[A-Za-z_:][\w:.-]*+(?:\s*+=\s*+(?:"[^"]*+"|'[^']*+'|[^\s"'=<>`]++))?+)*+)\s*+/?>)\s*$)re",
	  QRegularExpression::CaseInsensitiveOption);
	return tag;
}
const QRegularExpression& attributes()
{
	static const QRegularExpression pair(
	  R"re(\s++([A-Za-z_:][\w:.-]*+)(?:\s*+=\s*+(?:"([^"]*+)"|'([^']*+)'|([^\s"'=<>`]++)))?+)re");
	return pair;
}
// The entities that the functions below write, and numeric ones.
QString decoded(const QString& text)
{
	static const QRegularExpression entity(
	  "&(?:#([0-9]{1,7})|#[xX]([0-9a-fA-F]{1,6})|(amp|lt|gt|quot|apos));");
	QString result;
	qsizetype start = 0;
	auto it = entity.globalMatch(text);
	while (it.hasNext())
	{
		const auto match = it.next();
		result += QStringView(text).sliced(start, match.capturedStart() - start);
		start = match.capturedEnd();
		const auto name = match.capturedView(3);
		if (!name.isEmpty())
		{
			result += name == u"amp"	? '&'
					  : name == u"lt"	? '<'
					  : name == u"gt"	? '>'
					  : name == u"quot" ? '"'
										: '\'';
			continue;
		}
		const bool hex = match.capturedLength(2) > 0;
		const char32_t code =
		  match.capturedView(hex ? 2 : 1).toUInt(nullptr, hex ? 16 : 10);
		if (code >= 0x20 && code <= 0x10ffff && (code < 0xd800 || code > 0xdfff))
			result += QString::fromUcs4(&code, 1);
		else
			result += match.capturedView();
	}
	return result + QStringView(text).sliced(start);
}
QString oneLine(QString text)
{
	for (auto& c : text)
		if (c.unicode() < 0x20 || c == QChar::LineSeparator ||
			c == QChar::ParagraphSeparator)
			c = ' ';
	return text.trimmed();
}
std::optional<double> length(const QString& value, qreal available)
{
	static const QRegularExpression number(
	  R"(^\s*(\d{1,6}(?:\.\d*)?)\s*(px|%)?\s*$)",
	  QRegularExpression::CaseInsensitiveOption);
	const auto match = number.match(value);
	const auto amount = match.captured(1).toDouble();
	if (!match.hasMatch() || amount <= 0)
		return std::nullopt;
	if (match.capturedView(2) == u"%")
		return available > 0 ? std::optional(amount * available / 100)
							 : std::nullopt;
	return amount;
}
QString placed(const QString& line,
			   const md::ImageLine& image,
			   const QString& text)
{
	return line.first(image.start) + text +
		   line.sliced(image.start + image.length);
}
QString asTag(const QString& line, const md::ImageLine& image)
{
	return image.html ? line.sliced(image.start, image.length)
					  : md::htmlImage(image);
}
} // namespace

namespace md
{
std::optional<ImageLine> parseImage(const QString& line,
									const QHash<QString, QString>& references)
{
	ImageLine image;
	if (const auto tag = tagLine().match(line); tag.hasMatch())
	{
		image.html = true;
		image.start = tag.capturedStart(1);
		image.length = tag.capturedLength(1);
		// Browsers use the first of repeated attributes.
		QStringList seen;
		auto it = attributes().globalMatch(tag.captured(2));
		while (it.hasNext())
		{
			const auto pair = it.next();
			const auto name = pair.captured(1).toLower();
			if (seen.contains(name))
				continue;
			seen.append(name);
			const auto value =
			  decoded(pair.captured(2) + pair.captured(3) + pair.captured(4));
			if (name == "src"_L1)
				image.address = value.trimmed();
			else if (name == "alt"_L1)
				image.alt = value;
			else if (name == "title"_L1)
				image.title = value;
			else if (name == "width"_L1)
				image.width = value.trimmed();
			else if (name == "height"_L1)
				image.height = value.trimmed();
			else if (name == "align"_L1)
				image.align = value.trimmed().toLower();
		}
		return image.address.isEmpty() ? std::nullopt : std::optional(image);
	}
	const auto match = imageLine.match(line);
	if (!match.hasMatch())
		return std::nullopt;
	const auto whole = match.captured(1);
	image.start = match.capturedStart(1);
	image.length = whole.size();
	if (const auto direct = links.match(whole); direct.hasMatch())
	{
		static const QRegularExpression title(
		  R"re(\s(?:"((?:[^"\\]|\\.)*+)"|'((?:[^'\\]|\\.)*+)')\s*$)re");
		const auto destination = direct.captured(3);
		image.address = address(destination);
		image.alt = decoded(direct.captured(2));
		// An embedded picture can be a megabyte long and has no backslashes.
		const auto quote = destination.lastIndexOf(' ');
		if (quote >= 0)
			if (const auto text = title.match(destination); text.hasMatch())
			{
				image.address =
				  address(QStringView(destination).first(text.capturedStart()));
				image.title = decoded(text.captured(1) + text.captured(2));
				image.title.replace("\\\""_L1, "\""_L1);
			}
		return image.address.isEmpty() ? std::nullopt : std::optional(image);
	}
	const auto middle = whole.indexOf("]["_L1);
	image.alt = whole.sliced(2, (middle < 0 ? whole.size() - 1 : middle) - 2);
	const auto label =
	  middle < 0 ? QString{} : whole.sliced(middle + 2).chopped(1);
	image.address =
	  references.value(referenceLabel(label.isEmpty() ? image.alt : label));
	return image.address.isEmpty() ? std::nullopt : std::optional(image);
}
std::optional<QSizeF> askedSize(const ImageLine& image,
								QSizeF natural,
								qreal available)
{
	if (natural.isEmpty())
		return std::nullopt;
	const auto width = length(image.width, available);
	// A percentage of the height of a page that has no fixed height is nothing.
	const auto height = length(image.height, 0);
	if (!width && !height)
		return std::nullopt;
	QSizeF size;
	size.setWidth(
	  width.value_or(height.value_or(0) * natural.width() / natural.height()));
	size.setHeight(
	  height.value_or(size.width() * natural.height() / natural.width()));
	if (available > 0 && size.width() > available)
		size *= available / size.width();
	return size;
}
QString withAttribute(const QString& tag,
					  const QString& name,
					  const QString& value)
{
	constexpr qsizetype open = 4; // <img
	const auto text = value.isEmpty()
						? QString{}
						: ' ' + name + "=\""_L1 + value.toHtmlEscaped() + '"';
	auto it = attributes().globalMatch(
	  tag,
	  open,
	  QRegularExpression::NormalMatch,
	  QRegularExpression::AnchorAtOffsetMatchOption);
	auto end = open;
	while (it.hasNext())
	{
		const auto pair = it.next();
		if (pair.capturedStart() != end)
			break;
		end = pair.capturedEnd();
		if (pair.capturedView(1).compare(name, Qt::CaseInsensitive) == 0)
			return tag.first(pair.capturedStart()) + text + tag.sliced(end);
	}
	return tag.first(end) + text + tag.sliced(end);
}
QString imageDestination(const QString& address)
{
	QString result;
	for (const auto c : address.trimmed())
		if (c.isSpace() || c.unicode() < 0x20 || c == '(' || c == ')' ||
			c == '<' || c == '>' || c == '"')
			result += QString::fromLatin1(QUrl::toPercentEncoding(QString(c), {}, "()"));
		else
			result += c;
	return result;
}
QString markdownImage(const ImageLine& image)
{
	auto alt = oneLine(image.alt);
	alt.replace('[', "&#91;"_L1).replace(']', "&#93;"_L1);
	auto title = oneLine(image.title);
	title.replace('"', "&quot;"_L1);
	// The editor looks for the parenthesis that ends the address.
	title.replace('(', "&#40;"_L1).replace(')', "&#41;"_L1);
	return "!["_L1 + alt + "]("_L1 + imageDestination(image.address) +
		   (title.isEmpty() ? QString{} : " \""_L1 + title + '"') + ')';
}
QString htmlImage(const ImageLine& image)
{
	QString tag = u"<img>"_s;
	const std::pair<QString, QString> values[]{
		{ "src", imageDestination(image.address) },
		{ "alt", oneLine(image.alt) },
		{ "title", oneLine(image.title) },
		{ "width", image.width },
		{ "height", image.height },
		{ "align", image.align }
	};
	for (const auto& [name, value] : values)
		tag = withAttribute(tag, name, value);
	return tag;
}
QString resized(const QString& line, const ImageLine& image, int width)
{
	auto tag = withAttribute(
	  asTag(line, image), "width", QString::number(qMax(1, width)));
	// Two fixed sides would distort the picture after one of them changes.
	return placed(line, image, withAttribute(tag, "height", {}));
}
QString aligned(const QString& line,
				const ImageLine& image,
				const QString& align)
{
	if (align == image.align)
		return line;
	return placed(
	  line, image, withAttribute(asTag(line, image), "align", align));
}
QString described(const QString& line,
				  const ImageLine& image,
				  const ImageLine& next)
{
	if (next.address == image.address && next.alt == image.alt &&
		next.title == image.title)
		return line;
	if (!image.html)
		return placed(line, image, markdownImage(next));
	auto tag = line.sliced(image.start, image.length);
	if (next.address != image.address)
		tag = withAttribute(tag, "src", imageDestination(next.address));
	if (next.alt != image.alt)
		tag = withAttribute(tag, "alt", oneLine(next.alt));
	if (next.title != image.title)
		tag = withAttribute(tag, "title", oneLine(next.title));
	return placed(line, image, tag);
}
} // namespace md
