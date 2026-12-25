#pragma once
#include "textsearch.h"
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <memory>
#include <optional>
#include <vector>

// The patterns of a .gitignore file.
class IgnoreRules
{
  public:
	explicit IgnoreRules(const QStringList& lines);
	// Whether the last pattern that matches excludes the path, which is
	// relative to the folder of the file. Nothing when no pattern matches.
	[[nodiscard]] std::optional<bool> excludes(const QString& path,
											   bool directory) const;
	[[nodiscard]] bool isEmpty() const { return rules.empty(); }

  private:
	struct Rule
	{
		QRegularExpression pattern;
		bool negated;
		bool directories;
		bool nameOnly;
	};
	std::vector<Rule> rules;
};

struct FolderQuery
{
	// The text of an open note, which can differ from its file.
	struct Note
	{
		QString id;
		QString name;
		QString path;
		QString text;
	};
	SearchQuery query;
	QList<Note> notes;
	QStringList files;
	QStringList folders;
	QStringList exclusions;
	int maxMegabytes = 8;
	bool hidden = false;
	bool ignored = false;
	bool followLinks = false;
};

struct LineHit
{
	Hit hit;
	int line = 0;
	// Part of the line, and where the match is in it.
	QString excerpt;
	int from = 0;
	int length = 0;
};
struct FileHits
{
	// Set for an open note.
	QString id;
	QString name;
	QString path;
	QList<LineHit> lines;
	bool more = false;
};
struct FolderSummary
{
	QString error;
	bool finished = false;
	bool limited = false;
	int largeFiles = 0;
	int complexFiles = 0;
	int longLines = 0;
	int unreadable = 0;
};

// Searches notes and folders on another thread. That thread only knows a shared
// state, so this object can go away at any time.
class FolderSearch final : public QObject
{
	Q_OBJECT
  public:
	static constexpr int maxMatches = 5000;
	static constexpr int maxPerFile = 1000;
	static constexpr int maxFiles = 3000;
	explicit FolderSearch(QObject* parent);
	~FolderSearch() override;
	void start(FolderQuery query);
	void cancel();
	[[nodiscard]] bool running() const { return state != nullptr; }

  signals:
	void found(const QList<FileHits>& files);
	void finished(const FolderSummary& summary);

  private:
	struct State;
	static void run(const FolderQuery& query, State& state);
	void collect();
	std::shared_ptr<State> state;
	QTimer poll;
};
