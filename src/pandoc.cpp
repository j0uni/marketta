#include "pandoc.h"
#include "log.h"
#include "model.h"
#include "preferences.h"
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <QProgressDialog>
#include <QStandardPaths>
#include <QTimer>
#include <memory>

namespace pandoc
{
const QList<Format>& formats()
{
	static const QList<Format> list{
		{ "Word", "docx", "docx" },
		{ "OpenDocument", "odt", "odt" },
		{ "RTF", "rtf", "rtf" },
		{ "EPUB", "epub3", "epub" },
		{ "LaTeX", "latex", "tex" },
		{ "reStructuredText", "rst", "rst" },
		{ "Org Mode", "org", "org" },
		{ "MediaWiki", "mediawiki", "wiki" },
		{ "Textile", "textile", "textile" },
	};
	return list;
}
QString program()
{
	const auto found = QStandardPaths::findExecutable("pandoc");
	if (!found.isEmpty())
		return found;
	// Programs started from the desktop do not get the path of the shell.
	return QStandardPaths::findExecutable("pandoc",
										  { "/opt/homebrew/bin",
											"/usr/local/bin",
											"/opt/local/bin",
											QDir::homePath() + "/.local/bin" });
}
QString reader()
{
	const auto& p = preferences();
	QString name = "gfm";
	if (p.superSubScript)
		name += "+superscript+subscript";
	if (!p.footnotes)
		name += "-footnotes";
	if (!p.mathDollars)
		name += "-tex_math_dollars";
	return name;
}
QStringList importArguments(const QString& source)
{
	// The sandbox keeps a document from pulling in other files or addresses.
	return { "--sandbox",   "--standalone", "--to=gfm",
			 "--wrap=none", "--",			source };
}
QStringList exportArguments(const Format& format,
							const QString& target,
							const QString& filter,
							const QString& folder)
{
	QStringList list{ "--from=" + reader(),
					  "--to=" + format.writer,
					  "--standalone",
					  "--output=" + target };
	if (!filter.isEmpty())
		list.append("--lua-filter=" + filter);
	if (!folder.isEmpty())
		list.append("--resource-path=" + folder);
	return list;
}
QByteArray localFilter()
{
	return R"(local function remote(address)
  return address:match('^%s*//') or
    (address:match('^%s*%a[%w+.-]*://') and
     not address:lower():match('^%s*file:'))
end
function Image(image)
  if remote(image.src) then
    local label = image.caption
    if #label == 0 then label = { pandoc.Str(image.src) } end
    return pandoc.Link(label, image.src, image.title)
  end
end
function Meta(meta)
  for _, name in ipairs({ 'css', 'stylesheet', 'cover-image',
                          'epub-cover-image', 'bibliography', 'csl' }) do
    meta[name] = nil
  end
  return meta
end
)";
}
void run(QWidget* owner,
		 const QString& label,
		 const Job& job,
		 std::function<void(const Result&)> done)
{
	auto progress = new QProgressDialog(label, tr("Cancel"), 0, 0, owner);
	progress->setWindowModality(Qt::WindowModal);
	// Most documents are done before a dialog would be of use.
	QTimer::singleShot(400, progress, &QWidget::show);
	auto process = new QProcess(progress);
	if (!job.folder.isEmpty())
		process->setWorkingDirectory(job.folder);
	auto output = std::make_shared<QByteArray>();
	const auto finish =
	  [progress = QPointer(progress), done = std::move(done), output](
		const QString& problem)
	{
		if (!progress)
			return;
		const bool canceled = progress->wasCanceled();
		// Leaves nobody to call a second time.
		progress->disconnect();
		progress->findChild<QProcess*>()->disconnect();
		progress->hide();
		progress->deleteLater();
		if (!canceled)
			done({ *output, problem });
	};
	QObject::connect(process,
					 &QProcess::readyReadStandardOutput,
					 progress,
					 [process, output, finish]
					 {
						 *output += process->readAllStandardOutput();
						 if (output->size() <= TextFile::maxBytes)
							 return;
						 finish(tr(
						   "The converted note exceeds the limit of 8 MiB."));
						 process->kill();
					 });
	QObject::connect(
	  process,
	  &QProcess::finished,
	  progress,
	  [process, finish](int code, QProcess::ExitStatus status)
	  {
		  if (status == QProcess::NormalExit && code == 0)
		  {
			  finish({});
			  return;
		  }
		  const auto reason =
			QString::fromUtf8(process->readAllStandardError()).trimmed();
		  finish(reason.isEmpty()
				   ? tr("Pandoc could not convert this document.")
				   : tr("Pandoc could not convert this document.") + "\n" +
					   reason.first(qMin(reason.size(), qsizetype(1000))));
	  });
	QObject::connect(process,
					 &QProcess::errorOccurred,
					 progress,
					 [finish](QProcess::ProcessError error)
					 {
						 if (error == QProcess::FailedToStart)
							 finish(tr("Pandoc could not be started."));
					 });
	QObject::connect(progress,
					 &QProgressDialog::canceled,
					 process,
					 [process, finish]
					 {
						 finish({});
						 process->kill();
					 });
	qCDebug(activity).noquote() << "Running" << job.program << job.arguments;
	process->start(job.program, job.arguments);
	process->write(job.input);
	process->closeWriteChannel();
}
} // namespace pandoc
