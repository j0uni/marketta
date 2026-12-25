#pragma once
#include "window.h"
#include <functional>

// Opens the files that the system hands to the running app, such as after a
// double click in Finder. Windows and Linux put them on the command line.
class OpenRequests final : public QObject
{
  public:
	// Catches requests from now on, and keeps them until begin().
	explicit OpenRequests(QObject& app);
	void begin(Window& first);

  protected:
	bool eventFilter(QObject* target, QEvent* event) override;

  private:
	void deliver();
	QPointer<Window> root;
	QStringList waiting;
	QTimer retry;
};

// The app that the system opens Markdown files with. Tests replace the calls,
// so that they never change the settings of the computer.
struct MarkdownHandler
{
	// Whether this build can become that app.
	std::function<bool()> available;
	std::function<bool()> chosen;
	// Calls back on the main thread with whether it worked.
	std::function<void(const std::function<void(bool)>&)> choose;

	static MarkdownHandler& instance();
	static MarkdownHandler system();
};
