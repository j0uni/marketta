#pragma once
#include "model.h"
#include <QDateTime>
#include <QHash>
#include <QLockFile>
#include <QThreadPool>
#include <memory>

// A private copy of a document with changes that are not saved yet.
struct Draft
{
	QString id;
	QString path;
	QString name;
	TextFile file;
	// Identifies the file the changes were made to.
	QByteArray base;
	int cursor = 0;
	QHash<QString, QByteArray> images;
	QDateTime time;
	QString location;
	static QByteArray digest(const QByteArray& bytes);
};

// Every running copy of the application owns a folder with a lock. A folder
// whose owner is gone holds the drafts of a session that ended unexpectedly.
class Recovery final
{
  public:
	explicit Recovery(const QString& root);
	~Recovery();
	[[nodiscard]] bool ready() const;
	void save(Draft draft);
	void remove(const QString& id);
	void wait();
	[[nodiscard]] QList<Draft> abandoned() const;
	static void forget(const Draft& draft);

  private:
	QString root, folder;
	std::unique_ptr<QLockFile> lock;
	// One thread keeps writes and removals in order without blocking typing.
	QThreadPool writer;
};
