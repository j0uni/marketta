#include "viewer.h"
#include "fileui.h"
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMessageBox>
#include <QPainter>
#include <QRegularExpression>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <cmath>
#include <utility>

namespace
{
constexpr double minScale = 0.05, maxScale = 32, zoomStep = 1.25;
constexpr double margin = 24;
} // namespace

PictureView::PictureView(QWidget* parent, QImage image, double density)
  : QWidget(parent)
  , picture(std::move(image))
  , natural(QSizeF(picture.size()) / qMax(0.1, density))
  , middle(natural.width() / 2, natural.height() / 2)
{
	setMinimumSize(200, 120);
	setCursor(Qt::OpenHandCursor);
	setAccessibleName(tr("Picture"));
}
double PictureView::fitScale() const
{
	if (natural.isEmpty())
		return 1;
	const auto across = (width() - 2 * margin) / natural.width();
	const auto down = (height() - 2 * margin) / natural.height();
	// A small picture stays sharp at its own size.
	return qBound(minScale, qMin(1.0, qMin(across, down)), maxScale);
}
void PictureView::fit()
{
	fitted = true;
	factor = fitScale();
	settle();
}
void PictureView::settle()
{
	// Keep some of the picture in sight. A side that fits stays in the middle.
	const auto keep = [](double value, double length, double shown)
	{
		const auto half = shown / 2;
		return length <= shown ? length / 2 : qBound(half, value, length - half);
	};
	middle = { keep(middle.x(), natural.width(), (width() - 2 * margin) / factor),
			   keep(
				 middle.y(), natural.height(), (height() - 2 * margin) / factor) };
	update();
	emit scaled();
}
void PictureView::setScale(double wanted, QPointF anchor)
{
	const auto next = qBound(minScale, wanted, maxScale);
	// The point below the anchor stays where it is.
	const auto offset = anchor - QRectF(rect()).center();
	middle += offset / factor - offset / next;
	factor = next;
	fitted = false;
	settle();
}
void PictureView::step(int direction)
{
	setScale(factor * std::pow(zoomStep, direction), QRectF(rect()).center());
}
void PictureView::pan(QPointF distance)
{
	middle += distance / factor;
	settle();
}
QRectF PictureView::pictureRect() const
{
	const auto corner = QRectF(rect()).center() - middle * factor;
	return { corner, natural * factor };
}
void PictureView::paintEvent(QPaintEvent*)
{
	QPainter painter(this);
	const auto box = pictureRect();
	if (card.isValid())
	{
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(card);
		painter.drawRoundedRect(box.adjusted(-10, -10, 10, 10), 6, 6);
	}
	// Show the pixels themselves when they are large.
	painter.setRenderHint(QPainter::SmoothPixmapTransform, factor < 4);
	painter.drawImage(box, picture);
}
void PictureView::resizeEvent(QResizeEvent* event)
{
	QWidget::resizeEvent(event);
	if (fitted)
		factor = fitScale();
	settle();
}
void PictureView::wheelEvent(QWheelEvent* event)
{
	// Trackpads send many small steps.
	const auto turns = event->angleDelta().y() / 120.0;
	if (turns != 0)
		setScale(factor * std::pow(zoomStep, turns), event->position());
	event->accept();
}
void PictureView::mousePressEvent(QMouseEvent* event)
{
	if (event->button() != Qt::LeftButton)
		return;
	grabbed = event->position();
	setCursor(Qt::ClosedHandCursor);
}
void PictureView::mouseMoveEvent(QMouseEvent* event)
{
	if (!(event->buttons() & Qt::LeftButton))
		return;
	pan(std::exchange(grabbed, event->position()) - event->position());
}
void PictureView::mouseReleaseEvent(QMouseEvent*)
{
	setCursor(Qt::OpenHandCursor);
}

MediaViewer::MediaViewer(QWidget* parent, Content shown)
  : QDialog(parent)
  , content(std::move(shown))
{
	setAttribute(Qt::WA_DeleteOnClose);
	setObjectName("viewer");
	setWindowTitle(content.title.isEmpty() ? tr("Picture") : content.title);
	auto layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	pictureView = new PictureView(this, content.image, content.density);
	pictureView->card = content.card;
	layout->addWidget(pictureView, 1);
	auto bar = new QWidget(this);
	auto row = new QHBoxLayout(bar);
	row->setContentsMargins(12, 8, 12, 8);
	row->setSpacing(8);
	layout->addWidget(bar);
	const auto button = [&](const QString& text, const QString& hint, auto&& fn)
	{
		auto item = new QToolButton(bar);
		item->setText(text);
		item->setToolTip(hint);
		item->setAccessibleName(hint);
		item->setAutoRaise(true);
		// The arrow keys move the picture.
		item->setFocusPolicy(Qt::TabFocus);
		connect(item, &QToolButton::clicked, this, fn);
		row->addWidget(item);
	};
	button(QStringLiteral(u"−"),
		   tr("Zoom out (-)"),
		   [this] { pictureView->step(-1); });
	percent = new QLabel(bar);
	percent->setAlignment(Qt::AlignCenter);
	percent->setMinimumWidth(fontMetrics().horizontalAdvance("00000%"));
	row->addWidget(percent);
	button("+", tr("Zoom in (+)"), [this] { pictureView->step(1); });
	//: Button that makes the picture fit in the window
	button(
	  tr("Fit"), tr("Fit in the window (0)"), [this] { pictureView->fit(); });
	button(tr("Actual Size"),
		   tr("Actual size (1)"),
		   [this]
		   { pictureView->setScale(1, QRectF(pictureView->rect()).center()); });
	row->addStretch();
	button(tr("Copy"), tr("Copy as an image"), [this] { copy(); });
	if (content.diagram)
		button(tr("Save as PNG…"), tr("Save as PNG"), [this] { save(false); });
	if (!content.svg.isEmpty())
		button(tr("Save as SVG…"), tr("Save as SVG"), [this] { save(true); });
	const auto report = [this]
	{
		percent->setText(
		  //: Zoom of a picture in percent
		  tr("%1%").arg(qRound(pictureView->scale() * 100)));
	};
	connect(pictureView, &PictureView::scaled, this, report);
	const auto space = parent ? parent->window()->size() : QSize(1000, 750);
	resize(qMax(520, space.width() * 9 / 10), qMax(360, space.height() * 9 / 10));
	setFocus();
	report();
}
void MediaViewer::keyPressEvent(QKeyEvent* event)
{
	constexpr double distance = 60;
	if (event->matches(QKeySequence::Copy))
	{
		copy();
		return;
	}
	switch (event->key())
	{
		case Qt::Key_Plus:
		case Qt::Key_Equal:
			pictureView->step(1);
			return;
		case Qt::Key_Minus:
		case Qt::Key_Underscore:
			pictureView->step(-1);
			return;
		case Qt::Key_0:
			pictureView->fit();
			return;
		case Qt::Key_1:
			pictureView->setScale(1, QRectF(pictureView->rect()).center());
			return;
		case Qt::Key_Left:
			pictureView->pan({ -distance, 0 });
			return;
		case Qt::Key_Right:
			pictureView->pan({ distance, 0 });
			return;
		case Qt::Key_Up:
			pictureView->pan({ 0, -distance });
			return;
		case Qt::Key_Down:
			pictureView->pan({ 0, distance });
			return;
		default:
			// Escape closes the dialog.
			QDialog::keyPressEvent(event);
	}
}
static QImage onCard(const QImage& image, const QColor& card)
{
	if (!card.isValid() || !image.hasAlphaChannel())
		return image;
	QImage result(image.size(), QImage::Format_RGB32);
	result.fill(card);
	QPainter painter(&result);
	painter.drawImage(QPoint(0, 0), image);
	return result;
}
void MediaViewer::copy() const
{
	QApplication::clipboard()->setImage(onCard(content.image, content.card));
}
QByteArray MediaViewer::png() const
{
	QByteArray bytes;
	QBuffer target(&bytes);
	if (!target.open(QIODevice::WriteOnly) ||
		!onCard(content.image, content.card).save(&target, "PNG"))
		return {};
	return bytes;
}
QByteArray MediaViewer::svg() const
{
	// Without a background, the lines vanish on a page of their own color.
	static const QRegularExpression head(R"re(<svg\b[^>]*>)re");
	static const QRegularExpression size(
	  R"re(\sviewBox="([-\d.e]+)[ ,]+([-\d.e]+)[ ,]+([\d.e]+)[ ,]+([\d.e]+)")re");
	auto text = QString::fromUtf8(content.svg);
	const auto start = head.match(text);
	const auto box = size.match(start.captured());
	if (content.card.isValid() && box.hasMatch())
		text.insert(start.capturedEnd(),
					QStringLiteral(
					  "<rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" fill=\"%5\"/>")
					  .arg(box.captured(1),
						   box.captured(2),
						   box.captured(3),
						   box.captured(4),
						   content.card.name()));
	return text.toUtf8();
}
void MediaViewer::save(bool vector)
{
	const QString suffix = vector ? "svg" : "png";
	auto picker = new QFileDialog(this,
								  tr("Save Diagram"),
								  QFileInfo(content.file).absolutePath(),
								  fileFilter(suffix.toUpper(), "*." + suffix));
	picker->setAttribute(Qt::WA_DeleteOnClose);
	picker->setAcceptMode(QFileDialog::AcceptSave);
	picker->setDefaultSuffix(suffix);
	picker->selectFile(QFileInfo(content.file).fileName() + "." + suffix);
	connect(picker,
			&QFileDialog::fileSelected,
			this,
			[this, vector](const QString& path)
			{
				const auto bytes = vector ? svg() : png();
				const auto issue = writeBytes(path, bytes);
				if (bytes.isEmpty() || issue)
					QMessageBox::warning(
					  this,
					  tr("Save Diagram"),
					  issue ? issue->reason
							: tr("The picture could not be saved."));
			});
	picker->open();
}
