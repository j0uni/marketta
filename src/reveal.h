#pragma once
#include <QString>

// Shows a file or folder in Finder, Explorer or the file manager. Where the
// system allows it, the entry is selected.
void revealInFileManager(const QString& path);
