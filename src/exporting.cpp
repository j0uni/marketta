// Options for exported documents, and printing with headers and footers.
#include "exporting.h"
#include "editor.h"
#include "themes.h"
#include <QAbstractTextDocumentLayout>
#include <QDate>
#include <QLocale>
#include <QPainter>
#include <QPrinter>
#include <QSettings>
#include <algorithm>

namespace
{
constexpr double cellHeight = 16, cellGap = 14;

void drawCells(QPainter& painter,
			   const QStringList& cells,
			   int count,
			   const QRectF& area,
			   const std::function<QString(const QString&)>& filled)
{
	if (!count)
		return;
	const Qt::Alignment sides[]{ Qt::AlignLeft,
								 Qt::AlignHCenter,
								 Qt::AlignRight };
	const double gap = count == 1 ? 0 : 12;
	const double width = (area.width() - gap * (count - 1)) / count;
	for (int i = 0; i < count; ++i)
	{
		const int cell = count == 1 ? 1 : i;
		const QRectF box(
		  area.left() + i * (width + gap), area.top(), width, area.height());
		const auto text = painter.fontMetrics().elidedText(
		  filled(cells.value(cell)), Qt::ElideRight, int(width));
		painter.drawText(
		  box, int(sides[cell] | Qt::AlignVCenter) | Qt::TextSingleLine, text);
	}
}
} // namespace

const QList<ExportOptions::Paper>& ExportOptions::papers()
{
	static const QList<Paper> all{
		{ "a3", "A3", QPageSize::A3 },
		{ "a4", "A4", QPageSize::A4 },
		{ "a5", "A5", QPageSize::A5 },
		{ "b5", "B5", QPageSize::B5 },
		{ "letter", QT_TR_NOOP("US Letter"), QPageSize::Letter },
		{ "legal", QT_TR_NOOP("US Legal"), QPageSize::Legal },
		{ "tabloid", QT_TR_NOOP("Tabloid"), QPageSize::Tabloid }
	};
	return all;
}
ExportOptions ExportOptions::load()
{
	const QSettings settings;
	ExportOptions result;
	visit(result,
		  [&]<typename T>(const char* key, T& value)
		  {
			  const auto stored = settings.value("export/" + QString(key));
			  if (stored.isValid() && stored.canConvert<T>())
				  value = stored.value<T>();
		  });
	result.repair();
	return result;
}
void ExportOptions::save() const
{
	QSettings settings;
	visit(*this,
		  [&](const char* key, const auto& value)
		  { settings.setValue("export/" + QString(key), value); });
}
void ExportOptions::repair()
{
	const ExportOptions usual;
	const auto within =
	  [](double& value, double low, double high, double fallback)
	{
		if (!(value >= low && value <= high))
			value = fallback;
	};
	if (paper != "custom" &&
		std::none_of(papers().cbegin(),
					 papers().cend(),
					 [&](const Paper& entry) { return entry.id == paper; }))
		paper.clear();
	within(width, 50, 1200, usual.width);
	within(height, 50, 1200, usual.height);
	within(left, 0, 1200, usual.left);
	within(top, 0, 1200, usual.top);
	within(right, 0, 1200, usual.right);
	within(bottom, 0, 1200, usual.bottom);
	if (fontSize && (fontSize < 6 || fontSize > 48))
		fontSize = 0;
	if (lineHeight != 0)
		within(lineHeight, 1, 3, 0);
	contentsDepth = qBound(1, contentsDepth, 6);
	for (auto count : { &headerCells, &footerCells })
		if (*count != 1 && *count != 3)
			*count = 0;
	header.resize(3);
	footer.resize(3);
	if (!problem().isEmpty())
	{
		paper = usual.paper;
		left = usual.left;
		top = usual.top;
		right = usual.right;
		bottom = usual.bottom;
	}
}
PdfSettings ExportOptions::page() const
{
	PdfSettings result;
	if (paper == "custom")
		result.paperMm = QSizeF(width, height);
	else
	{
		for (const auto& entry : papers())
			if (entry.id == paper)
				result.paper = entry.size;
		result.landscape = landscape;
	}
	const ExportOptions usual;
	if (left != usual.left || top != usual.top || right != usual.right ||
		bottom != usual.bottom)
		result.marginsMm = QMarginsF(left, top, right, bottom);
	return result;
}
double ExportOptions::headerSpace() const
{
	return headerCells ? cellHeight + cellGap : 0;
}
double ExportOptions::footerSpace() const
{
	return footerCells ? cellHeight + cellGap : 0;
}
QString ExportOptions::problem() const
{
	const auto settings = page();
	auto size = settings.pageSize().size(QPageSize::Point);
	if (settings.landscape)
		size.transpose();
	const auto margins = settings.marginsPt();
	const double across = size.width() - margins.left() - margins.right();
	const double down = size.height() - margins.top() - margins.bottom() -
						(headerSpace() + footerSpace()) * 72 / 96;
	if (across < 36 || down < 36)
		return tr("Reduce the margins or choose a larger page.");
	return {};
}
ExportOptions& exportOptions()
{
	static ExportOptions options;
	return options;
}
md::HtmlOptions ExportJob::markup(const QString& custom) const
{
	md::HtmlOptions result;
	result.title = title;
	result.headingNumbers = options.headingNumbers;
	result.frontMatter = options.frontMatter;
	result.contents = options.contents;
	result.contentsTitle = options.contentsTitle;
	result.contentsDepth = options.contentsDepth;
	result.css = css + custom;
	if (options.contents)
		result.css += ".toc{margin:1em 0 1.6em 0}.toc a{text-decoration:none}";
	QString text;
	if (!options.fontFamily.isEmpty())
	{
		static const QRegularExpression unsafe(R"(['"\\<>{};\r\n])");
		text += "font-family:'" + QString(options.fontFamily).remove(unsafe) +
				"',sans-serif;";
	}
	if (options.fontSize > 0)
		text += "font-size:" + QString::number(options.fontSize) + "px;";
	if (options.lineHeight > 0)
		text += "line-height:" + QString::number(options.lineHeight) + ';';
	if (!text.isEmpty())
		result.css += "body{" + text + '}';
	return result;
}
QString filledCell(const QString& cell,
				   int page,
				   int pages,
				   const QString& title)
{
	// One pass, so that a title may contain a placeholder itself.
	static const QRegularExpression placeholder(
	  R"(\{(page|pages|title|date)\})");
	QString result;
	qsizetype start = 0;
	auto it = placeholder.globalMatch(cell);
	while (it.hasNext())
	{
		const auto match = it.next();
		const auto name = match.capturedView(1);
		result +=
		  QStringView(cell).sliced(start, match.capturedStart() - start);
		if (name == u"page")
			result += QString::number(page);
		else if (name == u"pages")
			result += QString::number(pages);
		else if (name == u"title")
			result += title;
		else
			result += QLocale::system().toString(QDate::currentDate(),
												 QLocale::LongFormat);
		start = match.capturedEnd();
	}
	return (result + QStringView(cell).sliced(start)).simplified();
}
bool printNote(const Editor& page,
			   QPagedPaintDevice& device,
			   const ExportJob& job)
{
	const auto& options = job.options;
	PrintDocument doc(nullptr, &device);
	const QSizeF area = doc.pageSize();
	const QSizeF body(area.width(),
					  area.height() - options.headerSpace() -
						options.footerSpace());
	if (body.width() < 10 || body.height() < 10)
		return false;
	doc.setPageSize(body);
	page.preparePrint(doc, true, job);
	const int count = doc.pageCount();

	QList<int> order;
	const auto ranges = device.pageRanges();
	for (int i = 1; i <= count; ++i)
		if (ranges.isEmpty() || ranges.contains(i))
			order.append(i);
	if (const auto printer = dynamic_cast<QPrinter*>(&device))
	{
		if (printer->pageOrder() == QPrinter::LastPageFirst)
			std::reverse(order.begin(), order.end());
		if (const int copies = printer->copyCount();
			copies > 1 && !printer->supportsMultipleCopies())
		{
			const auto once = std::exchange(order, {});
			if (printer->collateCopies())
				for (int i = 0; i < copies; ++i)
					order.append(once);
			else
				for (const int sheet : once)
					order.append(QList<int>(copies, sheet));
		}
	}
	if (order.isEmpty())
		return false;
	QPainter painter(&device);
	if (!painter.isActive())
		return false;
	painter.scale(device.width() / area.width(),
				  device.height() / area.height());
	QFont small = doc.defaultFont();
	if (const auto first = doc.begin().begin(); !first.atEnd())
		small.setFamilies(first.fragment().charFormat().font().families());
	small.setPixelSize(12);
	bool fresh = false;
	for (const int number : std::as_const(order))
	{
		if (std::exchange(fresh, true) && !device.newPage())
			return false;
		painter.save();
		const QRectF view(
		  0, (number - 1) * body.height(), body.width(), body.height());
		painter.translate(0, options.headerSpace() - view.top());
		painter.setClipRect(view);
		QAbstractTextDocumentLayout::PaintContext context;
		context.clip = view;
		// The palette of the system may have white text.
		context.palette.setColor(QPalette::Text, Qt::black);
		doc.documentLayout()->draw(&painter, context);
		painter.restore();
		painter.setFont(small);
		painter.setPen(QColor(0x66, 0x66, 0x66));
		const auto filled = [&](const QString& cell)
		{ return filledCell(cell, number, count, job.title); };
		drawCells(painter,
				  options.header,
				  options.headerCells,
				  { 0, 0, area.width(), cellHeight },
				  filled);
		drawCells(painter,
				  options.footer,
				  options.footerCells,
				  { 0, area.height() - cellHeight, area.width(), cellHeight },
				  filled);
	}
	return painter.end();
}
