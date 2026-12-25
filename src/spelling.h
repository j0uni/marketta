#pragma once
#include <QList>
#include <QStringList>
#include <memory>
#include <utility>

// The spell checker of the operating system.
class SpellChecker
{
  public:
	using Ranges = QList<std::pair<int, int>>;
	SpellChecker() = default;
	virtual ~SpellChecker() = default;
	SpellChecker(const SpellChecker&) = delete;
	SpellChecker& operator=(const SpellChecker&) = delete;
	// Start and length of every misspelled word.
	virtual Ranges check(const QString& text) = 0;
	virtual QStringList suggestions(const QString& word) = 0;
	virtual void learn(const QString& word) = 0;
	virtual void ignore(const QString& word) = 0;
};
// Nothing where Marketta does not support the system's checker.
std::shared_ptr<SpellChecker> systemSpellChecker();
