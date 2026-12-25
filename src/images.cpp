// Stores images that are pasted or dropped into a note beside the note.
#include "art.h"
#include "editor.h"
#include "imageline.h"
#include "mediatools.h"
#include "network.h"
#include <QBuffer>
#include <QDir>
#include <QImageReader>
#include <QMimeData>
#include <QUrl>

namespace
{
constexpr qint64 maxImageBytes = 32 * 1024 * 1024;
constexpr qint64 maxImagePixels = 48 * 1000 * 1000;

QString encodedToken(const QString& relative)
{
	return QString::fromLatin1(QUrl::toPercentEncoding(relative, "/:"));
}
QString numbered(const QString& name, int attempt)
{
	if (!attempt)
		return name;
	const QFileInfo info(name);
	return info.completeBaseName() + "-" + QString::number(attempt) + "." +
		   info.suffix();
}
// Writes only where nothing exists yet. An identical file is used again.
std::optional<QString> writeNew(const QDir& folder,
								const QString& name,
								const QByteArray& bytes)
{
	for (int attempt = 0; attempt < 1000; ++attempt)
	{
		const auto candidate = numbered(name, attempt);
		const auto path = folder.filePath(candidate);
		QFile file(path);
		if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
		{
			if (file.write(bytes) == bytes.size() && file.flush())
				return candidate;
			file.close();
			file.remove();
			return std::nullopt;
		}
		if (!QFileInfo::exists(path))
			return std::nullopt;
		if (file.size() == bytes.size() && file.open(QIODevice::ReadOnly) &&
			file.readAll() == bytes)
			return candidate;
	}
	return std::nullopt;
}
// The folder must stay inside the folder of the note. The editor does not load
// relative images from anywhere else.
std::optional<QDir> imageDirectory(const QString& note, const QString& relative)
{
	const auto base = QFileInfo(note).absoluteDir();
	if (!base.mkpath(relative))
		return std::nullopt;
	const QDir folder(base.filePath(relative));
	const auto real = folder.canonicalPath() + "/";
	if (!real.startsWith(base.canonicalPath() + "/"))
		return std::nullopt;
	return folder;
}
} // namespace

std::optional<QString> md::imageFolder(const QString& pattern,
									   const QString& note)
{
	auto folder = pattern.trimmed();
	folder.replace("${filename}",
				   note.isEmpty() ? QStringLiteral("untitled")
								  : QFileInfo(note).completeBaseName());
	if (folder.contains('\\') || folder.contains(':') ||
		QDir::isAbsolutePath(folder) || folder.startsWith('~'))
		return std::nullopt;
	folder = QDir::cleanPath(folder.isEmpty() ? "." : folder);
	if (folder == ".." || folder.startsWith("../"))
		return std::nullopt;
	return folder;
}

std::optional<QString> Editor::storeImage(const QByteArray& bytes,
										  const QString& name)
{
	const auto folder = md::imageFolder(images.folder, path);
	if (!folder)
	{
		emit problem(
		  tr("Choose an image folder inside the folder of the note."));
		return std::nullopt;
	}
	const auto within = [&](const QString& file)
	{ return *folder == "." ? file : *folder + "/" + file; };
	if (path.isEmpty())
	{
		// There is no folder yet. The first save writes the file.
		int attempt = 0;
		auto token = within(name);
		while (pending.contains(token) && pending.value(token) != bytes)
			token = within(numbered(name, ++attempt));
		pending.insert(token, bytes);
		pictures.remove(encodedToken(token));
		return token;
	}
	const auto directory = imageDirectory(path, *folder);
	const auto stored =
	  directory ? writeNew(*directory, name, bytes) : std::nullopt;
	if (!stored)
	{
		emit problem(tr("The image could not be saved beside the note."));
		return std::nullopt;
	}
	pictures.remove(encodedToken(within(*stored)));
	return within(*stored);
}
void Editor::placeImage(const QString& relative, const QString& label)
{
	const auto link = "![" + label + "](" + encodedToken(relative) + ")";
	// A line of its own would end the table.
	if (gridRow(textCursor().block()))
		insertPlainText(link);
	else
		insertBlock(link + "\n");
}
bool Editor::pasteImage(const QMimeData& content)
{
	QByteArray bytes = content.data("image/png");
	QBuffer source(&bytes);
	QImageReader reader(&source, "PNG");
	const auto size = reader.size();
	if (bytes.isEmpty() || !size.isValid())
	{
		const auto image = qvariant_cast<QImage>(content.imageData());
		if (image.isNull())
			return false;
		if (qint64(image.width()) * image.height() <= maxImagePixels)
		{
			QByteArray encoded;
			QBuffer target(&encoded);
			if (!target.open(QIODevice::WriteOnly) ||
				!image.save(&target, "PNG"))
				return false;
			bytes = encoded;
		}
		else
			bytes.clear();
	}
	else if (qint64(size.width()) * size.height() > maxImagePixels)
		bytes.clear();
	if (bytes.isEmpty() || bytes.size() > maxImageBytes)
	{
		emit problem(tr("Paste an image of at most 48 megapixels and 32 MiB."));
		return true;
	}
	const auto name = "image-" +
					  QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") +
					  ".png";
	if (media->uploadPasted(bytes, name))
		return true;
	if (const auto stored = storeImage(bytes, name))
		placeImage(*stored, "Image");
	return true;
}
void Editor::dropImage(const QString& filename)
{
	if (media->uploadDropped(filename))
		return;
	if (!images.copy)
	{
		insertImage(filename);
		return;
	}
	QFile file(filename);
	if (file.size() > maxImageBytes || !file.open(QIODevice::ReadOnly))
	{
		emit problem(tr("Choose an image of at most 32 MiB."));
		return;
	}
	const QFileInfo info(filename);
	if (const auto stored = storeImage(file.readAll(), info.fileName()))
		placeImage(*stored, info.completeBaseName());
}
bool Editor::storePending(const QString& note)
{
	for (const auto& token : pending.keys())
	{
		// Undo can bring back an image that is not in the text now.
		const auto link = "](" + encodedToken(token) + ")";
		if (!source().contains(link))
			continue;
		const QFileInfo info(token);
		const auto directory = imageDirectory(note, info.path());
		const auto stored =
		  directory
			? writeNew(*directory, info.fileName(), pending.value(token))
			: std::nullopt;
		if (!stored)
		{
			emit problem(tr("An image could not be saved beside the note."));
			return false;
		}
		if (*stored != info.fileName())
		{
			const auto actual =
			  info.path() == "." ? *stored : info.path() + "/" + *stored;
			replaceSource(
			  source().replace(link, "](" + encodedToken(actual) + ")"));
		}
		pending.remove(token);
		pictures.clear();
		cacheSize = 0;
	}
	return true;
}
QString Editor::embedded(const QString& token) const
{
	auto bytes = pending.value(QUrl::fromPercentEncoding(token.toUtf8()));
	if (bytes.isEmpty())
		bytes = RemoteImages::instance().data(token);
	if (bytes.isEmpty())
		return token;
	QBuffer source;
	source.setData(bytes);
	if (!source.open(QIODevice::ReadOnly))
		return token;
	const auto format = QImageReader::imageFormat(&source);
	if (format != "png" && format != "jpeg" && format != "gif" &&
		format != "webp")
		return token;
	return "data:image/" + QString::fromLatin1(format) + ";base64," +
		   QString::fromLatin1(bytes.toBase64());
}

std::optional<md::ImageLine> Editor::image(const QString& line) const
{
	auto found = md::parseImage(line, references);
	if (found && found->html && !preferences().renderHtml)
		return std::nullopt;
	return found;
}
QString Editor::imageAddress(const QString& line) const
{
	const auto found = image(line);
	return found ? found->address : QString{};
}
QRectF Editor::pictureBox(const QString& line, const QImage& picture) const
{
	const auto found = image(line);
	if (!found || picture.isNull())
		return {};
	const qreal space = qMax(1, viewport()->width());
	// Text grows with the zoom, and so do pictures with a size of their own.
	auto size = md::askedSize(*found, picture.size() * zoom, space);
	if (size && !found->width.contains('%'))
		size = *md::askedSize(*found, picture.size(), space / zoom) * zoom;
	if (!size)
	{
		const auto height = pictureHeight(picture);
		size = QSizeF(
		  qMin(space, qreal(qRound(double(picture.width()) * height /
								   picture.height()))),
		  height);
	}
	// One line of text cannot be higher than this.
	constexpr qreal tallest = 4000;
	if (size->height() > tallest)
		*size *= tallest / size->height();
	const auto free = space - size->width();
	const auto x = found->align == "left"	 ? 0
				   : found->align == "right" ? free
											 : free / 2;
	return { QPointF(x, 0), *size };
}
