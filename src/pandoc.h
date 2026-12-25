#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

class QWidget;

// Converts with a pandoc program that the user has installed.
namespace pandoc
{
struct Format
{
	QString label, writer, suffix;
};
const QList<Format>& formats();
// Path of the program, or nothing.
QString program();
// The reader that matches the syntax the editor has turned on.
QString reader();
QStringList importArguments(const QString& source);
QStringList exportArguments(const Format& format,
							const QString& target,
							const QString& filter,
							const QString& folder);
// Drops what pandoc would download. Pictures become links.
QByteArray localFilter();

struct Job
{
	QString program;
	QStringList arguments;
	QByteArray input;
	QString folder;
};
struct Result
{
	QByteArray output;
	// Empty when it worked.
	QString problem;
};
// Runs without blocking and shows a dialog that can cancel. Nothing is called
// after a cancel or when the owner is gone.
void run(QWidget* owner,
		 const QString& label,
		 const Job& job,
		 std::function<void(const Result&)> done);
} // namespace pandoc
