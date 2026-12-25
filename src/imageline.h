#pragma once
#include <QHash>
#include <QSizeF>
#include <QString>
#include <optional>

namespace md
{
// An image that takes a whole line, as Markdown or as an <img> tag.
struct ImageLine
{
	QString address, alt, title;
	// Lower case, or empty when the tag does not set it.
	QString align;
	// As written: 300, 300px or 50%.
	QString width, height;
	bool html = false;
	// The image within the line, without the space around it.
	qsizetype start = 0, length = 0;
};
std::optional<ImageLine> parseImage(const QString& line,
									const QHash<QString, QString>& references);
// Size in unzoomed pixels that the attributes ask for. Nothing when they do not
// set a usable size.
std::optional<QSizeF> askedSize(const ImageLine& image,
								QSizeF natural,
								qreal available);
// Sets an attribute of an <img> tag, or removes it when the value is empty.
// Everything else in the tag stays as typed.
QString withAttribute(const QString& tag,
					  const QString& name,
					  const QString& value);
QString markdownImage(const ImageLine& image);
QString htmlImage(const ImageLine& image);
// Encodes only what would end the address early.
QString imageDestination(const QString& address);
// Replaces the image in a line by one with these changes. Markdown turns into
// an <img> tag only for attributes that Markdown cannot express.
QString resized(const QString& line, const ImageLine& image, int width);
QString aligned(const QString& line,
				const ImageLine& image,
				const QString& align);
QString described(const QString& line,
				  const ImageLine& image,
				  const ImageLine& next);
} // namespace md
