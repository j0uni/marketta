#pragma once
#include "imageline.h"
#include "uploader.h"
#include <QHash>
#include <QPointer>
#include <QTextCursor>
#include <QTextBlock>
#include <QTimer>
#include <QToolButton>
#include <QWidget>
#include <functional>
#include <optional>

class Editor;
class MediaViewer;
class QMenu;
class QMouseEvent;
class QProgressDialog;
class QRubberBand;
class QDialog;

// Drags one side of an image.
class ResizeHandle final : public QWidget
{
	Q_OBJECT
  public:
	ResizeHandle(QWidget* parent, bool atRight);
	QColor color;
	const bool right;

  signals:
	void dragged(int distance);
	void released(int distance);
	void canceled();

  protected:
	void paintEvent(QPaintEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;

  private:
	std::optional<int> start;
};

// The toolbar and handles above images and diagrams, and their commands.
class MediaTools final : public QObject
{
	Q_OBJECT
  public:
	enum class Op
	{
		View,
		Edit,
		Inline,
		Left,
		Center,
		Right,
		Upload,
		Remove
	};
	struct Target
	{
		QTextBlock block;
		// Index in the diagrams of the editor, or -1 for an image.
		int diagram = -1;
		QRectF box;
	};
	explicit MediaTools(Editor& editor);
	// The drawn image or diagram at a point of the viewport.
	std::optional<Target> at(QPointF point) const;
	std::optional<Target> atCursor() const;
	// For the image or diagram on the line of the cursor.
	void run(Op op);
	void run(Op op, const Target& target);
	void addActions(QMenu& menu, const Target& target);
	// Both return false when the user did not choose to upload images.
	bool uploadDropped(const QString& file);
	bool uploadPasted(const QByteArray& bytes, const QString& name);
	void reload();
	void hide();
	Uploader uploader;

  protected:
	bool eventFilter(QObject* object, QEvent* event) override;

  private:
	void build();
	void show(const Target& target);
	void hover(QPointF point);
	void setLine(QTextBlock block, const QString& text);
	void view(const Target& target);
	void edit(const Target& target);
	void remove(const Target& target);
	void upload(const Target& target);
	void insertAt(QTextCursor place, const QString& link);
	int draggedWidth(int distance) const;
	// The link address for a file, relative where the note allows it.
	QString addressOf(const QString& file) const;
	QString fileOf(const QString& address) const;
	Editor& e;
	std::optional<Target> shown;
	QPointer<QWidget> bar;
	QPointer<ResizeHandle> left, right;
	QPointer<QRubberBand> band;
	QHash<Op, QPointer<QToolButton>> buttons;
	QPointer<QProgressDialog> progress;
	QTimer leave, refresh;
};
