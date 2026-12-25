#include "fileactions.h"
#include <QDir>
#include <algorithm>

namespace
{
bool usable(const QString& name)
{
	return !name.trimmed().isEmpty() && name != "." && name != ".." &&
		   name.toUtf8().size() <= 255 && !name.contains('/') &&
		   !name.contains('\\') &&
		   std::none_of(name.cbegin(),
						name.cend(),
						[](QChar c) { return c.unicode() < 32; });
}
Failure badName()
{
	return { tr("Choose a name without slashes.") };
}
Failure taken(const QString& name)
{
	return { tr("“%1” already exists there.").arg(name) };
}
bool sameEntry(const QString& one, const QString& two)
{
	// Tells a new spelling in capitals from another file where the disk
	// ignores case.
	return QFileInfo::exists(one) && QFileInfo::exists(two) &&
		   QFileInfo(one).canonicalFilePath().compare(
			 QFileInfo(two).canonicalFilePath(), Qt::CaseInsensitive) == 0;
}
fileactions::Outcome relocate(const QString& from, const QString& to)
{
	const QFileInfo target(to);
	if ((target.exists() || target.isSymLink()) && !sameEntry(from, to))
		return taken(target.fileName());
	const QFileInfo source(from);
	if (source.isDir() && !source.isSymLink())
	{
		if (!QDir().rename(from, to))
			return Failure{ tr("The folder could not be moved.") };
		return to;
	}
	QFile file(from);
	if (!file.rename(to))
		return Failure{ file.errorString() };
	return to;
}
// Fills a new place. Links stay links, so a loop of them ends.
std::optional<QString> duplicate(const QString& from, const QString& to)
{
	const QFileInfo source(from);
	if (source.isSymLink())
		return QFile::link(source.readSymLink(), to)
				 ? std::nullopt
				 : std::optional(tr("A link could not be copied."));
	if (!source.isDir())
	{
		// Does not replace a file.
		QFile file(from);
		return file.copy(to) ? std::nullopt
							 : std::optional(file.errorString());
	}
	if (!QDir().mkdir(to))
		return tr("The folder could not be created.");
	const auto entries = QDir(from).entryList(
	  QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
	for (const auto& name : entries)
		if (auto problem =
			  duplicate(QDir(from).filePath(name), QDir(to).filePath(name)))
			return problem;
	return std::nullopt;
}
} // namespace

namespace fileactions
{
Outcome createNote(const QString& directory, const QString& name)
{
	if (!usable(name))
		return badName();
	static const QStringList known{ "md", "markdown", "mdown", "mdx", "txt" };
	const auto full =
	  known.contains(QFileInfo(name).suffix().toLower()) ? name : name + ".md";
	const auto path = QDir(directory).filePath(full);
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
		return QFileInfo::exists(path) ? taken(full)
									   : Failure{ file.errorString() };
	return path;
}
Outcome createFolder(const QString& directory, const QString& name)
{
	if (!usable(name))
		return badName();
	const auto path = QDir(directory).filePath(name);
	if (QFileInfo::exists(path))
		return taken(name);
	if (!QDir().mkdir(path))
		return Failure{ tr("The folder could not be created.") };
	return path;
}
Outcome rename(const QString& path, const QString& name)
{
	if (!usable(name))
		return badName();
	return relocate(path, QFileInfo(path).absoluteDir().filePath(name));
}
Outcome move(const QString& path, const QString& directory)
{
	const auto inside = QDir(directory).absolutePath();
	if (!QFileInfo(inside).isDir())
		return Failure{ tr("Choose a folder.") };
	if (inside == path || inside.startsWith(path + "/"))
		return Failure{ tr("A folder cannot be moved into itself.") };
	const auto target = QDir(inside).filePath(QFileInfo(path).fileName());
	if (target == path)
		return path;
	return relocate(path, target);
}
Outcome copy(const QString& path, const QString& directory)
{
	const QFileInfo source(path);
	if (!source.exists() && !source.isSymLink())
		return Failure{
			tr("“%1” does not exist anymore.").arg(source.fileName())
		};
	const auto inside = QDir(directory).absolutePath();
	if (!QFileInfo(inside).isDir())
		return Failure{ tr("Choose a folder.") };
	const auto real = source.canonicalFilePath();
	const auto place = QFileInfo(inside).canonicalFilePath();
	if (source.isDir() && !source.isSymLink() &&
		(place == real || place.startsWith(real + "/")))
		return Failure{ tr("A folder cannot be copied into itself.") };
	// A folder and a name such as .profile have no suffix.
	const bool whole = source.isDir() || source.completeBaseName().isEmpty() ||
					   source.suffix().isEmpty();
	const auto base = whole ? source.fileName() : source.completeBaseName();
	const auto suffix = whole ? QString{} : "." + source.suffix();
	auto target = QDir(inside).filePath(source.fileName());
	const auto used = [](const QString& name)
	{ return QFileInfo::exists(name) || QFileInfo(name).isSymLink(); };
	for (int i = 1; used(target); ++i)
	{
		if (i > 1000)
			return taken(source.fileName());
		target = QDir(inside).filePath(
		  //: Name of a copied file. %1 is the name of the original
		  (i == 1 ? tr("%1 copy").arg(base)
				  : tr("%1 copy %2").arg(base, QString::number(i))) +
		  suffix);
	}
	if (const auto problem = duplicate(path, target))
		return Failure{ *problem };
	return target;
}
Outcome trash(const QString& path)
{
	QString place;
	if (!QFile::moveToTrash(path, &place))
		return Failure{ tr("This could not be moved to the Trash.") };
	return place;
}
std::optional<QString> relocated(const QString& path,
								 const QString& from,
								 const QString& to)
{
	if (path == from)
		return to;
	if (path.startsWith(from + "/"))
		return to + path.sliced(from.size());
	return std::nullopt;
}
} // namespace fileactions
