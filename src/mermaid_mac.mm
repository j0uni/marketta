#include "mermaid.h"
#import <AppKit/AppKit.h>
#import <JavaScriptCore/JavaScriptCore.h>
#include <QFile>
#include <QJsonDocument>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>
#include <cstdio>

// This runs in a short-lived child. Only the bundled script is evaluated. The
// diagram is a string in a fresh JS context with no browser or native bridge.
namespace
{
int fail(const QString& message)
{
	const auto bytes = message.simplified().left(240).toUtf8();
	std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stderr);
	return EXIT_FAILURE;
}

bool safeSvg(const QString& svg)
{
	QXmlStreamReader xml(svg);
	xml.setEntityExpansionLimit(0);
	bool root = false;
	while (!xml.atEnd())
	{
		xml.readNext();
		if (xml.isDTD() || xml.isProcessingInstruction())
			return false;
		if (xml.isStartElement())
		{
			const auto tag = xml.name();
			if (!root && tag != u"svg")
				return false;
			root = true;
			if (tag == u"script" || tag == u"foreignObject" ||
				tag == u"image" || tag == u"style")
				return false;
			for (const auto& attr : xml.attributes())
			{
				const auto value = attr.value().trimmed();
				if (attr.name() == u"href" && !value.startsWith('#'))
					return false;
				if (value.contains(u"url(", Qt::CaseInsensitive) &&
					(!value.startsWith(u"url(#") || !value.endsWith(')') ||
					 value.count('(') != 1))
					return false;
			}
		}
	}
	return root && !xml.hasError();
}

NSData* rasterize(NSString* svg)
{
	const auto data = [svg dataUsingEncoding:NSUTF8StringEncoding];
	NSImage* image = [[NSImage alloc] initWithData:data];
	const auto size = image.size;
	if (!(size.width > 0 && size.height > 0 && size.width <= 16384 &&
		  size.height <= 16384))
		return nil;
	const auto scale =
	  std::min({ 2.0, 2048.0 / size.width, 2400.0 / size.height });
	const auto w = NSInteger(std::ceil(size.width * scale));
	const auto h = NSInteger(std::ceil(size.height * scale));
	NSBitmapImageRep* pixels =
	  [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
											  pixelsWide:w
											  pixelsHigh:h
										   bitsPerSample:8
										 samplesPerPixel:4
												hasAlpha:YES
												isPlanar:NO
										  colorSpaceName:NSDeviceRGBColorSpace
											 bytesPerRow:0
											bitsPerPixel:0];
	auto context = [NSGraphicsContext graphicsContextWithBitmapImageRep:pixels];
	if (!context)
		return nil;
	[NSGraphicsContext saveGraphicsState];
	[NSGraphicsContext setCurrentContext:context];
	[image drawInRect:NSMakeRect(0, 0, CGFloat(w), CGFloat(h))];
	[NSGraphicsContext restoreGraphicsState];
	return [pixels representationUsingType:NSBitmapImageFileTypePNG
								properties:@{}];
}
bool load(JSContext* js, const QString& path)
{
	QFile library(path);
	if (!library.open(QIODevice::ReadOnly))
		return false;
	[js evaluateScript:QString::fromUtf8(library.readAll()).toNSString()];
	return true;
}
bool drawMermaid(JSContext* js)
{
	if (!load(js, ":/third_party/mermaid/dist/mermaid.min.js"))
		return false;
	[js evaluateScript:@R"JS(
            mermaid.initialize({startOnLoad: false, theme: diagramTheme, deterministic: true,
                securityLevel: 'stricter', output: {cssVariables: false}, maxEdges: 500});
            mermaid.render('diagram', diagramSource).then(
                ({svg}) => { globalThis.diagramSvg = svg; },
                e => { globalThis.diagramError = (e.line ? 'Line ' + e.line + ' · ' : '') +
                    (e.shortMessage || 'Check the diagram syntax.'); });
        )JS"];
	return true;
}

// Without a canvas Vega only guesses how wide a text is.
double textWidth(NSString* text, NSString* family, double size, NSString* weight)
{
	if (!text || !(size > 0 && size < 1000))
		return 0;
	const bool bold =
	  [weight isEqualToString:@"bold"] || [weight integerValue] >= 600;
	NSFont* font = nil;
	for (NSString* part in [family componentsSeparatedByString:@","])
	{
		NSString* name = [part
		  stringByTrimmingCharactersInSet:
			[NSCharacterSet characterSetWithCharactersInString:@" \"'"]];
		font = [NSFont fontWithName:name size:size];
		if (font)
			break;
	}
	if (!font)
		font = [NSFont fontWithName:@"Helvetica" size:size];
	if (bold)
		font = [NSFontManager.sharedFontManager convertFont:font
												toHaveTrait:NSBoldFontMask];
	return font ? [text sizeWithAttributes:@{ NSFontAttributeName : font }].width
				: 0;
}
bool drawVega(JSContext* js)
{
	// Vega-Lite needs this function, which JavaScriptCore does not have.
	[js evaluateScript:@R"JS(
        globalThis.structuredClone ??= value => {
            const seen = new Map();
            const copy = v => {
                if (typeof v === 'function') throw new TypeError('A function cannot be cloned.');
                if (v === null || typeof v !== 'object') return v;
                if (seen.has(v)) return seen.get(v);
                if (v instanceof Date) return new Date(v);
                if (v instanceof RegExp) return new RegExp(v.source, v.flags);
                let r;
                if (v instanceof Map) {
                    seen.set(v, r = new Map());
                    v.forEach((x, k) => r.set(copy(k), copy(x)));
                } else if (v instanceof Set) {
                    seen.set(v, r = new Set());
                    v.forEach(x => r.add(copy(x)));
                } else {
                    seen.set(v, r = Array.isArray(v) ? [] : {});
                    for (const k of Object.keys(v)) r[k] = copy(v[k]);
                }
                return r;
            };
            return copy(value);
        };
    )JS"];
	if (!load(js, ":/third_party/vega/vega.min.js") ||
		!load(js, ":/third_party/vega/vega-lite.min.js"))
		return false;
	js[@"textWidth"] =
	  ^double(NSString* text, NSString* family, double size, NSString* weight) {
		return textWidth(text, family, size, weight);
	  };
	[js evaluateScript:@R"JS(
        (() => {
            const fail = text => { globalThis.diagramError ??= String(text); };
            // Messages about the insides of the library help nobody.
            const broken = e => fail(e instanceof TypeError || !(e && e.message)
                ? 'Check the mark, the encoding and the other parts of the chart.' : e.message);
            const external = 'External data and images are not loaded. Put the data in the chart.';
            let spec;
            try { spec = JSON.parse(diagramSource); }
            catch (e) { fail('json'); return; }
            if (spec === null || typeof spec !== 'object' || Array.isArray(spec)) {
                fail('A chart is a JSON object with a mark and an encoding.');
                return;
            }
            // Rows of data may use any names.
            const inspect = (value, key) => {
                if (value === null || typeof value !== 'object') return;
                if (key === 'data' && 'url' in value) fail(external);
                if (key === 'mark' && value.type === 'image') fail(external);
                if (key === 'sequence' &&
                    !(Math.abs((value.stop - (value.start || 0)) / (value.step || 1)) <= 100000))
                    fail('Use a sequence of at most 100,000 numbers.');
                for (const [name, inner] of Object.entries(value)) {
                    if (name === 'mark' && inner === 'image') fail(external);
                    if (name !== 'values' && name !== 'datasets') inspect(inner, name);
                }
            };
            inspect(spec, '');
            if (globalThis.diagramError) return;

            vega.textMetrics.width = (item, text) => {
                const size = item.fontSize == null ? 11 : +item.fontSize;
                const width = textWidth(text == null ? '' : String(text).trim(),
                    String(item.font || 'Helvetica'), size, String(item.fontWeight || ''));
                // Vega shortens longer text to the limit.
                return item.limit > 0 ? Math.min(width, item.limit) : width;
            };
            // A chart with a background of its own keeps the colors for light paper.
            const own = spec.background || (spec.config && spec.config.background);
            const dark = darkPaper && !own;
            const ink = dark ? '#e4e4e4' : '#333333', soft = dark ? '#c0c0c0' : '#555555';
            const line = dark ? '#8a8a8a' : '#888888', grid = dark ? '#454545' : '#dddddd';
            const config = {
                background: 'transparent', font: 'Helvetica',
                axis: {labelColor: soft, titleColor: ink, domainColor: line, tickColor: line,
                    gridColor: grid},
                legend: {labelColor: soft, titleColor: ink},
                title: {color: ink, subtitleColor: soft},
                header: {labelColor: soft, titleColor: ink},
                view: {stroke: grid}, text: {color: ink}, rule: {color: ink}, tick: {color: line}
            };
            const quiet = {
                level() { return this; }, warn() { return this; }, info() { return this; },
                debug() { return this; },
                error(...parts) { fail(parts.map(p => p && p.message || p).join(' ')); return this; }
            };
            const refuse = () => { fail(external); return Promise.reject(new Error(external)); };
            try {
                const compiled = vegaLite.compile(spec, {config, logger: quiet}).spec;
                const view = new vega.View(vega.parse(compiled), {
                    renderer: 'none', logger: quiet,
                    loader: {load: refuse, http: refuse, file: refuse, sanitize: refuse}
                });
                view.toSVG().then(svg => { globalThis.diagramSvg = svg; },
                    broken);
            } catch (e) { broken(e); }
        })();
    )JS"];
	if (js.exception && ![js[@"diagramError"] isString])
		js[@"diagramError"] = @QT_TR_NOOP("Could not draw this chart.");
	return true;
}
} // namespace

int renderMermaid()
{
	@autoreleasepool
	{
		QFile input;
		if (!input.open(stdin, QIODevice::ReadOnly))
			return fail(QT_TR_NOOP("Cannot open the local diagram renderer."));
		// The first line has the name of the theme.
		const auto theme = QString::fromUtf8(input.readLine(64)).trimmed();
		if (!Mermaid::themes().contains(theme))
			return fail(QT_TR_NOOP("Unknown diagram theme."));
		auto text = QString::fromUtf8(input.read(4 * Mermaid::maxLength + 64));
		// A line with this noncharacter names another kind of diagram.
		bool vega = false;
		if (text.startsWith(QChar(0xfdd0)))
		{
			const auto end = text.indexOf('\n');
			vega = text.sliced(1, qMax(qsizetype(1), end) - 1) == "vega-lite";
			if (end < 0 || !vega)
				return fail(QT_TR_NOOP("Unknown kind of diagram."));
			text.remove(0, end + 1);
		}
		if (text.isEmpty() || text.size() > Mermaid::maxLength)
			return fail(QT_TR_NOOP("Check the length of the diagram."));
		JSContext* js = [[JSContext alloc] init];
		js[@"diagramSource"] = text.toNSString();
		js[@"diagramTheme"] = theme.toNSString();
		js[@"darkPaper"] = @(Mermaid::dark(theme));
		if (!(vega ? drawVega(js) : drawMermaid(js)))
			return fail(QT_TR_NOOP("Cannot open the local diagram renderer."));
		if ([js[@"diagramError"] isString])
			return fail(QString::fromNSString([js[@"diagramError"] toString]));
		if (![js[@"diagramSvg"] isString])
			return fail(QT_TR_NOOP("Could not draw this diagram."));
		NSString* svg = [js[@"diagramSvg"] toString];
		if (svg.length > 4 * 1024 * 1024 ||
			!safeSvg(QString::fromNSString(svg)))
			return fail(QT_TR_NOOP(
			  "Use a smaller diagram without embedded images or external links."));
		NSData* png = rasterize(svg);
		if (!png || png.length == 0 || png.length > 8 * 1024 * 1024)
			return fail(
			  QT_TR_NOOP("Could not make a picture of this diagram."));
		auto output = QString::fromNSString(svg).toUtf8();
		output.prepend(QByteArray::number(output.size()) + '\n');
		output.append(static_cast<const char*>(png.bytes), qsizetype(png.length));
		return std::fwrite(output.constData(), 1, size_t(output.size()), stdout) ==
				   size_t(output.size())
				 ? EXIT_SUCCESS
				 : EXIT_FAILURE;
	}
}
