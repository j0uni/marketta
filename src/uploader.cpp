#include "uploader.h"
#include "preferences.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <utility>

namespace
{
constexpr qsizetype maxOutput = 1024 * 1024;

QString usable(const QString& text)
{
	const QUrl url(text.trimmed());
	const bool web = url.scheme() == "https" || url.scheme() == "http";
	return web && !url.host().isEmpty() ? text.trimmed() : QString{};
}
QString fromJson(const QString& line)
{
	const auto object = QJsonDocument::fromJson(line.toUtf8()).object();
	if (object.value("success").toBool())
		for (const auto key : { "imgUrl", "url", "result" })
		{
			const auto value = object.value(QLatin1StringView(key));
			const auto found =
			  usable(value.isArray() ? value.toArray().last().toString()
									 : value.toString());
			if (!found.isEmpty())
				return found;
		}
	return {};
}
} // namespace

Uploader::Uploader(QObject* parent)
  : QObject(parent)
{
	limit.setSingleShot(true);
	connect(&limit,
			&QTimer::timeout,
			this,
			[this]
			{
				late = true;
				process.kill();
			});
	connect(&process,
			&QProcess::errorOccurred,
			this,
			[this](QProcess::ProcessError error)
			{
				if (error == QProcess::FailedToStart)
					finish(
					  { {}, tr("The upload program could not be started.") });
			});
	connect(&process,
			&QProcess::finished,
			this,
			[this](int code, QProcess::ExitStatus status)
			{
				if (std::exchange(stopping, false))
				{
					if (!queue.isEmpty())
						start();
					return;
				}
				const auto output =
				  QString::fromUtf8(process.readAllStandardOutput().left(maxOutput));
				const auto problems =
				  QString::fromUtf8(process.readAllStandardError().left(maxOutput));
				if (late)
					finish({ {}, tr("The upload program took too long.") });
				else if (status != QProcess::NormalExit || code != 0)
				{
					const auto reason = problems.simplified().left(200);
					finish(
					  { {},
						tr("The upload program failed.") +
						  (reason.isEmpty() ? QString{} : "\n" + reason) });
				}
				else if (const auto found = address(output + '\n' + problems);
						 !found.isEmpty())
					finish({ found, {} });
				else
					finish(
					  { {}, tr("The upload program printed no address.") });
			});
}
Uploader::~Uploader()
{
	process.disconnect(this);
	if (process.state() != QProcess::NotRunning)
	{
		process.kill();
		if (!process.waitForFinished(1000))
			qWarning("The upload program did not stop in time.");
	}
}
QString Uploader::address(const QString& output)
{
	static const QRegularExpression colors("\\x1b\\[[0-9;]*m");
	static const QRegularExpression breaks("[\\r\\n]+");
	// PicGo logs its steps first and prints the address in the last line.
	auto lines = QString(output).remove(colors).split(breaks, Qt::SkipEmptyParts);
	while (!lines.isEmpty())
	{
		const auto line = lines.takeLast().trimmed();
		if (const auto found = fromJson(line); !found.isEmpty())
			return found;
		static const QRegularExpression report(
		  R"(^(?:\[PicGo SUCCESS\]|success|succeeded|uploaded)\s*:?\s*(\S+)$)",
		  QRegularExpression::CaseInsensitiveOption);
		const auto match = report.match(line);
		if (const auto found = usable(match.hasMatch() ? match.captured(1) : line);
			!found.isEmpty() && !found.contains(' '))
			return found;
	}
	return {};
}
void Uploader::upload(const QString& file, const Done& done)
{
	queue.append({ file, done });
	if (queue.size() > 1)
		return;
	emit changed(true);
	if (!stopping)
		start();
}
void Uploader::start()
{
	late = false;
	const auto wanted = preferences().uploader.trimmed();
	const auto program = wanted.contains('/') || wanted.contains('\\')
						   ? QFileInfo(wanted).absoluteFilePath()
						   : QStandardPaths::findExecutable(wanted);
	if (wanted.isEmpty() || !QFileInfo(program).isExecutable() ||
		QFileInfo(program).isDir())
	{
		QTimer::singleShot(
		  0,
		  this,
		  [this]
		  {
			  finish(
				{ {},
				  tr("Choose an upload program in the preferences first.") });
		  });
		return;
	}
	limit.start(timeout);
	// An argument list, so no shell sees the name of the file.
	process.start(program, { "u", queue.first().file }, QIODevice::ReadOnly);
}
void Uploader::finish(const Result& result)
{
	if (queue.isEmpty())
		return;
	limit.stop();
	const auto job = queue.takeFirst();
	job.done(result);
	// From the event loop, because the process is still reporting its end.
	QTimer::singleShot(0,
					   this,
					   [this]
					   {
						   if (queue.isEmpty())
							   emit changed(false);
						   else if (process.state() == QProcess::NotRunning)
							   start();
					   });
}
void Uploader::cancel()
{
	const auto jobs = std::exchange(queue, {});
	limit.stop();
	if (process.state() != QProcess::NotRunning)
	{
		stopping = true;
		process.kill();
	}
	for (const auto& job : jobs)
		job.done({ {}, {}, true });
	if (!jobs.isEmpty())
		emit changed(false);
}
