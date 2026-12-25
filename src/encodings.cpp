#include "encodings.h"
#include <QStringDecoder>
#include <QStringEncoder>
#include <algorithm>

namespace
{
using encodings::Choice;
QString key(const QString& name)
{
	QString result;
	for (const auto c : name)
		if (c.isLetterOrNumber())
			result += c.toLower();
	return result;
}
// What the labels begin with.
[[maybe_unused]] constexpr const char* scripts[]{
	//: Kind of text encoding, as in "Western (Windows-1252)"
	QT_TR_NOOP("Western"),
	//: Kind of text encoding
	QT_TR_NOOP("Central European"),
	//: Kind of text encoding
	QT_TR_NOOP("Cyrillic"),
	//: Kind of text encoding
	QT_TR_NOOP("Greek"),
	//: Kind of text encoding
	QT_TR_NOOP("Turkish"),
	//: Kind of text encoding
	QT_TR_NOOP("Hebrew"),
	//: Kind of text encoding
	QT_TR_NOOP("Arabic"),
	//: Kind of text encoding
	QT_TR_NOOP("Baltic"),
	//: Kind of text encoding
	QT_TR_NOOP("South European"),
	//: Kind of text encoding
	QT_TR_NOOP("Nordic"),
	//: Kind of text encoding
	QT_TR_NOOP("Simplified Chinese"),
	//: Kind of text encoding
	QT_TR_NOOP("Traditional Chinese"),
	//: Kind of text encoding
	QT_TR_NOOP("Japanese"),
	//: Kind of text encoding
	QT_TR_NOOP("Korean"),
	//: Text encoding with a byte order mark
	QT_TR_NOOP("UTF-8 with BOM"),
};
QList<Choice> usable()
{
	QList<Choice> list{
		{ "utf8", "UTF-8", TextFile::Utf8, {}, false },
		{ "utf8bom", "UTF-8 with BOM", TextFile::Utf8, {}, true },
		{ "utf16le", "UTF-16 LE", TextFile::Utf16Little, {}, false },
		{ "utf16be", "UTF-16 BE", TextFile::Utf16Big, {}, false },
		{ "cp1252", "Western (Windows-1252)", TextFile::Western, {}, false },
	};
	static const struct
	{
		const char *id, *label, *codec;
	} named[]{
		{ "iso885915", "Western (ISO 8859-15)", "ISO-8859-15" },
		{ "ascii", "ASCII", "US-ASCII" },
		{ "windows1250", "Central European (Windows-1250)", "windows-1250" },
		{ "iso88592", "Central European (ISO 8859-2)", "ISO-8859-2" },
		{ "cp1251", "Cyrillic (Windows-1251)", "windows-1251" },
		{ "koi8r", "Cyrillic (KOI8-R)", "KOI8-R" },
		{ "koi8u", "Cyrillic (KOI8-U)", "KOI8-U" },
		{ "iso88595", "Cyrillic (ISO 8859-5)", "ISO-8859-5" },
		{ "cp866", "Cyrillic (CP 866)", "IBM866" },
		{ "cp1253", "Greek (Windows-1253)", "windows-1253" },
		{ "greek", "Greek (ISO 8859-7)", "ISO-8859-7" },
		{ "cp1254", "Turkish (Windows-1254)", "windows-1254" },
		{ "latin5", "Turkish (ISO 8859-9)", "ISO-8859-9" },
		{ "cp1255", "Hebrew (Windows-1255)", "windows-1255" },
		{ "hebrew", "Hebrew (ISO 8859-8)", "ISO-8859-8" },
		{ "cp1256", "Arabic (Windows-1256)", "windows-1256" },
		{ "arabic", "Arabic (ISO 8859-6)", "ISO-8859-6" },
		{ "cp1257", "Baltic (Windows-1257)", "windows-1257" },
		{ "latin4", "Baltic (ISO 8859-4)", "ISO-8859-4" },
		{ "iso885913", "Baltic (ISO 8859-13)", "ISO-8859-13" },
		{ "latin3", "South European (ISO 8859-3)", "ISO-8859-3" },
		{ "latin6", "Nordic (ISO 8859-10)", "ISO-8859-10" },
		{ "gb18030", "Simplified Chinese (GB 18030)", "GB18030" },
		{ "gbk", "Simplified Chinese (GBK)", "GBK" },
		{ "gb2312", "Simplified Chinese (GB 2312)", "GB2312" },
		{ "big5", "Traditional Chinese (Big5)", "Big5" },
		{ "big5hkscs", "Traditional Chinese (Big5-HKSCS)", "Big5-HKSCS" },
		{ "shiftjis", "Japanese (Shift JIS)", "Shift_JIS" },
		{ "eucjp", "Japanese (EUC-JP)", "EUC-JP" },
		{ "euckr", "Korean (EUC-KR)", "EUC-KR" },
	};
	for (const auto& entry : named)
		if (QStringDecoder(entry.codec).isValid() &&
			QStringEncoder(entry.codec).isValid())
			list.append({ entry.id,
						  entry.label,
						  TextFile::Named,
						  entry.codec,
						  false });
	return list;
}
// Code points outside ASCII, and how many of them a test accepts.
struct Share
{
	int all = 0, good = 0;
	[[nodiscard]] bool atLeast(int percent, int least = 4) const
	{
		return all >= least && good * 100 >= all * percent;
	}
};
template<typename F>
Share share(const QString& text, F&& accepts)
{
	Share result;
	for (const auto c : text)
		if (c.unicode() >= 0x80)
		{
			++result.all;
			result.good += int(accepts(c.unicode()));
		}
	return result;
}
// Words in one script with capitals only at the start. The wrong Cyrillic
// encoding turns small letters into capitals.
bool cyrillicWords(const QString& text)
{
	int runs = 0, letters = 0, others = 0, odd = 0, small = 0;
	QChar before;
	for (const auto c : text)
	{
		const auto code = c.unicode();
		const bool letter = code >= 0x401 && code <= 0x491;
		if (letter)
		{
			++letters;
			small += int(c.isLower());
			const bool inside =
			  before.unicode() >= 0x401 && before.unicode() <= 0x491;
			runs += int(!inside);
			odd += int(inside && before.isLower() && c.isUpper());
		}
		else
			others += int(code >= 0x80);
		before = c;
	}
	return letters >= 8 && 2 * letters >= 7 * runs && others * 10 <= letters &&
		   odd * 20 <= letters && 2 * small > letters;
}
} // namespace

namespace encodings
{
const QList<Choice>& available()
{
	static const auto list = usable();
	return list;
}
const Choice* find(const QString& name)
{
	const auto wanted = key(name);
	if (wanted.isEmpty())
		return nullptr;
	for (const auto& choice : available())
		if (key(choice.id) == wanted || key(choice.label) == wanted ||
			(!choice.codec.isEmpty() && key(choice.codec) == wanted))
			return &choice;
	// Names that other programs use for the ones above.
	if (wanted == "windows1252" || wanted == "latin1" || wanted == "iso88591")
		return find("cp1252");
	return nullptr;
}
Label title(const Choice& choice)
{
	const auto end = choice.label.indexOf(" (");
	const auto script = end < 0 ? choice.label : choice.label.first(end);
	const Label shown(script.toUtf8().constData());
	return end < 0 ? shown
				   : Label::name("%1" + choice.label.sliced(end)).arg(shown);
}
const Choice& of(const TextFile& file)
{
	if (file.encoding == TextFile::Named)
	{
		if (const auto choice = find(file.codec))
			return *choice;
	}
	else
		for (const auto& choice : available())
			if (choice.kind == file.encoding &&
				(choice.kind != TextFile::Utf8 || choice.bom == file.bom))
				return choice;
	return available().first();
}
void assign(TextFile& file, const Choice& choice)
{
	file.encoding = choice.kind;
	file.codec = choice.codec;
	file.bom = choice.bom;
}
std::optional<QByteArray> encode(const QString& text, const QString& codec)
{
	QStringEncoder encoder(codec, QStringConverter::Flag::Stateless);
	if (!encoder.isValid())
		return std::nullopt;
	QByteArray bytes = encoder.encode(text);
	if (encoder.hasError())
		return std::nullopt;
	// ICU maps some characters to similar ones without calling it an error.
	QStringDecoder decoder(codec, QStringConverter::Flag::Stateless);
	const QString again = decoder.decode(bytes);
	if (decoder.hasError() || again != text)
		return std::nullopt;
	return bytes;
}
std::optional<QString> decode(const QByteArray& bytes, const QString& codec)
{
	QStringDecoder decoder(codec, QStringConverter::Flag::Stateless);
	if (!decoder.isValid())
		return std::nullopt;
	QString text = decoder.decode(bytes);
	if (decoder.hasError() || encode(text, codec) != bytes)
		return std::nullopt;
	return text;
}
const Choice* guess(const QByteArray& bytes)
{
	// The start is enough to tell scripts apart. Cut at a line, since a
	// character may have several bytes.
	auto sample = bytes;
	if (constexpr qsizetype limit = 64 * 1024; sample.size() > limit)
	{
		const auto end = sample.lastIndexOf('\n', limit);
		sample.truncate(end > 0 ? end : limit);
	}
	const auto fits = [&](const char* id, auto&& test) -> const Choice*
	{
		const auto choice = find(id);
		if (!choice)
			return nullptr;
		const auto text = decode(sample, choice->codec);
		// The whole file must survive, not only the sample.
		return text && test(*text) && decode(bytes, choice->codec) ? choice
																   : nullptr;
	};
	const auto japanese = [](const QString& text)
	{
		const auto kana =
		  share(text, [](char16_t c) { return c >= 0x3041 && c <= 0x30fe; });
		const auto usual = share(text,
								 [](char16_t c)
								 {
									 return (c >= 0x3000 && c <= 0x30fe) ||
											(c >= 0x4e00 && c <= 0x9fff) ||
											(c >= 0xff01 && c <= 0xff5e);
								 });
		return kana.atLeast(20) && usual.atLeast(95);
	};
	for (const auto id : { "eucjp", "shiftjis" })
		if (const auto choice = fits(id, japanese))
			return choice;
	if (const auto choice =
		  fits("euckr",
			   [](const QString& text)
			   {
				   return share(text,
								[](char16_t c)
								{ return c >= 0xac00 && c <= 0xd7a3; })
					 .atLeast(92, 8);
			   }))
		return choice;
	for (const auto id : { "cp1251", "koi8r" })
		if (const auto choice = fits(id, cyrillicWords))
			return choice;
	// The most common characters come first in both Chinese tables.
	const auto common = [&](int firstLead, int lastLead, bool highTrail)
	{
		Share pairs;
		for (qsizetype i = 0; i < sample.size(); ++i)
		{
			const auto lead = static_cast<unsigned char>(sample.at(i));
			if (lead < 0x80)
				continue;
			const int trail = i + 1 < sample.size()
								? static_cast<unsigned char>(sample.at(++i))
								: 0;
			// Punctuation says nothing about the language.
			if (lead < firstLead && lead >= 0xa1)
				continue;
			++pairs.all;
			pairs.good += int(lead >= firstLead && lead <= lastLead &&
							  (trail >= 0xa1 || (!highTrail && trail >= 0x40)));
		}
		return pairs;
	};
	const auto simple = common(0xb0, 0xd7, true);
	const auto traditional = common(0xa4, 0xc6, false);
	const auto anything = [](const QString&) { return true; };
	if (traditional.atLeast(90) && traditional.good > simple.good)
		if (const auto choice = fits("big5", anything))
			return choice;
	if (simple.atLeast(80))
		if (const auto choice = fits("gb18030", anything))
			return choice;
	return nullptr;
}
} // namespace encodings
