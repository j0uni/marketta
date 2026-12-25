#include "network.h"
#include "diagramsource.h"
#include "preferences.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QImageReader>
#include <QPointer>
#include <QRegularExpression>
#include <utility>
#ifdef MARKETTA_NETWORK
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#endif

namespace network
{
bool allowed(const QUrl& url)
{
	return url.isValid() && !url.host().isEmpty() &&
		   (url.scheme() == "https" || url.scheme() == "http");
}
QImage decoded(const QByteArray& data)
{
	QBuffer source;
	source.setData(data);
	if (!source.open(QIODevice::ReadOnly))
		return {};
	QImageReader reader(&source);
	reader.setAutoTransform(true);
	const auto size = reader.size();
	if (!size.isValid() || qint64(size.width()) * size.height() > 48000000)
		return {};
	if (size.width() > 2400 || size.height() > 2400)
		reader.setScaledSize(size.scaled(2400, 2400, Qt::KeepAspectRatio));
	return reader.read();
}
#ifdef MARKETTA_NETWORK
namespace
{
class NoCookies final : public QNetworkCookieJar
{
  public:
	using QNetworkCookieJar::QNetworkCookieJar;
	[[nodiscard]] QList<QNetworkCookie> cookiesForUrl(const QUrl&) const override
	{
		return {};
	}
	bool setCookiesFromUrl(const QList<QNetworkCookie>&, const QUrl&) override
	{
		return false;
	}
};
// One request. Finishes exactly once, unless it is deleted first.
class Download final : public QObject
{
  public:
	Download(const QUrl& url, const Limits& bounds, QObject* parent, Done callback)
	  : QObject(parent)
	  , limits(bounds)
	  , done(std::move(callback))
	{
		manager.setCookieJar(new NoCookies(&manager));
		// A server that asks for a password gets none.
		QNetworkRequest request(url);
		request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
							 QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
							 QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
							 QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
							 limits.redirects
							   ? QNetworkRequest::UserVerifiedRedirectPolicy
							   : QNetworkRequest::ManualRedirectPolicy);
		request.setMaximumRedirectsAllowed(5);
		request.setRawHeader("Accept", "image/*");
		request.setRawHeader("User-Agent", "Marketta");
		reply = manager.get(request);
		connect(reply,
				&QNetworkReply::redirected,
				this,
				[this](const QUrl& target)
				{
					const auto next = reply->url().resolved(target);
					const bool weaker = reply->url().scheme() == "https" &&
										next.scheme() != "https";
					if (allowed(next) && !weaker)
						emit reply->redirectAllowed();
					else
						finish(
						  tr("The server sent the request somewhere else."));
				});
		connect(reply, &QNetworkReply::readyRead, this, &Download::read);
		connect(reply,
				&QNetworkReply::finished,
				this,
				[this]
				{
					if (done)
						read();
					const auto status =
					  reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
						.toInt();
					if (reply->error() != QNetworkReply::NoError && status < 400)
						finish(tr("The server did not answer."));
					else if (status != 200)
						finish(
						  tr("The server answered with error %1.").arg(status));
					else
						finish({});
				});
		timeout.setSingleShot(true);
		connect(&timeout,
				&QTimer::timeout,
				this,
				[this] { finish(tr("The server took too long to answer.")); });
		timeout.start(limits.milliseconds);
	}
	~Download() override
	{
		done = nullptr;
		reply->disconnect(this);
		reply->abort();
	}

  private:
	void read()
	{
		data += reply->read(limits.bytes + 1 - data.size());
		if (data.size() > limits.bytes)
			finish(tr("The picture is too large."));
	}
	void finish(const QString& error)
	{
		const auto callback = std::exchange(done, nullptr);
		if (!callback)
			return;
		timeout.stop();
		const Reply result{ error.isEmpty() ? data : QByteArray{}, error };
		// The caller may delete this object now.
		QTimer::singleShot(0, this, [callback, result] { callback(result); });
	}
	Limits limits;
	Done done;
	QNetworkAccessManager manager;
	QNetworkReply* reply = nullptr;
	QByteArray data;
	QTimer timeout;
};
} // namespace
bool available()
{
	return true;
}
QObject* get(const QUrl& url,
			 const Limits& limits,
			 QObject* owner,
			 const Done& done)
{
	return new Download(url, limits, owner, done);
}
#else
bool available()
{
	return false;
}
QObject* get(const QUrl&, const Limits&, QObject* owner, const Done& done)
{
	auto request = new QObject(owner);
	QTimer::singleShot(
	  0,
	  request,
	  [done] { done({ {}, tr("This build has no network support.") }); });
	return request;
}
#endif
} // namespace network

RemoteImages& RemoteImages::instance()
{
	// Requests must end before the application does.
	static QPointer<RemoteImages> images;
	if (!images)
		images = new RemoteImages(QCoreApplication::instance());
	return *images;
}
RemoteImages::RemoteImages(QObject* parent)
  : QObject(parent)
{
	connect(&PreferenceStore::instance(),
			&PreferenceStore::changed,
			this,
			[this](const Preferences& before)
			{
				if (before.remoteImages != preferences().remoteImages)
					reload();
			});
}
QImage RemoteImages::picture(const QString& address)
{
	if (!preferences().remoteImages || address.size() > 4096)
		return {};
	if (const auto entry = cache.find(address); entry != cache.end())
	{
		entry->used.start();
		return entry->image;
	}
	if (!network::allowed(QUrl(address)) || queue.contains(address) ||
		running.contains(address) || queue.size() >= 256)
		return {};
	queue.append(address);
	start();
	return {};
}
QByteArray RemoteImages::data(const QString& address) const
{
	const auto entry = cache.constFind(address);
	return preferences().remoteImages && entry != cache.cend() &&
			   !entry->image.isNull()
			 ? entry->data
			 : QByteArray{};
}
bool RemoteImages::pending() const
{
	return !queue.isEmpty() || !running.isEmpty();
}
void RemoteImages::start()
{
	constexpr int parallel = 4;
	while (!queue.isEmpty() && running.size() < parallel)
	{
		const auto address = queue.takeFirst();
		running.insert(address,
					   network::get(QUrl(address),
									{},
									this,
									[this, address](const network::Reply& reply)
									{
										if (const auto request =
											  running.take(address))
											request->deleteLater();
										store(address, reply.data);
										start();
										emit loaded();
									}));
	}
}
void RemoteImages::store(const QString& address, const QByteArray& bytes)
{
	constexpr qsizetype limit = 192 * 1024 * 1024;
	constexpr qint64 recent = 60000;
	// A failure is stored too, or every repaint would ask the server again.
	Entry next{ bytes, network::decoded(bytes), {} };
	next.used.start();
	const auto size = [](const Entry& entry)
	{ return entry.data.size() + entry.image.sizeInBytes(); };
	const auto total = [&]
	{
		qsizetype sum = size(next);
		for (const auto& entry : std::as_const(cache))
			sum += size(entry);
		return sum;
	};
	if (total() > limit)
		cache.removeIf([](const decltype(cache)::iterator& it)
					   { return it->used.elapsed() > recent; });
	if (next.image.isNull() || total() > limit)
	{
		next.data.clear();
		next.image = {};
	}
	cache.insert(address, next);
}
void RemoteImages::reload()
{
	queue.clear();
	qDeleteAll(std::exchange(running, {}));
	cache.clear();
	emit loaded();
}

Plantuml::Plantuml()
{
	delay.setSingleShot(true);
	connect(&delay, &QTimer::timeout, this, &Plantuml::startNext);
}
QUrl Plantuml::address(const QString& server, const QString& text)
{
	static const QRegularExpression form(R"(^https?://[^\s?#@]{1,512}$)");
	auto base = server.trimmed();
	while (base.endsWith('/'))
		base.chop(1);
	const auto encoded = md::plantumlEncoded(text);
	// Servers refuse longer addresses.
	constexpr qsizetype limit = 20000;
	if (!form.match(base).hasMatch() || encoded.size() > limit)
		return {};
	const QUrl url(base + "/png/" + encoded);
	return network::allowed(url) ? url : QUrl{};
}
void Plantuml::request(const QStringList& sources)
{
	cache.removeIf([&](auto it) { return !sources.contains(it.key()); });
	const auto before = queue;
	queue.clear();
	for (const auto& source : sources)
		if (!cache.contains(source) && !queue.contains(source))
			queue.append(source);
	if (running && (queue.isEmpty() || queue.first() != before.value(0)))
		running.reset();
	if (queue.isEmpty())
		delay.stop();
	else if (!running)
		delay.start(pause);
}
const DiagramPicture* Plantuml::lookup(const QString& source) const
{
	const auto entry = cache.constFind(source);
	return entry == cache.cend() ? nullptr : &entry.value();
}
bool Plantuml::pending() const
{
	return !queue.isEmpty();
}
void Plantuml::clear()
{
	running.reset();
	queue.clear();
	delay.stop();
	cache.clear();
}
void Plantuml::startNext()
{
	if (queue.isEmpty() || running)
		return;
	const auto source = queue.first();
	const auto finish = [this, source](DiagramPicture result)
	{
		queue.removeAll(source);
		cache.insert(source, std::move(result));
		startNext();
		emit updated();
	};
	const auto url =
	  address(preferences().plantumlServer, md::plantumlText(source));
	if (url.isEmpty())
	{
		// Not from within request, whose caller is still laying out the note.
		finish({ {},
				 {},
				 tr("Check the server address and the length."),
				 {},
				 {},
				 1 });
		return;
	}
	network::Limits limits;
	limits.redirects = false;
	running.reset(
	  network::get(url,
				   limits,
				   nullptr,
				   [this, finish](const network::Reply& reply)
				   {
					   running.release()->deleteLater();
					   DiagramPicture result{ {}, reply.data, reply.error, {}, {}, 1 };
					   if (reply.error.isEmpty())
					   {
						   result.image = network::decoded(reply.data);
						   if (result.image.isNull())
							   result.error = tr("The server sent no picture.");
						   else if (!reply.data.startsWith("\x89PNG"))
						   {
							   // Exports expect this format.
							   QByteArray bytes;
							   QBuffer target(&bytes);
							   if (target.open(QIODevice::WriteOnly) &&
								   result.image.save(&target, "PNG"))
								   result.png = bytes;
						   }
					   }
					   finish(std::move(result));
				   }));
}
