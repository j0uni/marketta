#pragma once
#include "mermaid.h"
#include "model.h"
#include <QDialog>
#include <QLabel>
#include <QPointer>

// Shows one picture with zoom and panning.
class PictureView final : public QWidget
{
	Q_OBJECT
  public:
	PictureView(QWidget* parent, QImage image, double density);
	// Points on screen for each point of the picture.
	[[nodiscard]] double scale() const { return factor; }
	[[nodiscard]] QPointF center() const { return middle; }
	void fit();
	void setScale(double wanted, QPointF anchor);
	void step(int direction);
	void pan(QPointF distance);
	[[nodiscard]] QRectF pictureRect() const;
	QColor card;

  signals:
	void scaled();

  protected:
	void paintEvent(QPaintEvent* event) override;
	void resizeEvent(QResizeEvent* event) override;
	void wheelEvent(QWheelEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseMoveEvent(QMouseEvent* event) override;
	void mouseReleaseEvent(QMouseEvent* event) override;

  private:
	[[nodiscard]] double fitScale() const;
	void settle();
	QImage picture;
	QSizeF natural;
	double factor = 1;
	bool fitted = true;
	// The point of the picture in the middle of the view.
	QPointF middle;
	QPointF grabbed;
};

class MediaViewer final : public QDialog
{
	Q_OBJECT
  public:
	struct Content
	{
		QString title;
		QImage image;
		double density = 1;
		// A diagram can be exported, as SVG when there is one.
		bool diagram = false;
		QByteArray svg{};
		// Drawn behind transparent parts.
		QColor card{};
		// Suggested place and name for exports, without a suffix.
		QString file{};
	};
	MediaViewer(QWidget* parent, Content content);
	[[nodiscard]] PictureView& view() const { return *pictureView; }
	// What Save as PNG and Save as SVG write.
	[[nodiscard]] QByteArray png() const;
	[[nodiscard]] QByteArray svg() const;
	void copy() const;

  protected:
	void keyPressEvent(QKeyEvent* event) override;

  private:
	void save(bool vector);
	Content content;
	QPointer<PictureView> pictureView;
	QPointer<QLabel> percent;
};
