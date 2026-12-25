#include "mermaid.h"
#include "translation.h"
#include <QJsonDocument>
#include <QRegularExpression>
#include <utility>

namespace
{
// The helper process has no translations, so its messages are translated here.
// Those of the libraries that draw stay as they are.
[[maybe_unused]] constexpr const char* messages[]{
	QT_TR_NOOP("Check the diagram syntax."),
	QT_TR_NOOP(
	  "Check the mark, the encoding and the other parts of the chart."),
	QT_TR_NOOP("External data and images are not loaded. Put the data in the "
			   "chart."),
	QT_TR_NOOP("A chart is a JSON object with a mark and an encoding."),
};
QString problem(const QString& message, const QString& source)
{
	static const QRegularExpression place("^Line (\\d+) · (.*)$");
	if (const auto match = place.match(message); match.hasMatch())
		return tr("Line %1 · %2")
		  .arg(match.captured(1), tr(match.captured(2).toUtf8().constData()));
	if (message != "json")
		return tr(message.toUtf8().constData());
	// The first line has the kind of the diagram.
	const auto bytes = source.section('\n', 1).toUtf8();
	QJsonParseError error;
	(void)QJsonDocument::fromJson(bytes, &error);
	const auto line =
	  bytes.first(qBound(0, error.offset, int(bytes.size()))).count('\n');
	return tr("Line %1 · Check the JSON: %2.")
	  .arg(line + 1)
	  .arg(error.error == QJsonParseError::NoError ? tr("syntax error")
												   : error.errorString());
}
} // namespace

Mermaid::Mermaid()
{
	timeout.setSingleShot(true);
	connect(&timeout, &QTimer::timeout, &worker, &QProcess::kill);
	connect(&worker,
			&QProcess::errorOccurred,
			this,
			[this](QProcess::ProcessError error)
			{
				if (error == QProcess::FailedToStart)
					complete(
					  { {}, {}, tr("Cannot start the Mermaid renderer.") });
			});
	connect(&worker,
			&QProcess::finished,
			this,
			[this](int code, QProcess::ExitStatus status)
			{
				if (!rendering)
				{
					complete({});
					return;
				}
				DiagramPicture result;
				if (status == QProcess::NormalExit && code == 0)
				{
					// The length of the SVG, the SVG and the PNG.
				const auto output = worker.readAllStandardOutput();
				const auto end = output.indexOf('\n');
				const auto size = output.first(qMax(qsizetype(0), end)).toLongLong();
				if (end > 0 && size >= 0 && size < output.size() - end - 1)
				{
					result.svg = output.sliced(end + 1, size);
					result.png = output.sliced(end + 1 + size);
				}
					result.image = QImage::fromData(result.png, "PNG");
				}
				else if (status == QProcess::NormalExit && code == EXIT_FAILURE)
				{
					result.error =
					  problem(QString::fromUtf8(worker.readAllStandardError())
								.simplified()
								.left(240),
							  rendering->first);
				}
				if (result.image.isNull() && result.error.isEmpty())
					result.error =
					  tr("Unable to draw this chart. Try a simpler diagram.");
				complete(std::move(result));
			});
}
Mermaid::~Mermaid()
{
	worker.disconnect(this);
	if (worker.state() != QProcess::NotRunning)
	{
		worker.kill();
		if (!worker.waitForFinished(1000) &&
			worker.state() != QProcess::NotRunning)
			qWarning("The diagram renderer did not stop in time.");
	}
}
const QStringList& Mermaid::themes()
{
	static const QStringList all{
		"default",	  "neutral",		  "forest",		 "base", "neo",
		"redux",	  "redux-color",	  "classic",	 "dark", "neo-dark",
		"redux-dark", "redux-dark-color", "classic-dark"
	};
	return all;
}
const DiagramPicture* Mermaid::lookup(const QString& source) const
{
	if (const auto exact = lookup(source, current))
		return exact;
	for (auto it = cache.cbegin(); it != cache.cend(); ++it)
		if (it.key().first == source)
			return &it.value();
	return nullptr;
}
const DiagramPicture* Mermaid::lookup(const QString& source,
									  const QString& theme) const
{
	const auto entry = cache.constFind({ source, theme });
	return entry == cache.cend() ? nullptr : &entry.value();
}
bool Mermaid::pending() const
{
	return !queue.isEmpty() || worker.state() != QProcess::NotRunning;
}
void Mermaid::prune()
{
	if (queue.isEmpty())
		cache.removeIf([&](auto it) { return !wanted.contains(it.key()); });
}
void Mermaid::request(const QStringList& sources,
					  const QString& theme,
					  const QString& second)
{
	// Drop pictures no longer in this note. Identical fences share a single
	// render.
	cache.removeIf([&](auto it) { return !sources.contains(it.key().first); });
	queue.clear();
	wanted.clear();
	current = theme;
	for (const auto& look : { theme, second })
		for (const auto& source : sources)
		{
			const Job job{ source, look };
			if (look.isEmpty() || wanted.contains(job))
				continue;
			wanted.append(job);
			if (!cache.contains(job))
				queue.append(job);
		}
	prune();
	if (rendering && !queue.contains(*rendering))
	{
		// Invalidate this result before killing the process. Undo can request
		// the same source again before the finished signal arrives.
		rendering.reset();
		worker.kill();
	}
	startNext();
}
void Mermaid::startNext()
{
	if (queue.isEmpty() || worker.state() != QProcess::NotRunning)
		return;
	rendering = queue.first();
#ifdef Q_OS_MACOS
	timeout.start(5000);
	worker.start(QCoreApplication::applicationFilePath(),
				 { "--render-mermaid" });
	if (!rendering)
		return;
	const auto input = (rendering->second + '\n' + rendering->first).toUtf8();
	if (worker.write(input) != input.size())
		worker.kill();
	worker.closeWriteChannel();
#else
	complete({ {}, {}, tr("Mermaid pictures require macOS.") });
#endif
}
void Mermaid::complete(DiagramPicture result)
{
	timeout.stop();
	if (rendering && queue.removeAll(*rendering))
	{
		qsizetype bytes = result.bytes();
		for (auto it = cache.cbegin(); it != cache.cend(); ++it)
			if (wanted.contains(it.key()))
				bytes += it->bytes();
		if (bytes > 64 * 1024 * 1024)
			result = {
				{},
				{},
				tr("The pictures in this note are too large to preview.")
			};
		result.theme = rendering->second;
		cache.insert(*rendering, std::move(result));
		prune();
	}
	rendering.reset();
	QTimer::singleShot(0,
					   this,
					   [this]
					   {
						   startNext();
						   emit updated();
					   });
}
