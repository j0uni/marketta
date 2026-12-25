#include "art.h"
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <cmath>

QIcon symbol(Icon shape, QColor color)
{
	QPixmap pix(48, 48);
	pix.fill(Qt::transparent);
	QPainter p(&pix);
	p.setRenderHint(QPainter::Antialiasing);
	p.scale(2, 2);
	p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	auto line = [&p](QPolygonF points) { p.drawPolyline(points); };
	switch (shape)
	{
		case Icon::Side:
			p.drawRoundedRect(QRectF(2, 4, 20, 16), 2.6, 2.6);
			p.drawLine(9, 4, 9, 20);
			break;
		case Icon::Source:
			line({ { 7, 7 }, { 2, 12 }, { 7, 17 } });
			line({ { 17, 7 }, { 22, 12 }, { 17, 17 } });
			p.drawLine(14, 4, 10, 20);
			break;
		case Icon::New:
			line({ { 11, 4 },
				   { 5, 4 },
				   { 3, 6 },
				   { 3, 19 },
				   { 5, 21 },
				   { 18, 21 },
				   { 20, 19 },
				   { 20, 13 } });
			line({ { 9, 15 },
				   { 10, 11 },
				   { 19, 2 },
				   { 22, 5 },
				   { 13, 14 },
				   { 9, 15 } });
			break;
		case Icon::Search:
			p.drawEllipse(QRectF(3, 3, 13, 13));
			p.drawLine(14, 14, 21, 21);
			break;
		case Icon::More:
			p.setBrush(color);
			for (int x : { 4, 12, 20 })
				p.drawEllipse(QPointF(x, 12), 1.0, 1.0);
			break;
		case Icon::Folder:
			line({ { 2, 6 },
				   { 3, 4 },
				   { 9, 4 },
				   { 11, 7 },
				   { 21, 7 },
				   { 22, 8 },
				   { 22, 19 },
				   { 21, 20 },
				   { 3, 20 },
				   { 2, 19 },
				   { 2, 6 } });
			p.drawLine(3, 10, 21, 10);
			break;
		case Icon::Plus:
			p.drawLine(5, 12, 19, 12);
			p.drawLine(12, 5, 12, 19);
			break;
		case Icon::Down:
			line({ { 5, 9 }, { 12, 16 }, { 19, 9 } });
			break;
		case Icon::Up:
			line({ { 5, 15 }, { 12, 8 }, { 19, 15 } });
			break;
		case Icon::Page:
			line({ { 6, 2 },
				   { 14, 2 },
				   { 20, 8 },
				   { 20, 22 },
				   { 5, 22 },
				   { 5, 2 },
				   { 6, 2 } });
			line({ { 14, 2 }, { 14, 8 }, { 20, 8 } });
			p.drawLine(9, 12, 16, 12);
			p.drawLine(9, 16, 15, 16);
			break;
		case Icon::Close:
			p.drawLine(6, 6, 18, 18);
			p.drawLine(6, 18, 18, 6);
			break;
		case Icon::Tree:
			line({ { 4, 3 }, { 4, 17 }, { 10, 17 } });
			p.drawLine(4, 7, 10, 7);
			p.drawRoundedRect(QRectF(10, 4, 10, 6), 1, 1);
			p.drawRoundedRect(QRectF(10, 14, 10, 6), 1, 1);
			break;
		case Icon::List:
		case Icon::Outline:
			for (int y : { 5, 12, 19 })
			{
				p.drawLine(4, y, 5, y);
				p.drawLine(9, y, 21, y);
			}
			break;
		case Icon::Settings:
			for (int y : { 6, 12, 18 })
			{
				p.drawLine(3, y, 21, y);
				p.setBrush(color);
				p.drawEllipse(QPoint(y == 12 ? 15 : 9, y), 2, 2);
			}
			break;
		case Icon::Back:
			line({ { 15, 4 }, { 7, 12 }, { 15, 20 } });
			break;
		case Icon::Forward:
			line({ { 9, 4 }, { 17, 12 }, { 9, 20 } });
			break;
		case Icon::Check:
			line({ { 3, 12 }, { 9, 18 }, { 21, 5 } });
			break;
		case Icon::Moon:
			line({ { 15, 3 },
				   { 9, 4 },
				   { 5, 8 },
				   { 4, 14 },
				   { 7, 19 },
				   { 13, 21 },
				   { 19, 18 },
				   { 21, 14 },
				   { 15, 14 },
				   { 11, 8 },
				   { 15, 3 } });
			break;
	}
	p.end();
	pix.setDevicePixelRatio(2);
	QIcon result(pix);
	result.addPixmap(pix, QIcon::Normal, QIcon::On);
	return result;
}

QImage localPicture(const QString& path)
{
	const QFileInfo file(path);
	if (!file.isFile() || file.size() > 32 * 1024 * 1024)
		return {};
	QImageReader reader(path);
	reader.setAutoTransform(true);
	const QSize size = reader.size();
	if (!size.isValid() || qint64(size.width()) * size.height() > 48000000)
		return {};
	if (size.width() > 2400 || size.height() > 2400)
		reader.setScaledSize(size.scaled(2400, 2400, Qt::KeepAspectRatio));
	return reader.read();
}

// Original sample illustration. All forms use the same 1000 by 240 coordinate
// space.
QImage coastline()
{
	QImage result(2000, 480, QImage::Format_RGB32);
	QPainter p(&result);
	p.scale(2, 2);
	p.setRenderHint(QPainter::Antialiasing);
	QLinearGradient sky(0, 0, 0, 145);
	sky.setColorAt(0, 0xaccbd2);
	sky.setColorAt(.65, 0xf6d9bb);
	sky.setColorAt(1, 0xffd5a5);
	p.fillRect(0, 0, 1000, 240, sky);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0xfff0be));
	p.drawEllipse(QPointF(663, 92), 37, 37);
	auto shape = [&p](QRgb fill, QPolygonF pts)
	{
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(fill));
		p.drawPolygon(pts);
	};
	shape(0xf4e4cb,
		  { { 60, 55 },
			{ 156, 52 },
			{ 178, 45 },
			{ 221, 47 },
			{ 241, 51 },
			{ 345, 56 },
			{ 156, 57 } });
	shape(0xf7e4c9,
		  { { 716, 70 },
			{ 791, 64 },
			{ 819, 55 },
			{ 851, 57 },
			{ 872, 66 },
			{ 944, 71 } });
	shape(0x9db6b6,
		  { { 0, 51 },
			{ 125, 83 },
			{ 187, 74 },
			{ 239, 89 },
			{ 283, 79 },
			{ 370, 97 },
			{ 401, 98 },
			{ 458, 114 },
			{ 540, 123 },
			{ 580, 135 },
			{ 0, 142 } });
	shape(0x809fa3,
		  { { 1000, 75 },
			{ 923, 98 },
			{ 901, 98 },
			{ 879, 104 },
			{ 818, 109 },
			{ 792, 120 },
			{ 733, 133 },
			{ 1000, 137 } });
	shape(0x618995,
		  { { 0, 64 },
			{ 130, 72 },
			{ 181, 96 },
			{ 212, 98 },
			{ 244, 105 },
			{ 315, 99 },
			{ 335, 108 },
			{ 376, 114 },
			{ 397, 125 },
			{ 478, 137 },
			{ 0, 149 } });
	QLinearGradient ocean(0, 130, 0, 240);
	ocean.setColorAt(0, 0xb1cdd0);
	ocean.setColorAt(1, 0x4c8792);
	p.fillRect(0, 132, 1000, 108, ocean);
	QRandomGenerator random(451);
	for (int i = 0; i < 180; ++i)
	{
		const auto x = random.bounded(1000), y = 132 + random.bounded(108);
		p.fillRect(
		  QRectF(x, y, random.bounded(70) + 3, .6 + random.generateDouble()),
		  QColor(245, 245, 219, 75));
	}
	for (int i = 0; i < 44; ++i)
	{
		const auto spread = 6 + i;
		p.fillRect(QRectF(663 - spread + random.bounded(spread),
						  132 + i * 2.35,
						  8 + random.bounded(2 * spread),
						  1.2),
				   QColor(255, 230, 184, 158));
	}
	shape(0x416e77,
		  { { 0, 83 },
			{ 121, 103 },
			{ 190, 120 },
			{ 248, 126 },
			{ 259, 135 },
			{ 325, 143 },
			{ 348, 153 },
			{ 0, 154 } });
	shape(0x446972,
		  { { 1000, 92 },
			{ 938, 107 },
			{ 858, 119 },
			{ 834, 131 },
			{ 804, 138 },
			{ 784, 146 },
			{ 1000, 149 } });
	shape(0x284e59,
		  { { 1000, 85 },
			{ 946, 99 },
			{ 900, 107 },
			{ 867, 120 },
			{ 838, 124 },
			{ 814, 144 },
			{ 790, 151 },
			{ 764, 161 },
			{ 740, 172 },
			{ 1000, 176 } });
	shape(0x224650,
		  { { 0, 97 },
			{ 83, 106 },
			{ 148, 119 },
			{ 230, 132 },
			{ 292, 153 },
			{ 389, 170 },
			{ 400, 187 },
			{ 443, 197 },
			{ 475, 213 },
			{ 531, 241 },
			{ 0, 241 } });
	shape(0x678879,
		  { { 0, 97 },
			{ 142, 114 },
			{ 199, 127 },
			{ 260, 128 },
			{ 310, 146 },
			{ 365, 157 },
			{ 392, 172 },
			{ 332, 163 },
			{ 275, 161 },
			{ 221, 146 },
			{ 0, 128 } });
	shape(0x173744,
		  { { 0, 108 },
			{ 70, 128 },
			{ 94, 144 },
			{ 148, 146 },
			{ 203, 159 },
			{ 251, 164 },
			{ 308, 185 },
			{ 324, 215 },
			{ 362, 223 },
			{ 380, 240 },
			{ 0, 240 } });
	shape(0x102e3a,
		  { { 1000, 155 },
			{ 962, 165 },
			{ 926, 182 },
			{ 918, 199 },
			{ 862, 211 },
			{ 816, 216 },
			{ 767, 240 },
			{ 1000, 240 } });
	auto tree = [&p](int x, int y, int h, QRgb ink)
	{
		p.setPen(Qt::NoPen);
		p.setBrush(QColor(ink));
		p.fillRect(QRectF(x - h * .018, y - h, h * .036, h), QColor(ink));
		for (int i = 0; i < 5; ++i)
		{
			const auto t = y - h + i * .14 * h;
			const auto w = h * (.06 + i * .022);
			p.drawPolygon(QPolygonF{ { qreal(x), t },
									 { x - w, t + h * .29 },
									 { qreal(x), t + h * .26 },
									 { x + w, t + h * .29 } });
		}
	};
	for (int i = 0; i < 36; ++i)
	{
		const auto x = random.bounded(187);
		tree(x, 107 + x / 6, 15 + random.bounded(48), 0x25525a);
	}
	for (int i = 0; i < 24; ++i)
	{
		const auto x = random.bounded(116);
		tree(1000 - x, 102 + x / 4, 13 + random.bounded(42), 0x254751);
	}
	for (int i = 0; i < 20; ++i)
	{
		const auto x = random.bounded(180);
		tree(x, 184 + x / 3, 55 + random.bounded(110), 0x112f39);
	}
	for (int i = 0; i < 15; ++i)
	{
		const auto x = random.bounded(92);
		tree(1000 - x, 207 + x / 3, 40 + random.bounded(85), 0x102e3a);
	}
	shape(0xffedce, { { 292, 86 }, { 305, 86 }, { 309, 143 }, { 288, 143 } });
	shape(0xee8a59, { { 290, 108 }, { 306, 108 }, { 307, 120 }, { 289, 120 } });
	p.fillRect(291, 76, 15, 11, QColor(0x253d43));
	p.fillRect(294, 78, 9, 8, QColor(0xffdb94));
	p.fillRect(288, 87, 21, 3, QColor(0x253d43));
	shape(0xbf5940, { { 288, 76 }, { 299, 67 }, { 309, 76 } });
	p.fillRect(296, 131, 5, 12, QColor(0x253d43));
	p.setPen(QPen(QColor(0x354e53), 1.7, Qt::SolidLine, Qt::RoundCap));
	for (auto at :
		 QPolygonF{ { 476, 58 }, { 507, 43 }, { 518, 70 }, { 544, 56 } })
	{
		QPainterPath path(at - QPointF(9, 3));
		path.quadTo(at - QPointF(2, 4), at + QPointF(0, 2));
		path.quadTo(at + QPointF(3, -4), at + QPointF(9, -3));
		p.drawPath(path);
	}
	p.end();
	return result;
}
