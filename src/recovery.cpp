#include "recovery.h"
#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

namespace
{
constexpr auto ownerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
constexpr qint64 maxDraftBytes = 256 * 1024 * 1024;

QByteArray serialized(const Draft& draft)
{
	QJsonObject images;
	for (auto it = draft.images.cbegin(); it != draft.images.cend(); ++it)
		images.insert(it.key(), QString::fromLatin1(it->toBase64()));
	QJsonArray endings;
	for (auto it = draft.file.endings.cbegin(); it != draft.file.endings.cend();
		 ++it)
		endings.append(QJsonArray{ it.key(), int(it.value()) });
	const QJsonObject header{
		{ "version", 1 },
		{ "path", draft.path },
		{ "name", draft.name },
		{ "crlf", draft.file.crlf },
		{ "bom", draft.file.bom },
		{ "finalNewline", draft.file.finalNewline },
		{ "encoding", int(draft.file.encoding) },
		{ "codec", draft.file.codec },
		{ "endings", endings },
		{ "base", QString::fromLatin1(draft.base.toHex()) },
		{ "cursor", draft.cursor },
		{ "images", images },
		{ "time", draft.time.toUTC().toString(Qt::ISODateWithMs) }
	};
	return QJsonDocument(header).toJson(QJsonDocument::Compact) + '\n' +
		   draft.file.text.toUtf8();
}
std::optional<Draft> readDraft(const QString& location)
{
	QFile file(location);
	if (file.size() > maxDraftBytes || !file.open(QIODevice::ReadOnly))
		return std::nullopt;
	const auto bytes = file.readAll();
	const auto end = bytes.indexOf('\n');
	if (end < 0)
		return std::nullopt;
	const auto header = QJsonDocument::fromJson(bytes.first(end)).object();
	if (header.value("version").toInt() != 1)
		return std::nullopt;
	Draft draft;
	draft.id = QFileInfo(location).completeBaseName();
	draft.location = location;
	draft.path = header.value("path").toString();
	draft.name = header.value("name").toString();
	draft.file.text = QString::fromUtf8(QByteArrayView(bytes).sliced(end + 1));
	draft.file.crlf = header.value("crlf").toBool();
	draft.file.bom = header.value("bom").toBool();
	draft.file.finalNewline = header.value("finalNewline").toBool();
	draft.file.encoding = TextFile::Encoding(
	  qBound(0, header.value("encoding").toInt(), int(TextFile::Named)));
	draft.file.codec = header.value("codec").toString();
	for (const auto& entry : header.value("endings").toArray())
		draft.file.endings.insert(
		  entry.toArray().at(0).toInt(),
		  LineEnding(qBound(
			0, entry.toArray().at(1).toInt(), int(LineEnding::Paragraph))));
	draft.base =
	  QByteArray::fromHex(header.value("base").toString().toLatin1());
	draft.cursor = header.value("cursor").toInt();
	const auto images = header.value("images").toObject();
	for (auto it = images.begin(); it != images.end(); ++it)
		draft.images.insert(it.key(),
							QByteArray::fromBase64(it->toString().toLatin1()));
	draft.time =
	  QDateTime::fromString(header.value("time").toString(), Qt::ISODateWithMs);
	return draft;
}
} // namespace

QByteArray Draft::digest(const QByteArray& bytes)
{
	return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}
Recovery::Recovery(const QString& directory)
  : root(directory)
  , folder(directory + '/' + QUuid::createUuid().toString(QUuid::Id128))
{
	writer.setMaxThreadCount(1);
	constexpr auto access = ownerOnly | QFileDevice::ExeOwner;
	if (!QDir().mkpath(QFileInfo(root).absolutePath()) ||
		(!QDir(root).exists() && !QDir().mkdir(root, access)) ||
		!QDir().mkdir(folder, access))
	{
		qWarning(
		  "Recovery copies are off because their folder is unavailable.");
		return;
	}
	QFile::setPermissions(root, access);
	lock = std::make_unique<QLockFile>(folder + "/lock");
	// Only a missing process makes a lock stale, not a long session.
	lock->setStaleLockTime(0);
	if (!lock->tryLock(0))
		lock.reset();
}
Recovery::~Recovery()
{
	writer.waitForDone();
	if (!lock)
		return;
	lock->unlock();
	// Fails, as intended, while a draft is left.
	QDir().rmdir(folder);
}
bool Recovery::ready() const
{
	return lock != nullptr;
}
void Recovery::save(Draft draft)
{
	if (!lock)
		return;
	writer.start(
	  [target = folder + '/' + draft.id + ".draft", copy = std::move(draft)]
	  {
		  if (const auto failure =
				writeBytes(target, serialized(copy), ownerOnly))
			  qWarning().noquote()
				<< "Could not write a recovery copy:" << failure->reason;
	  });
}
void Recovery::remove(const QString& id)
{
	if (lock)
		writer.start([target = folder + '/' + id + ".draft"]
					 { QFile::remove(target); });
}
void Recovery::wait()
{
	writer.waitForDone();
}
QList<Draft> Recovery::abandoned() const
{
	QList<Draft> drafts;
	const auto sessions =
	  QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
	for (const auto& session : sessions)
	{
		if (session.absoluteFilePath() == QFileInfo(folder).absoluteFilePath())
			continue;
		const QDir directory(session.absoluteFilePath());
		QLockFile owner(directory.filePath("lock"));
		owner.setStaleLockTime(0);
		if (!owner.tryLock(0))
			continue;
		const auto files =
		  directory.entryInfoList({ "*.draft" }, QDir::Files, QDir::Time);
		for (const auto& file : files)
			if (auto draft = readDraft(file.absoluteFilePath()))
				drafts.append(std::move(*draft));
		owner.unlock();
		if (files.isEmpty())
			QDir().rmdir(directory.absolutePath());
	}
	return drafts;
}
void Recovery::forget(const Draft& draft)
{
	if (draft.location.isEmpty())
		return;
	QFile::remove(draft.location);
	QDir().rmdir(QFileInfo(draft.location).absolutePath());
}
