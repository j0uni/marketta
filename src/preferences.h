#pragma once
#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

// Settings the user can change in the preferences window. Every field is listed
// once in visit(), which loads, saves and compares them.
struct Preferences
{
	// General
	bool autoSave = true;
	int autoSaveSeconds = 300;	 // Time after a change until the note is saved.
	QString startUp = "restore"; // restore, blank, folder, lastFolder
	QString startFolder;
	QString openMode = "edit"; // edit, read
	bool filesInNewWindow = false;
	bool foldersInNewWindow = false;
	bool previewTabs = true;
	bool showTabBar = true;
	bool openedFilesInSidebar = true;
	bool revealInSidebar = true;
	QString sortBy = "title"; // title, created, modified
	bool sortDescending = false;
	QStringList treeExclusions;
	QString outlineSide = "left"; // left, right
	bool wrapOutline = false;
	int wordsPerMinute = 382;
	QString language; // Empty follows the system.
	// Editor
	QString fontFamily; // Empty uses the font of the theme.
	int fontSize = 16;
	double lineHeight = 1.36;
	QString lineWidth; // Empty, or a number with ch, px or %.
	QString codeFontFamily;
	int codeFontSize = 14;
	// Not offered: QTextEdit can scroll only the whole page sideways.
	bool wrapCode = true;
	bool codeLineNumbers = false;
	bool sourceLineNumbers = false;
	bool trimCodeBlocks = false;
	bool pairBrackets = true;
	bool pairMarkdown = true;
	bool pairQuotes = true;
	bool quickInsert = true;
	bool formatPopup = true;
	bool rightToLeft = false;
	bool hideScrollBar = false;
	int tabWidth = 2;
	QString defaultEncoding = "utf8";
	bool guessEncoding = true;
	QString defaultLineEnding = "lf"; // lf, crlf
	int trailingNewline = 2;		  // 0 trims all, 1 keeps one, 2 as typed
	bool autoCheckTasks = false;
	// Markdown
	QString bulletMarker = "-";		// - * +
	QString orderedDelimiter = "."; // . )
	QString headingStyle = "atx";	// atx, setext
	QString frontMatterType = "-";	// - + ; {
	bool looseLists = false;
	bool superSubScript = true;
	bool footnotes = true;
	bool highlight = true;
	bool alerts = true;
	bool mathDollars = true;
	bool mathGfm = true;
	bool mathSingleBackslash = false;
	bool mathDoubleBackslash = false;
	bool fancyLists = false;
	bool inlineDiff = false;
	bool multilineQuotes = false;
	bool cjkEmphasis = true;
	bool renderHtml = true;
	bool softBreakAsSpace = false;
	QString mermaidLight = "default";
	QString mermaidDark = "dark";
	// Diagram sources leave the computer only when an address is set here.
	QString plantumlServer;
	// Theme
	bool followSystemTheme = false;
	QString lightTheme = "Paper";
	QString darkTheme = "Night";
	// Images
	bool remoteImages = false;		// Loading them contacts their servers.
	QString imageAction = "path";	// path, folder, upload
	QString imageFolder = "assets"; // Beside the note.
	QString uploader;				// Path of a PicGo program.
	// Spelling
	bool spelling = false;
	// Search
	QStringList searchExclusions{ "node_modules", ".git" };
	int searchMaxMegabytes = 8;
	bool searchHidden = false;
	bool searchIgnoreFiles = false; // Also search what .gitignore excludes.
	bool searchFollowLinks = false;
	bool pandoc = false;

	template<typename Self, typename F>
	static void visit(Self& p, F&& f)
	{
#define FIELD(name) f(#name, p.name)
		FIELD(autoSave);
		FIELD(autoSaveSeconds);
		FIELD(startUp);
		FIELD(startFolder);
		FIELD(openMode);
		FIELD(filesInNewWindow);
		FIELD(foldersInNewWindow);
		FIELD(previewTabs);
		FIELD(showTabBar);
		FIELD(openedFilesInSidebar);
		FIELD(revealInSidebar);
		FIELD(sortBy);
		FIELD(sortDescending);
		FIELD(treeExclusions);
		FIELD(outlineSide);
		FIELD(wrapOutline);
		FIELD(wordsPerMinute);
		FIELD(language);
		FIELD(fontFamily);
		FIELD(fontSize);
		FIELD(lineHeight);
		FIELD(lineWidth);
		FIELD(codeFontFamily);
		FIELD(codeFontSize);
		FIELD(wrapCode);
		FIELD(codeLineNumbers);
		FIELD(sourceLineNumbers);
		FIELD(trimCodeBlocks);
		FIELD(pairBrackets);
		FIELD(pairMarkdown);
		FIELD(pairQuotes);
		FIELD(quickInsert);
		FIELD(formatPopup);
		FIELD(rightToLeft);
		FIELD(hideScrollBar);
		FIELD(tabWidth);
		FIELD(defaultEncoding);
		FIELD(guessEncoding);
		FIELD(defaultLineEnding);
		FIELD(trailingNewline);
		FIELD(autoCheckTasks);
		FIELD(bulletMarker);
		FIELD(orderedDelimiter);
		FIELD(headingStyle);
		FIELD(frontMatterType);
		FIELD(looseLists);
		FIELD(superSubScript);
		FIELD(footnotes);
		FIELD(highlight);
		FIELD(alerts);
		FIELD(mathDollars);
		FIELD(mathGfm);
		FIELD(mathSingleBackslash);
		FIELD(mathDoubleBackslash);
		FIELD(fancyLists);
		FIELD(inlineDiff);
		FIELD(multilineQuotes);
		FIELD(cjkEmphasis);
		FIELD(renderHtml);
		FIELD(softBreakAsSpace);
		FIELD(mermaidLight);
		FIELD(mermaidDark);
		FIELD(plantumlServer);
		FIELD(followSystemTheme);
		FIELD(lightTheme);
		FIELD(darkTheme);
		FIELD(remoteImages);
		FIELD(imageAction);
		FIELD(imageFolder);
		FIELD(uploader);
		FIELD(spelling);
		FIELD(searchExclusions);
		FIELD(searchMaxMegabytes);
		FIELD(searchHidden);
		FIELD(searchIgnoreFiles);
		FIELD(searchFollowLinks);
		FIELD(pandoc);
#undef FIELD
	}
	bool operator==(const Preferences&) const = default;

	static constexpr int minText = 12, maxText = 32, maxCodeText = 28;
	static constexpr double minLineHeight = 1.2, maxLineHeight = 2;
	static constexpr int maxTabWidth = 8, maxSaveSeconds = 3600,
						 maxReadingSpeed = 999;
	struct Width
	{
		double value = 0;
		QString unit; // ch, px or %
	};
	// Reads a line width such as 80ch, or nothing when it is not usable.
	static std::optional<Width> width(const QString& text);
	// Puts values from a damaged settings file back into their ranges.
	void repair();
};

class PreferenceStore final : public QObject
{
	Q_OBJECT
  public:
	static PreferenceStore& instance();
	[[nodiscard]] const Preferences& values() const { return current; }
	// Tests and isolated windows pass false to keep the user's settings.
	void set(const Preferences& next, bool persist = true);
	void load();
  signals:
	void changed(const Preferences& before);

  private:
	Preferences current;
};
inline const Preferences& preferences()
{
	return PreferenceStore::instance().values();
}
