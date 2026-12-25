#pragma once
#include <QList>
#include <QPointer>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocument>

// QSyntaxHighlighter lays the rest of the document out again after every block
// that changes, which makes a full pass quadratic. This one applies a pass as
// a single change.
class Highlighter : public QObject
{
	Q_OBJECT
  public:
	explicit Highlighter(QTextDocument* document);
	void rehighlight();
	void rehighlightBlock(const QTextBlock& block);
	void rehighlightLines(int first, int last);
	// Single lines, as one change of the layout.
	void rehighlightBlocks(const QList<int>& numbers);
	// Skips changes that a later full pass covers or that keep the formats.
	void pause(bool wanted) { paused = wanted; }

  protected:
	virtual void highlightBlock(const QString& line) = 0;
	// Called before a pass.
	virtual void begin() {}
	// The first or last line whose format can depend on a changed one.
	[[nodiscard]] virtual QTextBlock reach(const QTextBlock& block, bool) const
	{
		return block;
	}
	void setFormat(int start, int count, const QTextCharFormat& format);
	[[nodiscard]] QTextBlock currentBlock() const { return visiting; }
	[[nodiscard]] int previousBlockState() const;
	void setCurrentBlockState(int state) { visiting.setUserState(state); }

  private:
	void run(QTextBlock block, int end);
	void pass(QTextBlock block, int end, int& first, int& last);
	bool format(const QTextBlock& block);
	QPointer<QTextDocument> document;
	QTextBlock visiting;
	QList<QTextCharFormat> formats;
	bool running = false;
	bool paused = false;
};
