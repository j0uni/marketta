#pragma once
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <functional>

struct SearchQuery
{
	QString text;
	bool matchCase = false;
	bool wholeWord = false;
	bool regex = false;
	bool operator==(const SearchQuery&) const = default;
};

struct Hit
{
	int start = 0;
	int length = 0;
	[[nodiscard]] int end() const { return start + length; }
	bool operator==(const Hit&) const = default;
};

// Finds a query in text whose lines end with line feeds. An expression sees one
// line at a time unless it names a line break itself. It cannot run away: the
// work at each position and the length of a line are limited.
class TextSearch
{
  public:
	static constexpr int maxLine = 20000;
	enum class End
	{
		Complete,
		Stopped,
		TooComplex
	};
	struct Outcome
	{
		End end = End::Complete;
		bool skippedLines = false;
	};
	// Returns false to stop.
	using Visit =
	  std::function<bool(const Hit&, const QRegularExpressionMatch&)>;

	explicit TextSearch(const SearchQuery& query);
	// Why the expression is invalid, or an empty string.
	[[nodiscard]] const QString& error() const { return problem; }
	[[nodiscard]] bool usable() const { return ready; }
	Outcome scan(const QString& text,
				 const Visit& visit,
				 const std::function<bool()>& stop = {}) const;
	// Whether the query finds exactly this text.
	[[nodiscard]] static bool covers(const SearchQuery& query,
									 const QString& text);
	// Fills in \1, $1, ${name}, $&, \n and \t.
	static QString expand(const QString& replacement,
						  const QRegularExpressionMatch& match);

  private:
	QRegularExpression pattern;
	QString problem;
	bool ready = false;
	bool byLine = false;
};

struct SearchResults
{
	QList<Hit> hits;
	// What takes the place of each hit, when a replacement was given.
	QStringList replacements;
	QString error;
	TextSearch::Outcome outcome;
};
SearchResults findAll(const QString& text,
					  const SearchQuery& query,
					  int limit,
					  int milliseconds,
					  const QString* replacement = nullptr);
