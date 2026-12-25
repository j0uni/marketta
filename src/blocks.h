#pragma once
#include "model.h"

namespace md
{
// What a block of the source can be turned into.
enum class Form
{
	Paragraph,
	Heading,
	Quote,
	Code,
	Math,
	Html,
	Bullets,
	Numbers,
	Tasks
};
// A paragraph, a list item with its children, a table, a fence and so on.
// Lines are counted from 0 and the last one is included.
struct Unit
{
	enum Kind
	{
		None,
		Blank,
		Front,
		Fence,
		Math,
		Table,
		Quote,
		Item,
		Heading,
		Underlined,
		Rule,
		Html,
		Paragraph
	};
	Kind kind = None;
	int first = -1, last = -1;
	// Column of its first character.
	int indent = 0;
	explicit operator bool() const { return kind != None; }
	bool operator==(const Unit&) const = default;
};
// How commands write new Markdown.
struct Notation
{
	QString bullet = "-", delimiter = ".";
	bool underline = false;
	bool loose = false;
};
// The text after an edit, and where the cursor belongs.
struct Revision
{
	QStringList lines;
	int line = 0, column = 0;
};
class BlockMap
{
  public:
	explicit BlockMap(const QString& source);
	[[nodiscard]] const QStringList& lines() const { return rows; }
	[[nodiscard]] int lineAt(int position) const;
	[[nodiscard]] int position(int line) const { return starts.at(line); }
	// The innermost block that has this line.
	[[nodiscard]] Unit at(int line) const;
	// The list item that contains a block, or None.
	[[nodiscard]] Unit parent(const Unit& unit) const;
	// The neighbors in the same item, or at the top level.
	[[nodiscard]] Unit next(const Unit& unit) const;
	[[nodiscard]] Unit previous(const Unit& unit) const;
	// The block itself or the one around it that is beside the given one.
	[[nodiscard]] Unit beside(Unit unit, const Unit& other) const;
	// The items of a list, or the block alone.
	[[nodiscard]] QList<Unit> list(const Unit& unit) const;
	[[nodiscard]] QString text(const Unit& unit) const;
	[[nodiscard]] static bool convertible(const Unit& unit);

	using Result = std::optional<Revision>;
	[[nodiscard]] Result duplicated(const Unit& unit,
									const Notation& style) const;
	[[nodiscard]] Result removed(const Unit& unit) const;
	[[nodiscard]] Result spaced(const Unit& unit, bool after) const;
	// Moves a block next to another one that is beside it.
	[[nodiscard]] Result moved(const Unit& unit,
							   const Unit& target,
							   bool after) const;
	[[nodiscard]] Result turned(const Unit& unit,
								Form form,
								int level,
								const Notation& style) const;
	// Puts other lines in the place of a block. The cursor position counts from
	// the first of them.
	[[nodiscard]] Result replaced(const Unit& unit,
								  const QStringList& content,
								  int line,
								  int column) const;
	// Adds or removes the blank lines between the items of a list.
	[[nodiscard]] Result loosened(const Unit& unit) const;
	// Removes blank lines at both ends of code, except around the given line.
	[[nodiscard]] Result trimmed(int keep) const;

  private:
	struct Row
	{
		QString text;
		int from = -1;
	};
	struct Numbering
	{
		int line = -1, start = 0, step = 0;
	};
	[[nodiscard]] bool blank(int line) const;
	[[nodiscard]] bool inside(int line) const;
	[[nodiscard]] bool item(int line) const;
	[[nodiscard]] bool quote(int line) const;
	[[nodiscard]] bool underlinedAt(int line) const;
	[[nodiscard]] bool plain(int line) const;
	[[nodiscard]] int childColumn(int line) const;
	[[nodiscard]] Unit itemAt(int line) const;
	[[nodiscard]] int gapBefore(int line) const;
	[[nodiscard]] int gapAfter(int line) const;
	[[nodiscard]] int listGap(const Unit& unit) const;
	[[nodiscard]] static bool needsGap(const Unit& above, const Unit& below);
	[[nodiscard]] QString marker(int line) const;
	[[nodiscard]] Numbering numbering(const Unit& unit, int except = -1) const;
	[[nodiscard]] QList<Row> all() const;
	static QStringList joined(const QList<Row>& rows,
							  const QList<Numbering>& numbered);
	static void renumber(QStringList& lines, int line, const Numbering& how);
	static void remark(QStringList& lines,
					   const Unit& unit,
					   const QString& marker);
	QStringList rows;
	QList<int> starts;
	// State after each line, as in the highlighter.
	QList<int> states;
	// The first line of the HTML that a line belongs to, or -1.
	QList<int> html;
	int front = 0;
};
} // namespace md
