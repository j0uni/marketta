#pragma once
#include "model.h"

// Text encodings by name. Codecs that Qt does not have built in come from ICU,
// so the list depends on how Qt was built.
namespace encodings
{
struct Choice
{
	QString id, label;
	TextFile::Encoding kind = TextFile::Utf8;
	QString codec;
	bool bom = false;
};
const QList<Choice>& available();
// Accepts the id, the label or a codec name in any spelling.
const Choice* find(const QString& name);
// The label in the language of the window, such as Western (Windows-1252).
Label title(const Choice& choice);
const Choice& of(const TextFile& file);
void assign(TextFile& file, const Choice& choice);
// Nothing when the codec is missing or has no code for a character.
std::optional<QByteArray> encode(const QString& text, const QString& codec);
// Nothing when saving the text again would not give the same bytes.
std::optional<QString> decode(const QByteArray& bytes, const QString& codec);
// The likely codec of text that is not Unicode, for scripts that can be told
// apart. Western text and short samples give nothing.
const Choice* guess(const QByteArray& bytes);
} // namespace encodings
