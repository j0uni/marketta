#include "launch.h"
#include "log.h"
#include "preferences.h"
#include "window.h"
#include <QCommandLineParser>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>

// Only --verbose shows these.
Q_LOGGING_CATEGORY(activity, "marketta", QtInfoMsg)

void Launch::describe(QCommandLineParser& parser)
{
	parser.setApplicationDescription("A local Markdown editor");
	parser.addHelpOption();
	parser.addVersionOption();
	parser.addOptions({
	  { "screenshot", "Save a picture of the editor and exit.", "file.png" },
	  { "read-only", "Open the documents without allowing changes." },
	  { { "n", "new-window" },
		"Start with a new window instead of the last session." },
	  { "safe", "Ignore changed keyboard shortcuts." },
	  { "disable-spellcheck", "Start without the spelling checker." },
	  { "user-data-dir",
		"Keep settings and recovery copies in this folder.",
		"folder" },
	  { "language",
		"Use this language, such as de, or a translation file.",
		"language" },
	  { "verbose", "Print what the editor does." },
	});
	parser.addPositionalArgument(
	  "document",
	  "Open a document or folder. A name without a file starts a new note.",
	  "[document...]");
}
Launch Launch::from(const QCommandLineParser& parser)
{
	Launch result;
	result.paths = parser.positionalArguments();
	result.screenshot = parser.value("screenshot");
	if (parser.isSet("user-data-dir"))
		result.dataFolder =
		  QFileInfo(parser.value("user-data-dir")).absoluteFilePath();
	result.readOnly = parser.isSet("read-only");
	result.newWindow = parser.isSet("new-window");
	result.safe = parser.isSet("safe");
	result.noSpelling = parser.isSet("disable-spellcheck");
	result.language = parser.value("language");
	result.verbose = parser.isSet("verbose");
	return result;
}
void Launch::prepare() const
{
	if (verbose)
		QLoggingCategory::setFilterRules("marketta.debug=true");
	if (!dataFolder.isEmpty())
	{
		QSettings::setDefaultFormat(QSettings::IniFormat);
		QSettings::setPath(
		  QSettings::IniFormat, QSettings::UserScope, dataFolder);
	}
	Window::ownShortcuts = !safe;
	Window::spellingAllowed = !noSpelling;
	qCDebug(activity).noquote() << "Settings:" << QSettings().fileName();
}
QString Launch::recoveryFolder() const
{
	return (dataFolder.isEmpty() ? QStandardPaths::writableLocation(
									 QStandardPaths::AppDataLocation)
								 : dataFolder) +
		   "/recovery";
}
void Launch::open(Window& window) const
{
	if (paths.isEmpty())
	{
		if (!newWindow)
			window.startUp();
		return;
	}
	for (const auto& path : paths)
	{
		// Notes that open in windows of their own are read-only as well.
		const auto before = window.findChildren<Window*>();
		const bool note = QFileInfo(path).isFile();
		window.openNamed(path);
		if (!readOnly || !note)
			continue;
		auto target = &window;
		for (const auto child : window.findChildren<Window*>())
			if (!before.contains(child))
				target = child;
		if (!target->editor().path.isEmpty())
			target->setReadOnly(true);
	}
}
