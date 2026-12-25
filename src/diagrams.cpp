#include "diagramsource.h"
#include "editor.h"
#include "preferences.h"
#include "structure.h"
#include "themes.h"
#include <QBuffer>
#include <QPainter>
#include <QUrl>
#include <algorithm>
#include <utility>

namespace
{
QString mermaidTheme(bool dark)
{
	const auto& settings = preferences();
	const auto wanted = dark ? settings.mermaidDark : settings.mermaidLight;
	if (Mermaid::themes().contains(wanted))
		return wanted;
	return dark ? "dark" : "default";
}
// What a transparent picture in this theme needs behind it.
QColor card(const QString& theme)
{
	return Mermaid::dark(theme) ? QColor(0x26, 0x28, 0x2c) : Qt::white;
}
} // namespace

void Editor::requestDiagrams(bool forExport)
{
	QStringList sources, remote;
	for (const auto& chart : std::as_const(diagrams))
	{
		if (chart.math || chart.html || !chart.error.isEmpty() ||
			chart.source.size() > Mermaid::maxLength)
			continue;
		auto& list = md::plantumlText(chart.source).isEmpty() ? sources : remote;
		list.append(chart.source);
	}
	mermaid.request(
	  sources, diagramTheme, forExport ? mermaidTheme(false) : QString{});
	plantuml.request(remote);
}
void Editor::requestExportDiagrams()
{
	// A change that is still being read asks for its pictures first.
	if (!scan.isActive() && !renderDelay.isActive() &&
		diagramTheme != mermaidTheme(false))
		requestDiagrams(true);
}
void Editor::syncDiagramTheme()
{
	const auto now = mermaidTheme(isDark(colors));
	if (std::exchange(diagramTheme, now) == now ||
		std::all_of(diagrams.cbegin(),
					diagrams.cend(),
					[](const md::Diagram& chart) { return chart.math || chart.html; }))
		return;
	requestDiagrams();
	layoutDiagrams(true);
}
bool Editor::diagramsPending() const
{
	return scan.isActive() || renderDelay.isActive() || mermaid.pending() ||
		   plantuml.pending();
}

void Editor::scanDiagrams()
{
	scan.stop();
	const auto text = toPlainText();
	scanStructure(text);
	auto next = md::diagrams(text, md::maxDiagrams);
	if (preferences().plantumlServer.trimmed().isEmpty())
		next.removeIf([](const md::Diagram& chart)
					  { return chart.kind == u"plantuml"; });
	next.append(md::formulas(text, md::maxFormulas));
	next.append(md::htmlBlocks(text, md::maxHtmlBlocks));
	if (next == diagrams)
	{
		layoutDiagrams();
		return;
	}
	diagrams = std::move(next);
	layoutDiagrams(true);
	if (std::all_of(diagrams.cbegin(),
					diagrams.cend(),
					[](const md::Diagram& chart)
					{ return chart.math || chart.html; }))
	{
		renderDelay.stop();
		requestDiagrams();
	}
	else
		renderDelay.start(120);
}

const DiagramPicture* Editor::drawing(const QString& source) const
{
	return md::plantumlText(source).isEmpty() ? mermaid.lookup(source)
											  : plantuml.lookup(source);
}
QColor Editor::diagramCard(const DiagramPicture& picture) const
{
	return Mermaid::dark(picture.theme) == isDark(colors) ? QColor{}
														  : card(picture.theme);
}

void Editor::scanStructure(const QString& text)
{
	const int front = int(md::frontMatter(text));
	const int before = std::exchange(frontLines, front);
	auto addresses = md::references(text);
	if (addresses != references)
	{
		references = std::move(addresses);
		syntax->rehighlight();
	}
	else if (front != before)
		syntax->rehighlightLines(0, qMax(front, before));
	// A line far below can turn >>> into a quote.
	if (auto now = md::quoteFences(text); now != quotes)
	{
		const auto old = std::exchange(quotes, std::move(now));
		QList<int> lines;
		for (const auto& ends : { old, quotes })
			for (qsizetype i = 0; i < ends.size(); i += 2)
				lines.append(ends.at(i));
		syntax->rehighlightBlocks(lines);
	}
}

void Editor::layoutDiagrams(bool force)
{
	// Fold only complete, successfully rendered fences. During editing, display
	// the picture below the source instead. Never replace text or touch undo.
	QHash<int, int> anchors;
	int edited = -1;
	if (!raw)
	{
		const int cursor = textCursor().blockNumber();
		for (int i = 0; i < diagrams.size(); ++i)
		{
			const auto& chart = diagrams.at(i);
			const bool inside =
			  !isReadOnly() && cursor >= chart.first && cursor <= chart.last;
			if (chart.html)
			{
				if (!inside && htmlView(chart))
					anchors.insert(chart.first, i);
				continue;
			}
			if (chart.math)
			{
				// Without a picture the lines show plain symbols.
				if (!formula(chart))
					continue;
				if (!inside)
					anchors.insert(chart.first, i);
				else
				{
					edited = i;
					if (cursor != chart.last)
						anchors.insert(chart.last, i);
				}
				continue;
			}
			const auto result = drawing(chart.source);
			if (!result && chart.error.isEmpty() &&
				chart.source.size() <= Mermaid::maxLength)
				continue;
			if (result && !result->image.isNull() && !inside)
				anchors.insert(chart.first, i);
			else if (!inside || cursor != chart.last)
				anchors.insert(chart.last, i);
		}
	}
	const int left = std::exchange(openFormula, edited);
	if (!force && anchors == diagramAnchors && left == edited)
		return;
	for (const int entry : { left, edited })
		if (entry >= 0 && entry < diagrams.size() && diagrams.at(entry).math)
			syntax->rehighlightLines(diagrams.at(entry).first,
									 diagrams.at(entry).last);
	auto old = std::exchange(diagramAnchors, anchors);
	for (auto& block : folded)
	{
		if (block.isValid())
			block.setVisible(true);
	}
	folded.clear();
	for (auto it = anchors.cbegin(); it != anchors.cend(); ++it)
	{
		const auto& chart = diagrams.at(it.value());
		if (it.key() != chart.first)
			continue;
		auto block = document()->findBlockByNumber(chart.first + 1);
		for (int i = chart.first + 1; i <= chart.last && block.isValid();
			 ++i, block = block.next())
		{
			block.setVisible(false);
			folded.append(block);
		}
	}
	// Both the old and new anchor can carry a tall, transparent fence marker.
	old.insert(anchors);
	auto lines = old.keys();
	std::sort(lines.begin(), lines.end());
	syntax->rehighlightBlocks(lines);
	if (!old.isEmpty())
	{
		document()->markContentsDirty(0, document()->characterCount());
		viewport()->update();
	}
	if (folds)
		layoutFolds();
}

std::shared_ptr<const math::Formula> Editor::formula(
  const md::Diagram& chart) const
{
	if (!chart.math)
		return nullptr;
	auto drawn = math::typeset(chart.source, true);
	return drawn->error.isEmpty() ? drawn : nullptr;
}
bool Editor::editedFormula(const QTextBlock& block) const
{
	if (openFormula < 0 || openFormula >= diagrams.size())
		return false;
	const auto& chart = diagrams.at(openFormula);
	return block.blockNumber() >= chart.first &&
		   block.blockNumber() <= chart.last;
}
QString Editor::formulaImage(const QString& tex,
							 bool display,
							 PrintDocument& print) const
{
	const auto drawn = math::typeset(tex, display);
	if (!drawn->error.isEmpty())
		return {};
	constexpr double fontSize = 16, sharpness = 4;
	const auto bounds = print.imageBounds();
	double unit = (display ? 1.2 : 1) * fontSize / math::em;
	unit = qMin(unit, bounds.width() / qMax(1.0, drawn->width));
	unit =
	  qMin(unit, bounds.height() / qMax(1.0, drawn->ascent + drawn->descent));
	// QTextDocument centers such an image on the baseline.
	const double half = qMax(drawn->ascent, drawn->descent) * unit;
	const double above = display ? drawn->ascent * unit : half;
	const double height =
	  display ? (drawn->ascent + drawn->descent) * unit : 2 * half;
	const QSize size(qMax(1, qCeil(drawn->width * unit)),
					 qMax(1, qCeil(height)));
	QImage image(size * sharpness, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	{
		QPainter painter(&image);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.scale(sharpness, sharpness);
		math::draw(painter, *drawn, { 0, above }, unit, themes().first().ink);
	}
	const auto url = "math:" + QString::number(image.cacheKey());
	print.addResource(QTextDocument::ImageResource, QUrl(url), image);
	const auto tag =
	  QStringLiteral("<img width=\"%1\" height=\"%2\" src=\"%3\"%4>")
		.arg(size.width())
		.arg(size.height())
		.arg(url,
			 display ? QString{}
					 : QStringLiteral(" style=\"vertical-align:middle\""));
	return display ? "<p align=\"center\">" + tag + "</p>\n" : tag;
}

double Editor::formulaUnit(const math::Formula& drawn) const
{
	return qMin(19 * zoom / math::em,
				qMax(1, viewport()->width() - 10) / qMax(1.0, drawn.width));
}
int Editor::diagramHeight(const QTextBlock& block) const
{
	auto entry = diagramAnchors.constFind(block.blockNumber());
	if (entry == diagramAnchors.cend())
		return 0;
	const auto& chart = diagrams.at(entry.value());
	if (chart.html)
		return htmlHeight(chart);
	if (const auto drawn = formula(chart))
	{
		const double unit = formulaUnit(*drawn);
		return qCeil((drawn->ascent + drawn->descent) * unit + 20 * zoom);
	}
	const auto result = drawing(chart.source);
	if (!result || result->image.isNull())
		return qMax(36, qRound(38 * zoom));
	const auto& picture = result->image;
	const auto size = picture.size().scaled(qMax(1, viewport()->width() - 24),
											qRound(900 * zoom),
											Qt::KeepAspectRatio);
	return qMin(qRound(picture.height() * zoom / result->density), size.height()) + 24;
}

bool Editor::paintDiagram(QPainter& painter,
						  const QTextBlock& block,
						  const QRectF& rect) const
{
	auto entry = diagramAnchors.constFind(block.blockNumber());
	if (entry == diagramAnchors.cend())
		return false;
	if (diagrams.at(entry.value()).html)
	{
		paintHtml(painter, diagrams.at(entry.value()), rect);
		return true;
	}
	if (const auto drawn = formula(diagrams.at(entry.value())))
	{
		const double unit = formulaUnit(*drawn);
		const double height = (drawn->ascent + drawn->descent) * unit;
		math::draw(painter,
				   *drawn,
				   { (rect.width() - drawn->width * unit) / 2,
					 rect.center().y() - height / 2 + drawn->ascent * unit },
				   unit,
				   colors.ink);
		return true;
	}
	const auto& chart = diagrams.at(entry.value());
	const auto result = drawing(chart.source);
	if (!result || result->image.isNull())
	{
		painter.fillRect(rect, colors.stripe);
		painter.setPen(colors.link);
		painter.setFont(colors.font(14 * zoom));
		const auto message =
		  !chart.error.isEmpty() ? chart.error
		  : result ? result->error
				   : tr("This chart is longer than 50,000 characters.");
		painter.drawText(
		  rect.adjusted(10, 0, -10, 0),
		  Qt::AlignVCenter | Qt::AlignLeft,
		  painter.fontMetrics().elidedText(md::diagramName(chart.kind) + " · " +
											 message,
										   Qt::ElideRight,
										   qMax(0, int(rect.width()) - 20)));
		return true;
	}
	const auto& image = result->image;
	const auto height =
	  qMax(1, qMin(diagramHeight(block) - 24, int(rect.height()) - 12));
	auto size = image.size().scaled(
	  qMax(1, int(rect.width()) - 16), height, Qt::KeepAspectRatio);
	QRectF box(QPointF{}, size);
	box.moveCenter(rect.center());
	if (const auto back = diagramCard(*result); back.isValid())
	{
		painter.setPen(Qt::NoPen);
		painter.setBrush(back);
		painter.drawRoundedRect(box.adjusted(-8, -6, 8, 6), 6, 6);
	}
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
	painter.drawImage(box, image);
	return true;
}

QString Editor::diagramHtml(const QString& source, PrintDocument* print) const
{
	auto result = mermaid.lookup(source, mermaidTheme(false));
	if (!result)
		result = drawing(source);
	if (!result || result->image.isNull())
		return {};
	auto image = result->image;
	auto png = result->png;
	if (Mermaid::dark(result->theme))
	{
		QImage solid(image.size(), QImage::Format_RGB32);
		solid.fill(card(result->theme));
		QPainter(&solid).drawImage(0, 0, image);
		image = solid;
		png.clear();
		QBuffer buffer(&png);
		if (!print &&
			(!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")))
			return {};
	}
	auto size = image.size() / result->density;
	QString url;
	if (print)
	{
		const auto bounds = print->imageBounds();
		if (size.width() > bounds.width() || size.height() > bounds.height())
			size.scale(bounds, Qt::KeepAspectRatio);
		url = "mermaid:" + QString::number(image.cacheKey());
		print->addResource(QTextDocument::ImageResource, QUrl(url), image);
	}
	else
	{
		url = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
	}
	return QStringLiteral(
			 "<p align=\"center\"><img class=\"mermaid\" alt=\"Mermaid diagram\" width=\"%1\" "
			 "src=\"%2\"></p>\n")
	  .arg(size.width())
	  .arg(url);
}
