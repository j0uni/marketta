#include "exporting.h"
#include "launch.h"
#include "mermaid.h"
#include "openwith.h"
#include "preferences.h"
#include "translation.h"
#include "window.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QTimer>

int main(int argc, char** argv)
{
#ifdef Q_OS_MACOS
	if (argc == 2 && QByteArrayView(argv[1]) == "--render-mermaid")
		return renderMermaid();
#endif
	QApplication app(argc, argv);
	OpenRequests requests(app);
#ifdef Q_OS_MACOS
	QApplication::setFont(QFont("Helvetica Neue", 13));
#else
	// On macOS the bundle has the icon.
	QIcon icon;
	for (const int size : { 32, 64, 256 })
		icon.addFile(QString(":/icon/marketta-%1.png").arg(size));
	QApplication::setWindowIcon(icon);
#endif
	QApplication::setApplicationName("Marketta");
	QApplication::setOrganizationName("Marketta");
	// On macOS this names the settings file after the bundle.
	QApplication::setOrganizationDomain("j0uni.github.io");
	QApplication::setApplicationVersion("1.0");
	QCommandLineParser options;
	Launch::describe(options);
	options.process(app);
	const auto launch = Launch::from(options);
	const auto& shot = launch.screenshot;
	launch.prepare();
	if (shot.isEmpty())
		PreferenceStore::instance().load();
	// A picture for the documentation does not depend on the system.
	translation::use(!launch.language.isEmpty() ? launch.language
					 : shot.isEmpty()			? preferences().language
												: "en");
	Window window(!shot.isEmpty());
	if (shot.isEmpty())
		window.startRecovery(launch.recoveryFolder());
	launch.open(window);
	if (!shot.isEmpty())
	{
		window.setAttribute(Qt::WA_ShowWithoutActivating);
		window.setWindowFlag(Qt::WindowDoesNotAcceptFocus);
	}
	window.show();
	window.sessionReady = shot.isEmpty();
	if (shot.isEmpty())
		QTimer::singleShot(0,
						   &window,
						   [&window, &requests]
						   {
							   window.offerDrafts();
							   requests.begin(window);
							   window.offerMarkdown();
						   });
	if (!shot.isEmpty())
	{
		QTimer::singleShot(
		  2000,
		  &window,
		  [&window, shot]
		  {
			  const bool saved = window.grab().save(shot, "PNG");
			  if (!saved)
				  qCritical() << "Could not write screenshot" << shot;
			  QCoreApplication::exit(saved ? EXIT_SUCCESS : EXIT_FAILURE);
		  });
	}
	return QApplication::exec();
}
