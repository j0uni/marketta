#pragma once
#include "model.h"
#include <variant>

// Changes to files from the sidebar. None of them replaces anything.
namespace fileactions
{
// The new path, or the reason why nothing changed.
using Outcome = std::variant<QString, Failure>;
Outcome createNote(const QString& directory, const QString& name);
Outcome createFolder(const QString& directory, const QString& name);
Outcome rename(const QString& path, const QString& name);
Outcome move(const QString& path, const QString& directory);
// Copies a file or folder. A name that is taken gets a new one.
Outcome copy(const QString& path, const QString& directory);
Outcome trash(const QString& path);
// Where a path ends up after from became to, if it is part of it.
std::optional<QString> relocated(const QString& path,
								 const QString& from,
								 const QString& to);
} // namespace fileactions
