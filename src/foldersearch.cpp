#include "foldersearch.h"
#include "model.h"
#include <QDir>
#include <QFile>
#include <QSet>
#include <QThreadPool>
#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <utility>

namespace
{
const QStringList noteNames{ "*.md",
							 "*.markdown",
							 "*.mdown",
							 "*.mdx",
							 "*.txt" };
constexpr int excerptLead = 60;
constexpr int excerptSize = 240;

// The expression for a pattern, in which * and ? do not match a slash.
QString wildcard(const QString& glob)
{
	QString result;
	for (qsizetype i = 0; i < glob.size(); ++i)
	{
		const auto c = glob.at(i);
		if (c == '*')
		{
			auto end = i;
			while (end + 1 < glob.size() && glob.at(end + 1) == '*')
				++end;
			const bool opens = i == 0 || glob.at(i - 1) == '/';
			const bool deep = end == i + 1 && opens;
			if (deep && end + 1 < glob.size() && glob.at(end + 1) == '/')
			{
				result += "(?:.*/)?";
				++end;
			}
			else if (deep && end + 1 == glob.size())
				result += ".+";
			else
				result += "[^/]*";
			i = end;
		}
		else if (c == '?')
			result += "[^/]";
		else if (c == '[')
		{
			auto close = i + 1;
			if (close < glob.size() &&
				(glob.at(close) == '!' || glob.at(close) == '^'))
				++close;
			if (close < glob.size() && glob.at(close) == ']')
				++close;
			while (close < glob.size() && glob.at(close) != ']')
				close += glob.at(close) == '\\' ? 2 : 1;
			if (close >= glob.size())
			{
				result += "\\[";
				continue;
			}
			auto set = glob.mid(i + 1, close - i - 1);
			const bool negated = set.startsWith('!') || set.startsWith('^');
			if (negated)
				set.remove(0, 1);
			set.replace('[', "\\[");
			if (set.startsWith(']'))
				set.prepend('\\');
			result += (negated ? "(?!/)[^" : "(?!/)[") + set + ']';
			i = close;
		}
		else
		{
			if (c == '\\' && i + 1 < glob.size())
				++i;
			result += QRegularExpression::escape(glob.mid(i, 1));
		}
	}
	return result;
}

// The rules that apply in a folder, with those of the folders above it.
struct Level
{
	std::shared_ptr<const Level> above;
	QString base;
	IgnoreRules rules;
};
QString withSlash(const QString& path)
{
	return path.endsWith('/') ? path : path + '/';
}
std::shared_ptr<const Level> readRules(const QString& directory,
									   std::shared_ptr<const Level> above)
{
	const auto base = withSlash(directory);
	QFile file(base + ".gitignore");
	if (!QFileInfo(file).isFile() || !file.open(QIODevice::ReadOnly))
		return above;
	IgnoreRules rules(QString::fromUtf8(file.read(1024 * 1024)).split('\n'));
	if (rules.isEmpty())
		return above;
	return std::make_shared<Level>(
	  Level{ std::move(above), base, std::move(rules) });
}
bool excluded(const Level* level, const QString& path, bool directory)
{
	for (; level; level = level->above.get())
		if (const auto verdict =
			  level->rules.excludes(path.mid(level->base.size()), directory))
			return *verdict;
	return false;
}
// Git also applies the files between the top of the repository and a folder.
std::shared_ptr<const Level> rulesAbove(const QString& folder)
{
	QStringList between;
	auto place = folder;
	while (!QFileInfo::exists(withSlash(place) + ".git"))
	{
		const auto parent = QFileInfo(place).path();
		if (parent == place || parent.isEmpty() || parent == ".")
			return nullptr;
		place = parent;
		between.prepend(place);
	}
	std::shared_ptr<const Level> level;
	for (const auto& directory : std::as_const(between))
		level = readRules(directory, std::move(level));
	return level;
}
LineHit describe(const QString& text, const Hit& hit, int line)
{
	LineHit result;
	result.hit = hit;
	result.line = line;
	const auto start =
	  hit.start > 0 ? text.lastIndexOf('\n', hit.start - 1) + 1 : qsizetype(0);
	auto end = text.indexOf('\n', hit.start);
	if (end < 0)
		end = text.size();
	auto from = start;
	while (from < hit.start && text.at(from).isSpace())
		++from;
	const bool cut = hit.start - from > excerptLead;
	if (cut)
	{
		from = hit.start - excerptLead;
		if (text.at(from).isLowSurrogate())
			++from;
	}
	auto last = qMin(end, from + excerptSize);
	if (last > from && last < text.size() && text.at(last).isLowSurrogate())
		--last;
	result.excerpt = (cut ? QStringLiteral("…") : QString{}) +
					 text.sliced(from, last - from).replace('\t', ' ');
	result.from = int(hit.start - from) + int(cut);
	result.length =
	  int(qBound(qsizetype(0), last - hit.start, qsizetype(hit.length)));
	return result;
}
} // namespace

IgnoreRules::IgnoreRules(const QStringList& lines)
{
	for (auto line : lines.mid(0, 5000))
	{
		if (line.endsWith('\r'))
			line.chop(1);
		while (line.endsWith(' ') && !line.endsWith("\\ "))
			line.chop(1);
		if (line.isEmpty() || line.startsWith('#') || line.size() > 1000)
			continue;
		const bool negated = line.startsWith('!');
		if (negated)
			line.remove(0, 1);
		const bool directories = line.endsWith('/');
		if (directories)
			line.chop(1);
		const bool nameOnly = !line.contains('/');
		if (line.startsWith('/'))
			line.remove(0, 1);
		if (line.isEmpty())
			continue;
		QRegularExpression pattern(
		  "(*NO_JIT)(*LIMIT_MATCH=20000)\\A(?:" + wildcard(line) + ")\\z",
		  QRegularExpression::DotMatchesEverythingOption);
		if (pattern.isValid())
			rules.push_back(
			  { std::move(pattern), negated, directories, nameOnly });
	}
}
std::optional<bool> IgnoreRules::excludes(const QString& path,
										  bool directory) const
{
	const auto name = QStringView(path).mid(path.lastIndexOf('/') + 1);
	for (auto rule = rules.rbegin(); rule != rules.rend(); ++rule)
		if ((directory || !rule->directories) &&
			rule->pattern.matchView(rule->nameOnly ? name : QStringView(path))
			  .hasMatch())
			return !rule->negated;
	return std::nullopt;
}

struct FolderSearch::State
{
	std::atomic_bool cancelled = false;
	std::mutex mutex;
	// These need the mutex.
	std::deque<FileHits> ready;
	FolderSummary summary;
	bool done = false;
};

FolderSearch::FolderSearch(QObject* parent)
  : QObject(parent)
{
	poll.setInterval(30);
	connect(&poll, &QTimer::timeout, this, &FolderSearch::collect);
}
FolderSearch::~FolderSearch()
{
	cancel();
}
void FolderSearch::cancel()
{
	poll.stop();
	if (state)
		state->cancelled = true;
	state.reset();
}
void FolderSearch::start(FolderQuery query)
{
	cancel();
	state = std::make_shared<State>();
	QThreadPool::globalInstance()->start(
	  [shared = state, query = std::move(query)]
	  {
		  run(query, *shared);
		  const std::scoped_lock lock(shared->mutex);
		  shared->done = true;
	  });
	poll.start();
}
void FolderSearch::collect()
{
	QList<FileHits> batch;
	std::optional<FolderSummary> summary;
	{
		const std::scoped_lock lock(state->mutex);
		// Showing a few hundred lines at a time leaves room for typing.
		for (qsizetype rows = 0; rows < 400 && !state->ready.empty();)
		{
			rows += 1 + state->ready.front().lines.size();
			batch.append(std::move(state->ready.front()));
			state->ready.pop_front();
		}
		if (state->done && state->ready.empty())
			summary = state->summary;
	}
	const auto current = state;
	if (!batch.isEmpty())
		emit found(batch);
	// A receiver can have started another search.
	if (!summary || current != state)
		return;
	poll.stop();
	state.reset();
	emit finished(*summary);
}
void FolderSearch::run(const FolderQuery& query, State& state)
{
	const auto cancelled = [&]
	{ return state.cancelled.load(std::memory_order_relaxed); };
	FolderSummary summary;
	const TextSearch search(query.query);
	int matches = 0, files = 0;
	const auto full = [&]
	{ return matches >= maxMatches || files >= maxFiles; };
	const auto nameMatches = [&](const QString& name)
	{
		bool result = false;
		search.scan(name,
					[&](const Hit&, const QRegularExpressionMatch&)
					{
						result = true;
						return false;
					});
		return result;
	};
	const auto look = [&](FileHits file, const QString* text)
	{
		if (text)
		{
			int line = 1;
			qsizetype counted = 0;
			const auto outcome = search.scan(
			  *text,
			  [&](const Hit& hit, const QRegularExpressionMatch&)
			  {
				  // Stop at the first match that no longer fits.
				  if (file.lines.size() >= maxPerFile || matches >= maxMatches)
				  {
					  file.more = true;
					  return false;
				  }
				  line += int(QStringView(*text)
								.sliced(counted, hit.start - counted)
								.count('\n'));
				  counted = hit.start;
				  file.lines.append(describe(*text, hit, line));
				  ++matches;
				  return true;
			  },
			  cancelled);
			summary.complexFiles +=
			  int(outcome.end == TextSearch::End::TooComplex);
			summary.longLines += int(outcome.skippedLines);
			summary.limited |= file.more;
		}
		if (cancelled() ||
			(file.lines.isEmpty() && !file.more && !nameMatches(file.name)))
			return;
		++files;
		const std::scoped_lock lock(state.mutex);
		state.ready.push_back(std::move(file));
	};

	QSet<QString> seen;
	for (const auto& note : query.notes)
	{
		if (cancelled())
			return;
		if (!note.path.isEmpty())
		{
			seen.insert(note.path);
			if (const auto real = QFileInfo(note.path).canonicalFilePath();
				!real.isEmpty())
				seen.insert(real);
		}
		if (full())
			summary.limited = true;
		else
			look({ note.id, note.name, note.path, {}, false }, &note.text);
	}
	const qint64 maxBytes = qint64(qMax(1, query.maxMegabytes)) * 1024 * 1024;
	const auto visit = [&](const QFileInfo& info, const QString& real)
	{
		if (seen.contains(info.absoluteFilePath()) || seen.contains(real))
			return;
		seen.insert(real);
		if (full())
		{
			summary.limited = true;
			return;
		}
		FileHits file{
			{}, info.fileName(), info.absoluteFilePath(), {}, false
		};
		// Larger notes cannot be opened either.
		if (info.size() > qMin(maxBytes, qint64(TextFile::maxBytes)))
		{
			++summary.largeFiles;
			look(std::move(file), nullptr);
			return;
		}
		const auto result = readNote(file.path);
		const auto note = std::get_if<TextFile>(&result);
		summary.unreadable += int(!note);
		look(std::move(file), note ? &note->text : nullptr);
	};
	for (const auto& path : query.files)
	{
		if (cancelled())
			return;
		if (const QFileInfo info(path); info.isFile())
			visit(info, info.canonicalFilePath());
	}

	struct Place
	{
		QString path;
		// Relative to the folder that the user opened.
		QString inside;
		std::shared_ptr<const Level> rules;
		bool top;
	};
	std::deque<Place> waiting;
	for (const auto& folder : query.folders)
	{
		const auto path = QDir(folder).absolutePath();
		waiting.push_back(
		  { path, {}, query.ignored ? nullptr : rulesAbove(path), true });
	}
	const IgnoreRules exclusions(query.exclusions);
	auto wanted =
	  QDir::Files | QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Readable;
	if (query.hidden)
		wanted |= QDir::Hidden;
	if (!query.followLinks)
		wanted |= QDir::NoSymLinks;
	// Folders by their real path, so that links cannot lead in circles.
	QSet<QString> entered;
	for (const auto& place : waiting)
		entered.insert(QFileInfo(place.path).canonicalFilePath());
	QSet<QString> tops;
	// Nearby notes come first, so walk level by level.
	for (; !waiting.empty(); waiting.pop_front())
	{
		if (cancelled())
			return;
		if (full())
		{
			summary.limited = true;
			break;
		}
		const auto place = waiting.front();
		const auto real = QFileInfo(place.path).canonicalFilePath();
		if (real.isEmpty() || (place.top && tops.contains(real)))
			continue;
		if (place.top)
			tops.insert(real);
		const auto rules =
		  query.ignored ? nullptr : readRules(place.path, place.rules);
		const auto entries =
		  QDir(place.path)
			.entryInfoList(noteNames, wanted, QDir::Name | QDir::IgnoreCase);
		for (const auto& entry : entries)
		{
			if (cancelled())
				return;
			// With NoSymLinks, Qt 6.10 on macOS lists hidden entries as well.
			if (!query.hidden &&
				(entry.isHidden() || entry.fileName().startsWith('.')))
				continue;
			const auto path = entry.absoluteFilePath();
			const bool directory = entry.isDir();
			if (exclusions.excludes(place.inside + entry.fileName(), directory)
				  .value_or(false) ||
				excluded(rules.get(), path, directory))
				continue;
			const auto target = entry.isSymLink()
								  ? entry.canonicalFilePath()
								  : withSlash(real) + entry.fileName();
			if (!directory)
				visit(entry, target);
			else if (!target.isEmpty() && !entered.contains(target))
			{
				entered.insert(target);
				waiting.push_back({ path,
									place.inside + entry.fileName() + '/',
									rules,
									false });
			}
		}
	}
	summary.finished = true;
	summary.error = search.error();
	const std::scoped_lock lock(state.mutex);
	state.summary = summary;
}
