#pragma once
#include <QRegularExpression>
#include <QStringList>

// Patterns such as node_modules, *.txt or drafts/**. One without a slash
// matches a name in any folder, one with a slash the path below the top folder.
class Globs final
{
  public:
	Globs() = default;
	explicit Globs(const QStringList& patterns);
	[[nodiscard]] bool match(const QString& relative) const;

  private:
	QList<QRegularExpression> names, paths;
};
