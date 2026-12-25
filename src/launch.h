#pragma once
#include <QString>
#include <QStringList>

class QCommandLineParser;
class Window;

// What the command line asked for.
struct Launch
{
	QStringList paths;
	QString screenshot, dataFolder, language;
	bool readOnly = false;
	bool newWindow = false;
	bool safe = false;
	bool noSpelling = false;
	bool verbose = false;

	static void describe(QCommandLineParser& parser);
	static Launch from(const QCommandLineParser& parser);
	// Settings and shared choices. Comes before the first window.
	void prepare() const;
	// Folder for the recovery copies.
	[[nodiscard]] QString recoveryFolder() const;
	void open(Window& window) const;
};
