#pragma once
#include "mermaid.h"
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <functional>
#include <memory>

// Everything that can contact a server. Nothing here runs unless the user turned
// on remote images or set a PlantUML server. Without Qt Network every request
// fails.
namespace network
{
struct Reply
{
	QByteArray data;
	// Empty when data is complete.
	QString error;
};
struct Limits
{
	qint64 bytes = 16 * 1024 * 1024;
	int milliseconds = 15000;
	bool redirects = true;
};
using Done = std::function<void(const Reply&)>;
[[nodiscard]] bool available();
[[nodiscard]] bool allowed(const QUrl& url);
// Sends no cookies, credentials or referrer. Deleting the result cancels it.
[[nodiscard]] QObject* get(const QUrl& url,
						   const Limits& limits,
						   QObject* owner,
						   const Done& done);
// Refuses pictures that would take too much memory.
[[nodiscard]] QImage decoded(const QByteArray& data);
} // namespace network

// Pictures from the web, kept in memory for all windows.
class RemoteImages final : public QObject
{
	Q_OBJECT
  public:
	explicit RemoteImages(QObject* parent);
	static RemoteImages& instance();
	// The picture, or nothing while it is loading, broken or not allowed.
	QImage picture(const QString& address);
	// The bytes of a loaded picture, for exports.
	[[nodiscard]] QByteArray data(const QString& address) const;
	[[nodiscard]] bool pending() const;
	void reload();

  signals:
	void loaded();

  private:
	struct Entry
	{
		QByteArray data;
		QImage image;
		QElapsedTimer used;
	};
	void start();
	void store(const QString& address, const QByteArray& bytes);
	QHash<QString, Entry> cache;
	QStringList queue;
	QHash<QString, QObject*> running;
};

// Draws PlantUML on the server that the user chose.
class Plantuml final : public QObject
{
	Q_OBJECT
  public:
	Plantuml();
	// Nothing when the address of the server cannot be used.
	static QUrl address(const QString& server, const QString& text);
	void request(const QStringList& sources);
	[[nodiscard]] const DiagramPicture* lookup(const QString& source) const;
	[[nodiscard]] bool pending() const;
	void clear();
	// Typing must not send every letter to the server.
	static constexpr int pause = 700;

  signals:
	void updated();

  private:
	void startNext();
	QHash<QString, DiagramPicture> cache;
	QStringList queue;
	std::unique_ptr<QObject> running;
	QTimer delay;
};
