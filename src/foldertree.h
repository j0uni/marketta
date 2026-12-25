#pragma once
#include "globs.h"
#include <QFileSystemWatcher>
#include <QSet>
#include <QTimer>
#include <QTreeWidget>

// The folders of a window. Reads a folder when it is opened.
class FolderTree final : public QTreeWidget
{
	Q_OBJECT
  public:
	explicit FolderTree(QWidget* parent);
	void setFolders(const QStringList& paths);
	[[nodiscard]] QStringList folders() const;
	void reload(const QString& directory);
	QTreeWidgetItem* find(const QString& path) const;
	// Reads every folder that is open again.
	void refresh();
	[[nodiscard]] bool contains(const QString& path) const;
	// Opens the folders above an entry and selects it.
	bool reveal(const QString& path);
	static QString pathOf(const QTreeWidgetItem* item);
	static bool isFolder(const QTreeWidgetItem* item);
	// Moves entries into a folder and reports each one.
	void moveInto(const QStringList& paths, const QString& directory);

	// Copies or moves the entries that were last copied or cut in any window.
	static void keep(const QStringList& paths, bool cut);
	void paste(const QString& directory);

  signals:
	// A single click, which may open a note for a quick look only.
	void previewed(QString path);
	void opened(QString path);
	void moved(QString from, QString to);
	void trashed(QString path);
	void foldersChanged();
	void problem(QString message);

  protected:
	void contextMenuEvent(QContextMenuEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void drawBranches(QPainter* painter,
					  const QRect& rect,
					  const QModelIndex& index) const override;

  private:
	void fill(QTreeWidgetItem* item);
	QTreeWidgetItem* entry(QTreeWidgetItem* parent,
						   const QString& path,
						   bool directory);
	QString askName(const QString& title, const QString& initial);
	QFileSystemWatcher watcher;
	QTimer settle;
	QSet<QString> changed;
};
