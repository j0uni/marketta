#pragma once
#include "blocks.h"
#include "exporting.h"
#include "formula.h"
#include "highlighter.h"
#include "mermaid.h"
#include "model.h"
#include "network.h"
#include "preferences.h"
#include "spelling.h"
#include <QDateTime>
#include <QHash>
#include <QMouseEvent>
#include <QPointer>
#include <QTextBlock>
#include <QTextEdit>
#include <QUuid>

class MediaTools;

namespace md
{
struct ImageLine;
bool tableDivider(const QTextBlock& block);
// Folder for stored images, relative to the note, or nothing when the pattern
// leads outside the folder of the note.
std::optional<QString> imageFolder(const QString& pattern, const QString& note);
// Widths of a list or quote prefix in unzoomed pixels. The block indent depends
// only on the text, so undo restores both together.
struct Marker
{
	int lead = 0;
	int width = 0;
};
Marker listMarker(const QTextBlock& block);
// Space around a line in unzoomed pixels. Like the indent, it is a format that
// depends only on the text. The side is the padding of a code block.
struct Space
{
	int above = 0;
	int side = 0;
};
// Level of a heading, in either notation, or 0.
int headingDepth(const QTextBlock& block);
// The kind of a quote that starts with a line such as > [!NOTE].
const Alert* quoteAlert(const QTextBlock& block, bool* title = nullptr);
// Text size in unzoomed pixels.
double textSize(const QTextBlock& block);
} // namespace md

// Facts about a line that its text does not show. They move with the line.
struct LineData final : QTextBlockUserData
{
	std::optional<LineEnding> ending;
	bool folded = false;
	// Spelling mistakes in this text, found in this round.
	QString checked;
	int spellingRound = 0;
	SpellChecker::Ranges mistakes;
};

struct ImageSettings
{
	QString folder = "assets";
	bool copy = false;
};

enum class TableOp
{
	AddRow,
	AddRowBefore,
	RemoveRow,
	AddColumn,
	AddColumnBefore,
	RemoveColumn,
	Left,
	Center,
	Right,
	Up,
	Down,
	ShiftLeft,
	ShiftRight
};

class EditorTools;

class Editor final : public QTextEdit
{
	Q_OBJECT
	friend class EditorTools;

  public:
	static constexpr int maxTableRows = 1000;
	explicit Editor(QWidget* parent);
	~Editor() override;
	void load(TextFile content, QString filename, bool sample = false);
	// "Untitled" stays English in files, as do the exports.
	QString name() const;
	// The name in the language of the window.
	QString title() const;
	// The text as typed. toPlainText turns nonbreaking spaces into spaces.
	QString source() const;
	// The current text with the encoding and line endings it will be saved in.
	TextFile file() const;
	void setEndings(const QHash<int, LineEnding>& endings);
	// Changes only what differs, as one step that can be undone.
	// Joined, it is part of the step before it.
	void replaceSource(const QString& text, bool joined = false);
	void apply(Theme theme, double scale);
	void view(bool source, bool focus, bool centered);
	void wrap(const QString& before, const QString& after);
	void prefix(const QString& marker);
	void indent(bool out);
	void insertBlock(const QString& text);
	void insertImage(const QString& filename);
	// Links an image file, or copies it beside the note first.
	void dropImage(const QString& filename);
	// Writes the images of an untitled note beside its new file.
	bool storePending(const QString& note);
	inline static ImageSettings images;
	static void setSpelling(std::shared_ptr<SpellChecker> checker);
	SpellChecker::Ranges mistakes(const QTextBlock& block) const;
	void addCorrections(QMenu& menu, const QTextCursor& place);
	// Images of a note without a folder, by relative path.
	QHash<QString, QByteArray> pending;
	void insertTable(int rows, int cols);
	void insertFootnote();
	void editTable(TableOp operation);
	void toggleTask();
	void jump(int position);
	// One step of these always changes the text. Steps that hold only the
	// indents and spaces of an edit go along with it.
	void undo() { travel(true); }
	void redo() { travel(false); }
	void copyStyled(bool asCode);
	void copyRich();
	void copyPlain();
	// CSS from the user, added to styled exports.
	inline static QString exportStyle;
	void paintNumbers(QWidget& gutter) const;
	void updateContents(const QList<Heading>& items);
	QList<Heading> contents;
	void pasteRich();
	void pasteText(QString text);
	void clearStyle();
	void revealCursor();
	QImage picture(const QString& token) const;
	int pictureHeight(const QImage& image) const;
	// The image on a line of its own, and where the line shows its picture.
	std::optional<md::ImageLine> image(const QString& line) const;
	QRectF pictureBox(const QString& line, const QImage& picture) const;
	// Tools for images and diagrams.
	QPointer<MediaTools> media;
	QString html(bool styled, const ExportJob& job = {}) const;
	void preparePrint(PrintDocument& doc,
					  bool includeCharts = true,
					  const ExportJob& job = {}) const;
	// Title of exported documents, instead of the file name.
	QString exportTitle;
	bool diagramsPending() const;
	// Draws the diagrams for paper too, when they look different here.
	void requestExportDiagrams();
	int diagramHeight(const QTextBlock& block) const;
	QString path;
	QString draftName;
	TextFile saved;
	bool example = false;
	// Opened for a quick look. The next one takes its tab.
	bool preview = false;
	// Where a note that has no file yet was asked for.
	QString intended;
	// Scroll position from the last session until the page is shown, or -1.
	int wantedScroll = -1;
	const QString id = QUuid::createUuid().toString(QUuid::Id128);
	enum class Disk
	{
		Same,
		Changed,
		Missing
	};
	Disk disk = Disk::Same;
	// Size and time of the file when it was last read or written.
	std::pair<qint64, QDateTime> stamp;
	// Revision of the document in the last recovery copy, or -1.
	int rescued = -1;
	Theme colors = themes().first();
	// Size of text and marks: the zoom of the window times the chosen text
	// size.
	double zoom = 1;
	double pageZoom = 1;
	// Text size of code in pixels.
	double codeSize() const;
	// Size of an invisible letter that makes a line this high.
	double strut(double height) const;
	bool raw = false;
	bool focusLine = false;
	bool typewriter = false;
	// Whether the title of an alert covers the text of this block.
	bool alertTitled(const QTextBlock& block) const;
	bool active(const QTextBlock& block) const;
	bool gridRow(const QTextBlock& block) const;
	int paperWidth() const;
	qreal rowHeight(const QTextBlock& block) const;
	md::Space lineSpace(const QTextBlock& block) const;
	void queueIndent(const QTextBlock& block);
	// Whether the cursor is in the formula that has this line.
	bool editedFormula(const QTextBlock& block) const;
	int frontLines = 0;
	// Whether a line shows an HTML block instead of its source.
	bool htmlAnchor(const QTextBlock& block) const;
	QHash<QString, QString> references;
	// Tokens of a line. Markup that goes on in the next line is split there.
	const QList<md::InlineToken>& inlineTokens(const QTextBlock& block) const;
	void forgetInline();
	// First or last line of the paragraph around a line.
	QTextBlock paragraphEdge(QTextBlock block, bool down) const;
	bool sharesParagraph(const QTextBlock& block) const;
	bool indentedCode(const QTextBlock& block) const;
	// Tokens that are painted instead of their source.
	QList<md::InlineToken> pictograms(const QTextBlock& block) const;
	bool drawn(const md::InlineToken& token) const;
	QSizeF imageSize(const md::InlineToken& token) const;
	qreal pictogramWidth(const md::InlineToken& token, double size) const;
	// The image that takes up a whole line, or an empty string.
	QString imageAddress(const QString& line) const;
	void toggleFold();
	void foldAll(bool fold);
	QList<int> foldedLines() const;
	void setFoldedLines(const QList<int>& lines);
	// Commands for whole blocks, in editing.cpp.
	enum class BlockOp
	{
		Duplicate,
		SpaceBefore,
		SpaceAfter,
		Remove,
		Up,
		Down
	};
	enum class CopyKind
	{
		Markdown,
		Html,
		Rich
	};
	void editBlock(BlockOp operation);
	void turnInto(md::Form form, int level = 1);
	void copyBlock(CopyKind kind);
	void toggleLoose();
	void makeHeading(int level);
	void shiftHeading(int step);
	void makeList(md::Form form);
	void insertHtml();
	void insertFrontMatter();
	void trimCode();
	void setColor(const QString& property, const QString& value);
	void insertLinkMarkup(bool image);
	void showEmojiPicker();
	void moveTableRow(int from, int to);
	void moveTableColumn(int from, int to);
	bool lookUp();
  signals:
	void contextMenu(QMenu* menu);
	void blockMenu(QPoint position);
	void tableWanted();
	void linkRequested(QUrl link);
	void fileDropped(QString path);
	void problem(QString message);
	void tableMenu(QPoint position);

  protected:
	QMimeData* createMimeDataFromSelection() const override;
	void resizeEvent(QResizeEvent* event) override;
	void paintEvent(QPaintEvent* event) override;
	void keyPressEvent(QKeyEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void contextMenuEvent(QContextMenuEvent* event) override;
	void insertFromMimeData(const QMimeData* content) override;
	bool canInsertFromMimeData(const QMimeData* content) const override;

  private:
	friend class MediaTools;
	std::optional<QString> storeImage(const QByteArray& bytes,
									  const QString& name);
	void placeImage(const QString& relative, const QString& label);
	bool pasteImage(const QMimeData& content);
	QString embedded(const QString& token) const;
	void updatePage();
	void followPreferences();
	int numberSpace() const;
	bool mirrored(const QTextBlock& block) const;
	void fitPage();
	void syncIndents();
	void travel(bool back);
	void refreshFormats();
	struct Look
	{
		QString theme;
		double zoom;
		bool raw;
		int width, height;
		bool operator==(const Look&) const = default;
	};
	Look look{};
	QTextBlock blockAt(qreal y) const;
	QPoint snapped(QPointF point) const;
	QMouseEvent snapped(const QMouseEvent& event) const;
	qreal markerLeft(const QTextBlock& block) const;
	void moved();
	void newline();
	void paintPanels(QPainter& painter) const;
	void paintBlock(QPainter& painter, const QTextBlock& block, QRectF rect);
	void paintTableRow(QPainter& painter, const QTextBlock& block) const;
	QRectF rowRect(const QTextBlock& block) const;
	std::optional<int> tablePosition(QPoint point) const;
	std::optional<int> cellLineStep(int step) const;
	void placeCellCursor();
	bool tableKey(QKeyEvent* event);
	void scanDiagrams();
	void scanStructure(const QString& text);
	void layoutFolds();
	void revealFolded();
	bool foldAt(QPointF point);
	void paintMistakes(QPainter& painter,
					   const QTextBlock& block,
					   QRectF rect) const;
	inline static std::shared_ptr<SpellChecker> speller;
	inline static int spellingRound = 1;
	void paintHeading(QPainter& painter, const QTextBlock& block, QRectF rect);
	bool followLink(const QTextCursor& cursor);
	bool pairable(const QTextBlock& block) const;
	// Whether the cursor is in inline code or a formula.
	bool inVerbatim() const;
	bool pairKey(QChar typed);
	bool wrapSelection(QChar typed);
	bool unpair();
	bool dropPair(QChar typed);
	bool linkSelection(const QMimeData& content);
	QString itemBreak(const QTextBlock& block) const;
	void apply(const std::optional<md::Revision>& revision,
			   bool joined = false);
	// Where the cursor is drawn at a position, also in a table.
	QRectF caretRect(int position) const;
	struct TablePlace
	{
		QRectF cell;
		// Rows count from the header at 0. The line of dashes is 1.
		int row = 0, column = 0, rows = 0, columns = 0;
		QTextBlock first;
	};
	std::optional<TablePlace> tablePlace(QPoint point) const;
	void layoutDiagrams(bool force = false);
	const DiagramPicture* drawing(const QString& source) const;
	// What a picture needs behind it to be readable on this paper.
	QColor diagramCard(const DiagramPicture& picture) const;
	bool paintDiagram(QPainter& painter,
					  const QTextBlock& block,
					  const QRectF& rect) const;
	std::shared_ptr<const math::Formula> formula(
	  const md::Diagram& chart) const;
	double formulaUnit(const math::Formula& drawn) const;
	// HTML blocks as they look, in htmlview.cpp. Nothing for a block that
	// should show its source.
	const QTextDocument* htmlView(const md::Diagram& block) const;
	int htmlHeight(const md::Diagram& block) const;
	void paintHtml(QPainter& painter,
				   const md::Diagram& block,
				   QRectF rect) const;
	bool followHtmlLink(QPointF point);
	void followMarkdown();
	void paintOuterMarks(QPainter& painter,
						 const QTextBlock& block,
						 const QRegularExpressionMatch& item,
						 QRectF rect) const;
	bool shiftListItem(bool out);
	bool closeBlock(QTextCursor& cursor);
	QString formulaImage(const QString& tex,
						 bool display,
						 PrintDocument& print) const;
	QString diagramHtml(const QString& source,
						PrintDocument* print = nullptr) const;
	void requestDiagrams(bool forExport = false);
	void syncDiagramTheme();
	// The colors of diagrams in this window.
	QString diagramTheme;
	Mermaid mermaid;
	Plantuml plantuml;
	QTimer scan, renderDelay;
	QList<md::Diagram> diagrams;
	QHash<int, int> diagramAnchors;
	int openFormula = -1;
	QList<int> quotes;
	mutable QHash<QString, std::shared_ptr<QTextDocument>> htmlViews;
	mutable QString htmlLook;
	QList<QTextBlock> folded;
	QList<QTextBlock> unaligned;
	QPointer<Highlighter> syntax;
	QPointer<EditorTools> tools;
	struct Paragraph
	{
		int revision = -1, first = 0;
		QList<QList<md::InlineToken>> lines;
		// Lines of a paragraph that is too long to read as a whole.
		int longFirst = 0, longLast = -1;
	};
	mutable Paragraph paragraph;
	// The line the caret was in. A block would dangle when its line goes away.
	QTextCursor last;
	mutable QHash<QString, QImage> pictures;
	mutable qsizetype cacheSize = 0;
	QMargins padding;
	QPointer<QWidget> numbers;
	Qt::LayoutDirection usualDirection = Qt::LeftToRight;
	int hovered = -1;
	int folds = 0;
	bool adjusting = false;
	bool aligning = false;
	bool travelling = false;
	int cleanSteps = 0;
	bool selectingCell = false;
};

class Syntax final : public Highlighter
{
  public:
	explicit Syntax(Editor* editor);

  protected:
	void highlightBlock(const QString& line) override;
	void begin() override;
	QTextBlock reach(const QTextBlock& block, bool down) const override;

  private:
	QPointer<Editor> editor;
};
