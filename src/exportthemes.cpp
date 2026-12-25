// Style sheets for exported documents.
#include "exporting.h"
#include <QDir>
#include <QFile>
#include <QStandardPaths>

namespace
{
struct BuiltIn
{
	QString id, name, css;
};
// For papers and reports: a book face, a centered title and ruled tables.
const QString scholar = QStringLiteral(R"(
body{font-family:'Palatino','Palatino Linotype','Book Antiqua','Georgia',serif;font-size:16px;line-height:1.5;color:#1c1c1c;background:#ffffff}
a{color:#23467a;text-decoration:none}
h1,h2,h3,h4,h5,h6{font-weight:bold;line-height:1.25;border-bottom:none}
h1{font-size:1.9em;font-weight:normal;text-align:center;margin:0.4em 0 1.1em 0}
h2{font-size:1.4em;margin:1.5em 0 0.5em 0}
h3{font-size:1.18em;margin:1.3em 0 0.4em 0}
h4{font-size:1em;font-style:italic}
h5,h6{font-size:1em;font-weight:normal;font-style:italic}
blockquote{border-left:none;color:#3a3a3a;font-size:0.95em;margin-left:32px;margin-right:32px;padding-left:0}
code,pre{font-size:0.85em;background:#f5f5f3}
pre{padding:9px 12px}
table{margin:1.2em auto;border-top:2px solid #1c1c1c;border-bottom:2px solid #1c1c1c}
th,td{border:none;background:none;padding:5px 14px}
th{border-bottom:1px solid #1c1c1c}
tr:nth-child(even){background:none}
hr{border:none;border-top:1px solid #9a9a9a;margin:2em 25%}
.footnotes{font-size:0.88em}
)");
// For documentation: a plain sans serif page with clear divisions.
const QString readme = QStringLiteral(R"(
body{font-family:'Helvetica Neue','Segoe UI','Noto Sans','Helvetica','Arial',sans-serif;font-size:16px;line-height:1.5;color:#20262d;background:#ffffff}
a{color:#0b5fc0;text-decoration:none}
h1,h2,h3,h4,h5,h6{font-weight:bold;line-height:1.25;margin:24px 0 14px 0}
h1{font-size:2em;border-bottom:1px solid #d5dbe1;padding-bottom:0.3em}
h2{font-size:1.5em;border-bottom:1px solid #d5dbe1;padding-bottom:0.3em}
h3{font-size:1.25em;border-bottom:none}
h4{font-size:1em}
h5{font-size:0.9em}
h6{font-size:0.85em;color:#5b6672}
blockquote{border-left:4px solid #cfd6dd;color:#5b6672;padding-left:16px}
code{font-size:0.86em;background:#eef1f4;border-radius:5px;padding:2px 5px}
pre{font-size:0.86em;background:#f4f6f8;border-radius:6px;padding:14px 16px}
pre code{font-size:1em;background:none;padding:0}
th,td{border:1px solid #cfd6dd;padding:6px 13px}
th{background:none}
tr:nth-child(even){background:#f4f6f8}
hr{border:none;border-top:3px solid #d5dbe1;margin:24px 0}
)");
// For stories and essays: indented paragraphs without gaps between them.
const QString book = QStringLiteral(R"(
body{font-family:'Baskerville','Iowan Old Style','Garamond','Georgia',serif;font-size:18px;line-height:1.5;color:#2a2622;background:#ffffff;max-width:680px}
a{color:#7a3b1e;text-decoration:none}
h1,h2,h3,h4,h5,h6{font-weight:normal;line-height:1.3;text-align:center;border-bottom:none}
h1{font-size:2em;margin:1.4em 0 1.6em 0}
h2{font-size:1.45em;margin:2em 0 1em 0}
h3{font-size:1.15em;font-style:italic;margin:1.6em 0 0.8em 0}
h4,h5,h6{font-size:1em;font-style:italic}
p{margin:0;text-indent:1.6em}
h1+p,h2+p,h3+p,h4+p,hr+p,blockquote p,li p,p[align],.toc p{text-indent:0}
ul,ol,table,pre{margin:1em 0}
blockquote{border-left:none;color:#4a433c;font-style:italic;margin:1em 32px;padding-left:0}
code,pre{font-size:0.8em;background:#f6f3ee}
th,td{border:none;border-bottom:1px solid #cfc6ba;background:none;padding:5px 12px}
tr:nth-child(even){background:none}
hr{border:none;border-top:1px solid #b8ab9b;margin:2em 40%}
)");
const QList<BuiltIn>& builtIn()
{
	static const QList<BuiltIn> all{ { "scholar", "Scholar", scholar },
									 { "readme", "Readme", readme },
									 { "book", "Book", book } };
	return all;
}
const QString filePrefix = "file:";

std::optional<QString> readStyle(const QString& path)
{
	constexpr qint64 limit = 256 * 1024;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > limit)
		return std::nullopt;
	return QString::fromUtf8(file.readAll());
}
} // namespace

QString exportThemeFolder()
{
	return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
		   "/themes/export";
}
QList<ExportTheme> exportThemes(const QString& folder)
{
	QList<ExportTheme> result;
	for (const auto& theme : builtIn())
		result.append({ theme.id, theme.name });
	// A comment at the top can name the theme.
	static const QRegularExpression title(
	  R"(^\s*/\*+[ \t]*([\w][\w .\-]{0,60}?)[ \t]*\*+/)",
	  QRegularExpression::UseUnicodePropertiesOption);
	for (const auto& file : QDir(folder).entryInfoList(
		   { "*.css" }, QDir::Files | QDir::Readable, QDir::Name))
	{
		const auto css = readStyle(file.filePath());
		if (!css)
			continue;
		const auto match = title.match(*css);
		result.append(
		  { filePrefix + file.fileName(),
			match.hasMatch() ? match.captured(1) : file.completeBaseName() });
	}
	return result;
}
std::optional<QString> exportThemeCss(const QString& id, const QString& folder)
{
	if (id.isEmpty())
		return QString{};
	for (const auto& theme : builtIn())
		if (theme.id == id)
			return theme.css;
	const auto name = id.sliced(qMin(id.size(), filePrefix.size()));
	if (!id.startsWith(filePrefix) || name.isEmpty() ||
		QFileInfo(name).fileName() != name)
		return std::nullopt;
	return readStyle(QDir(folder).filePath(name));
}
