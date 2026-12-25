#pragma once
#include <QString>
#include <optional>

class QWidget;

// Asks where to save. The dialog confirms before it returns an existing file.
std::optional<QString> destination(QWidget* owner,
								   const QString& title,
								   const QString& initial,
								   const QString& filter,
								   const QString& suffix);
// Files with these patterns, for a file dialog.
QString fileFilter(const QString& name,
				   const QString& patterns,
				   bool others = false);
QString absoluteName(const QString& path);
