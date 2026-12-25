#pragma once
#include <QString>

namespace md
{
// Turns the languages of diagram fences into what the renderers understand.
struct DiagramSource
{
	// The language in lower case, or empty when the fence is no diagram.
	QString kind;
	// Mermaid text, or a source marked for a PlantUML server. Two fences that
	// draw the same picture have the same source.
	QString source;
	// Why there is no picture. The fence then shows its source.
	QString error;
};
QString diagramKind(QStringView info);
DiagramSource diagramSource(QStringView info, const QString& text);
// The name of a language for messages.
QString diagramName(QStringView kind);

// flowchart.js and js-sequence-diagrams. Fills error for anything that the
// result would not show, because a wrong picture is worse than none.
DiagramSource translateFlowchart(const QString& text);
DiagramSource translateSequence(const QString& text);

// Whether the renderer needs Vega-Lite for this source.
bool isVegaLite(const QString& source);
// Text that only a PlantUML server can draw, or nothing for other sources.
QString plantumlText(const QString& source);
// Raw deflate in the alphabet of PlantUML.
QString plantumlEncoded(const QString& text);
} // namespace md
