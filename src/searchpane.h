#pragma once
#include "foldersearch.h"
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QTreeWidget>
#include <QWidget>
#include <functional>

struct Theme;

// The sidebar page that searches open notes, recent files and folders.
class SearchPane final : public QWidget
{
	Q_OBJECT
  public:
	// What to search besides the settings, which the pane reads itself.
	using Sources = std::function<FolderQuery()>;
	SearchPane(QWidget* parent, Sources sources);
	// Puts the keyboard focus here, with this text to search for if there is
	// any.
	void begin(const QString& text = {});
	void restart();
	[[nodiscard]] bool editing() const;
	void setTheme(const Theme& theme);

  signals:
	// The file or open note, and the match in it unless only its name matched.
	void chosen(const FileHits& file, const Hit& hit, const SearchQuery& query);

  protected:
	bool eventFilter(QObject* watched, QEvent* event) override;
	void hideEvent(QHideEvent* event) override;
	void showEvent(QShowEvent* event) override;

  private:
	void changed();
	void show(const QList<FileHits>& files);
	void finish(const FolderSummary& summary);
	void clear();
	void open(QTreeWidgetItem* item);
	[[nodiscard]] QString tally() const;
	Sources sources;
	QPointer<QLineEdit> input;
	QPointer<QCheckBox> caseBox, wholeBox, regexBox;
	QPointer<QLabel> status;
	QPointer<QTreeWidget> results;
	FolderSearch search;
	QTimer delay;
	// The query of the results on show, which stay until new ones arrive.
	SearchQuery asked, shown;
	bool outdated = false;
	bool interrupted = false;
	int matches = 0;
	int files = 0;
};
