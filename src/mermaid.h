#pragma once

#include <QHash>
#include <QImage>
#include <QProcess>
#include <QTimer>
#include <optional>

#ifdef Q_OS_MACOS
int renderMermaid();
#endif

struct DiagramPicture
{
	QImage image;
	QByteArray png;
	QString error;
	QString theme{};
	// The same picture as vectors, when the renderer has them.
	QByteArray svg{};
	// Pixels for each point of the picture.
	double density = 2;
	[[nodiscard]] qsizetype bytes() const
	{
		return image.sizeInBytes() + png.size() + svg.size();
	}
};

class Mermaid final : public QObject
{
	Q_OBJECT
  public:
	static constexpr int maxLength = 50000;
	Mermaid();
	~Mermaid() override;
	// The themes that the bundled renderer has.
	static const QStringList& themes();
	static bool dark(const QString& theme) { return theme.contains("dark"); }
	// Draws the diagrams in a theme, and also in a second one if it is given.
	void request(const QStringList& sources,
				 const QString& theme = "default",
				 const QString& second = {});
	// The picture in the current theme, or an older one until that is ready.
	const DiagramPicture* lookup(const QString& source) const;
	const DiagramPicture* lookup(const QString& source,
								 const QString& theme) const;
	bool pending() const;

  signals:
	void updated();

  private:
	// A diagram and its theme.
	using Job = std::pair<QString, QString>;
	void startNext();
	void prune();
	void complete(DiagramPicture result);
	QHash<Job, DiagramPicture> cache;
	QList<Job> queue, wanted;
	QString current = "default";
	std::optional<Job> rendering;
	QProcess worker;
	QTimer timeout;
};
