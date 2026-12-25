#pragma once
#include "blocks.h"
#include "editor.h"
#include "popups.h"
#include <QTimer>

// Helpers around the cursor and the pointer: automatic pairs, completions, the
// format bar, hints for links and the handles that move blocks. They watch the
// events of the editor, which works the same without them.
class EditorTools final : public QObject
{
	Q_OBJECT
  public:
	explicit EditorTools(Editor* editor);
	// The blocks of the current text.
	const md::BlockMap& blocks();
	static md::Notation notation();
	// Metadata to start with, and the place in it to write the title.
	static std::pair<QString, int> frontMatter();
	void hideAll();

  protected:
	bool eventFilter(QObject* target, QEvent* event) override;

  private:
	bool key(QKeyEvent& event);
	bool compose(const QInputMethodEvent& event);
	void hover(QPoint point);
	void hideHandles();
	// Whether Escape has something to close.
	[[nodiscard]] bool helping() const;

	// Completions
	void suggest();
	void closeSuggestions();
	QList<Suggestions::Choice> blockChoices(const QString& typed);
	QList<Suggestions::Choice> emojiChoices(const QString& typed);
	bool lineTrigger(const QTextCursor& cursor);

	// Format bar
	void settle();
	void showFormats();

	// Links and footnotes
	std::optional<std::pair<QTextBlock, md::InlineToken>> linkAt(QPoint point);
	void showLink();

	// Moving
	void placeHandle(QPoint point);
	void placeGrips(QPoint point);
	void dragBlock(QPoint point, bool drop);
	void dragTable(QPoint point, bool columns, bool drop);
	void mark(QRect line);
	void scrollNear(QPoint point);

	Editor& page;
	std::optional<md::BlockMap> map;
	int revision = -1;
	QPointer<Suggestions> suggestions;
	QPointer<FormatBar> formats;
	QPointer<HoverCard> card;
	QPointer<Grip> handle, rowGrip, columnGrip;
	QPointer<QWidget> marker;
	QTimer selectionDelay, hoverDelay, leaveDelay;
	QPoint pointer;
	md::Unit handled;
	Editor::TablePlace place;
	// The place where completions were dismissed, or -1.
	int dismissed = -1;
	// Text that an input method took away when it began to compose.
	std::pair<int, QString> composedOver{ -1, {} };
	bool typed = false;
	bool selecting = false;
	bool pressing = false;
	bool forwarding = false;
	bool dragging = false;
};
