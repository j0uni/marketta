#pragma once
#include "model.h"
#include <QStringList>

class Editor;

// How PDF files, prints and styled HTML files look.
struct ExportOptions
{
	QString paper;					  // Empty, a name from papers(), or custom.
	double width = 210, height = 297; // Millimeters, for custom paper.
	bool landscape = false;
	double left = 12.7, top = 15.9, right = 12.7, bottom = 15.9;
	// Empty and 0 leave the choice to the theme.
	QString fontFamily;
	int fontSize = 0;
	double lineHeight = 0;
	bool headingNumbers = false;
	bool frontMatter = false;
	bool contents = false;
	QString contentsTitle = "Contents";
	int contentsDepth = 3;
	// 0, 1 or 3 cells. A single cell uses the text in the middle.
	int headerCells = 0;
	QStringList header{ {}, "{title}", {} };
	int footerCells = 0;
	QStringList footer{ {}, "{page} / {pages}", {} };
	QString theme; // Empty, or an entry from exportThemes().

	template<typename Self, typename F>
	static void visit(Self& o, F&& f)
	{
		f("paper", o.paper);
		f("width", o.width);
		f("height", o.height);
		f("landscape", o.landscape);
		f("left", o.left);
		f("top", o.top);
		f("right", o.right);
		f("bottom", o.bottom);
		f("fontFamily", o.fontFamily);
		f("fontSize", o.fontSize);
		f("lineHeight", o.lineHeight);
		f("headingNumbers", o.headingNumbers);
		f("frontMatter", o.frontMatter);
		f("contents", o.contents);
		f("contentsTitle", o.contentsTitle);
		f("contentsDepth", o.contentsDepth);
		f("headerCells", o.headerCells);
		f("header", o.header);
		f("footerCells", o.footerCells);
		f("footer", o.footer);
		f("theme", o.theme);
	}
	bool operator==(const ExportOptions&) const = default;

	static ExportOptions load();
	void save() const;
	// Brings values from a settings file into their allowed ranges.
	void repair();
	struct Paper
	{
		QString id;
		const char* name;
		QPageSize::PageSizeId size;
	};
	static const QList<Paper>& papers();
	[[nodiscard]] PdfSettings page() const;
	// Heights kept free inside the margins, in pixels at 96 dpi.
	[[nodiscard]] double headerSpace() const;
	[[nodiscard]] double footerSpace() const;
	// What makes an export impossible, or an empty string.
	[[nodiscard]] QString problem() const;
};
// The options shared by all windows.
ExportOptions& exportOptions();

struct ExportTheme
{
	QString id, name;
};
QString exportThemeFolder();
// The built-in themes, followed by the CSS files in the folder.
QList<ExportTheme> exportThemes(const QString& folder = exportThemeFolder());
std::optional<QString> exportThemeCss(
  const QString& id,
  const QString& folder = exportThemeFolder());

// The options for one note, with what they refer to.
struct ExportJob
{
	ExportOptions options;
	QString title;
	QString css;
	// The custom style sheet of the user goes after the theme.
	[[nodiscard]] md::HtmlOptions markup(const QString& custom) const;
};
// Replaces {page}, {pages}, {title} and {date}.
QString filledCell(const QString& cell,
				   int page,
				   int pages,
				   const QString& title);
// QTextDocument reads only a part of CSS. This turns a style sheet for a
// browser into one that gives the same sizes, spacing and fonts.
QString printCss(const QString& css);
// Applies what QTextDocument cannot take from a style sheet.
void finishPrint(QTextDocument& doc);
[[nodiscard]] bool printNote(const Editor& page,
							 QPagedPaintDevice& device,
							 const ExportJob& job);
