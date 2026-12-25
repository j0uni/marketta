#include "reveal.h"
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>

void revealInFileManager(const QString& path)
{
#ifdef Q_OS_WIN
	if (QProcess::startDetached(
		  "explorer.exe", { "/select,", QDir::toNativeSeparators(path) }))
		return;
#endif
	QDesktopServices::openUrl(
	  QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}
