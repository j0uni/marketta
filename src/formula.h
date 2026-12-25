#pragma once
#include <QColor>
#include <QList>
#include <QPainterPath>
#include <QString>
#include <memory>

class QPainter;

// Typesets TeX math as outlines, without a browser.
namespace math
{
// Lengths are in thousandths of the font size. The origin is the left end of
// the baseline and y grows downwards.
inline constexpr double em = 1000;
struct Layer
{
	QPainterPath path;
	// An invalid color stands for the color of the text around the formula.
	QColor color;
};
struct Formula
{
	// From back to front.
	QList<Layer> layers;
	double width = 0;
	double ascent = 0;
	double descent = 0;
	// Names what is not supported. The other members are then empty.
	QString error;
};
std::shared_ptr<const Formula> typeset(const QString& tex, bool display);
// Paints with the baseline starting at the origin. The scale is in pixels
// for each unit, and ink colors everything that has no color of its own.
void draw(QPainter& painter,
		  const Formula& formula,
		  const QPointF& origin,
		  double scale,
		  const QColor& ink);
QString svg(const Formula& formula, const QString& tex);
} // namespace math
