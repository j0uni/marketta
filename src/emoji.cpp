#include "model.h"
#include <QFile>

namespace md
{
const QList<std::pair<QString, QString>>& emojis()
{
	static const auto all = []
	{
		QList<std::pair<QString, QString>> entries;
		QFile file(":/third_party/gemoji/emoji.txt");
		if (file.open(QIODevice::ReadOnly))
			for (const auto& line :
				 QString::fromUtf8(file.readAll()).split('\n'))
				if (const auto space = line.indexOf(' '); space > 0)
					entries.append({ line.first(space), line.sliced(space + 1) });
		return entries;
	}();
	return all;
}
QString emoji(QStringView name)
{
	static const auto table = []
	{
		QHash<QString, QString> entries;
		for (const auto& [key, symbol] : emojis())
			entries.insert(key, symbol);
		return entries;
	}();
	return table.value(name.toString());
}
QString withEmoji(const QString& text)
{
	if (text.count(':') < 2)
		return text;
	static const QRegularExpression code(
	  R"((?<![\w:]):([a-z0-9_+\-]{1,40}):(?!\w))");
	QString result;
	qsizetype start = 0;
	auto it = code.globalMatch(text);
	while (it.hasNext())
	{
		const auto match = it.next();
		const auto symbol = emoji(match.capturedView(1));
		if (symbol.isEmpty())
			continue;
		result +=
		  QStringView(text).sliced(start, match.capturedStart() - start);
		result += symbol;
		start = match.capturedEnd();
	}
	return start ? result + QStringView(text).sliced(start) : text;
}
} // namespace md
