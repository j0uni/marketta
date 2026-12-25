#include "code.h"
#include <QSet>
#include <algorithm>

namespace
{
enum Flavor
{
	Plain,
	Usual,
	Markup,
	Style,
	Keys,
	Diff
};
// States of text that continues on the next line.
enum Open
{
	Nothing,
	Comment,
	TripleDouble,
	TripleSingle,
	Template
};
struct Language
{
	QStringList names{};
	Flavor flavor = Usual;
	QStringList lineComments{};
	QString commentStart{}, commentEnd{};
	QString quotes = "\"'";
	bool triple = false;
	bool templates = false;
	bool anyCase = false;
	// Characters that start a variable or an annotation.
	QString sigils{};
	QSet<QString> keywords{}, types{};
};
QSet<QString> set(const char* words)
{
	const auto list = QString::fromLatin1(words).split(' ', Qt::SkipEmptyParts);
	return { list.cbegin(), list.cend() };
}
const QList<Language>& languages()
{
	static const auto all = []
	{
		QList<Language> list;
		list.append(
		  { { "text", "txt", "plain", "plaintext", "output", "log", "console" },
			Plain });
		const auto c = [&](QStringList names,
						   const char* keywords,
						   const char* types,
						   const QString& sigils = {},
						   bool templates = false,
						   const QString& quotes = "\"'")
		{
			Language entry;
			entry.names = std::move(names);
			entry.lineComments = { "//" };
			entry.commentStart = "/*";
			entry.commentEnd = "*/";
			entry.quotes = quotes;
			entry.templates = templates;
			entry.sigils = sigils;
			entry.keywords = set(keywords);
			entry.types = set(types);
			list.append(std::move(entry));
		};
		const auto hash = [&](QStringList names,
							  const char* keywords,
							  const char* types,
							  const QString& sigils = {},
							  bool triple = false)
		{
			Language entry;
			entry.names = std::move(names);
			entry.lineComments = { "#" };
			entry.triple = triple;
			entry.sigils = sigils;
			entry.keywords = set(keywords);
			entry.types = set(types);
			list.append(std::move(entry));
		};
		// An unnamed or unknown language gets what most languages share.
		c({ "generic" },
		  "if else for while do switch case break continue return class struct "
		  "enum import from export def function func fn let var const auto new "
		  "delete try catch throw public private protected static void print "
		  "include in is not and or true false null nil None True False",
		  "int float double bool char string");
		list.last().lineComments = { "//", "# " };
		c({ "c",
			"h",
			"cpp",
			"c++",
			"cc",
			"cxx",
			"hpp",
			"objc",
			"objective-c",
			"m",
			"mm",
			"arduino",
			"ino",
			"glsl" },
		  "alignas alignof and asm auto break case catch class co_await "
		  "co_return co_yield concept const consteval constexpr constinit "
		  "const_cast continue decltype default delete do dynamic_cast else "
		  "enum explicit export extern final for friend goto if inline mutable "
		  "namespace new noexcept not operator or override private protected "
		  "public register reinterpret_cast requires return sizeof static "
		  "static_assert static_cast struct switch template this thread_local "
		  "throw try typedef typeid typename union using virtual volatile "
		  "while true false nullptr NULL nil YES NO self",
		  "bool char char8_t char16_t char32_t double float int long short "
		  "signed unsigned void wchar_t size_t ssize_t int8_t int16_t int32_t "
		  "int64_t uint8_t uint16_t uint32_t uint64_t string vector map id",
		  "#@");
		c({ "java" },
		  "abstract assert break case catch class const continue default do "
		  "else enum extends final finally for goto if implements import "
		  "instanceof interface native new package private protected public "
		  "record return sealed static strictfp super switch synchronized this "
		  "throw throws transient try var volatile while yield true false null",
		  "boolean byte char double float int long short void String Integer "
		  "Object List Map",
		  "@");
		c({ "csharp", "cs", "c#" },
		  "abstract as async await base break case catch checked class const "
		  "continue default delegate do else enum event explicit extern false "
		  "finally fixed for foreach get goto if implicit in init interface "
		  "internal is lock namespace new null operator out override params "
		  "partial private protected public readonly record ref return sealed "
		  "set sizeof stackalloc static struct switch this throw true try "
		  "typeof unchecked unsafe using var virtual volatile when where while "
		  "yield",
		  "bool byte char decimal double dynamic float int long object sbyte "
		  "short string uint ulong ushort void",
		  "#");
		c({ "javascript",
			"js",
			"jsx",
			"mjs",
			"cjs",
			"typescript",
			"ts",
			"tsx" },
		  "abstract any as async await break case catch class const continue "
		  "debugger declare default delete do else enum export extends false "
		  "finally for from function get if implements import in infer "
		  "instanceof interface is keyof let namespace new null of private "
		  "protected public readonly return satisfies set static super switch "
		  "this throw true try type typeof undefined var void while with yield",
		  "Array Boolean Date Error Map Math Number Object Promise RegExp Set "
		  "String Symbol bigint boolean never number object string unknown",
		  "@",
		  true);
		c({ "go", "golang" },
		  "break case chan const continue default defer else fallthrough for "
		  "func go goto if import interface map package range return select "
		  "struct switch type var true false nil iota",
		  "any bool byte complex64 complex128 error float32 float64 int int8 "
		  "int16 int32 int64 rune string uint uint8 uint16 uint32 uint64",
		  {},
		  true);
		c({ "rust", "rs" },
		  "as async await break const continue crate dyn else enum extern "
		  "false fn for if impl in let loop match mod move mut pub ref return "
		  "self Self static struct super trait true type unsafe use where "
		  "while",
		  "bool char f32 f64 i8 i16 i32 i64 i128 isize str u8 u16 u32 u64 "
		  "u128 usize Box Err None Ok Option Result Some String Vec",
		  "#",
		  false,
		  "\"");
		c({ "swift" },
		  "actor any as associatedtype async await break case catch class "
		  "continue default defer deinit do else enum extension fallthrough "
		  "false fileprivate for func guard if import in init inout internal "
		  "is let nil open operator override private protocol public repeat "
		  "rethrows return self Self some static struct subscript super switch "
		  "throw throws true try typealias var where while",
		  "Any Array Bool Character Dictionary Double Float Int Optional Set "
		  "String UInt Void",
		  "@#");
		list.last().triple = true;
		c({ "kotlin", "kt", "kts", "scala", "dart", "groovy", "gradle" },
		  "abstract as async await break by case catch class companion const "
		  "constructor continue data def default do else enum extends extension "
		  "false final finally for fun get if implements implicit import in "
		  "inline interface internal is late lateinit lazy match mixin new null "
		  "object of open override package private protected public required "
		  "return sealed set static super suspend switch this throw trait true "
		  "try type typealias val var when where while with yield",
		  "Any Boolean Byte Char Double Float Int List Long Map Set Short "
		  "String Unit bool double dynamic int num void",
		  "@");
		list.last().triple = true;
		c({ "php" },
		  "abstract and array as break case catch class clone const continue "
		  "declare default do echo else elseif empty endforeach endif enum "
		  "extends false final finally fn for foreach function global if "
		  "implements include instanceof interface isset list match namespace "
		  "new null or print private protected public readonly require "
		  "require_once return static switch throw trait true try unset use var "
		  "while yield",
		  "bool float int iterable mixed object string void",
		  "$");
		list.last().lineComments = { "//", "#" };
		hash(
		  { "python", "py", "python3", "ipython" },
		  "and as assert async await break case class continue def del elif "
		  "else except False finally for from global if import in is lambda "
		  "match None nonlocal not or pass raise return True try while with "
		  "yield self",
		  "bool bytes dict float int list object set str tuple type Exception",
		  "@",
		  true);
		hash({ "ruby", "rb" },
			 "alias and begin break case class def defined? do else elsif end "
			 "ensure extend false for if in include module next nil not or "
			 "private protected public raise redo require rescue retry return "
			 "self super then true undef unless until when while yield",
			 "Array Float Hash Integer String Symbol",
			 "@$:");
		hash({ "bash", "sh", "shell", "zsh", "fish", "shellscript" },
			 "break case continue do done echo elif else esac eval exec exit "
			 "export fi for function if in local printf read readonly return "
			 "select set shift source then time trap unset until while",
			 "cat cd chmod cp curl git grep ls mkdir mv npm rm sed sudo",
			 "$");
		hash({ "perl",
			   "pl",
			   "r",
			   "julia",
			   "jl",
			   "elixir",
			   "ex",
			   "nim",
			   "awk",
			   "tcl" },
			 "and as begin break case catch const continue def defmodule do "
			 "else elseif elsif end export for foreach function if import in "
			 "let library local macro module my next not or our package proc "
			 "quote repeat return struct sub then try unless until use using "
			 "var while TRUE FALSE NULL true false nil nothing",
			 "Bool Float64 Int Int64 String",
			 "$@");
		hash(
		  { "makefile", "make", "dockerfile", "docker", "cmake", "nginx" },
		  "ADD ARG CMD COPY ENTRYPOINT ENV EXPOSE FROM HEALTHCHECK LABEL RUN "
		  "SHELL USER VOLUME WORKDIR AS if else elseif endif foreach "
		  "endforeach function endfunction ifdef ifeq ifneq include define "
		  "endef set option project add_executable add_library "
		  "target_link_libraries find_package server location listen",
		  "ON OFF TRUE FALSE PUBLIC PRIVATE INTERFACE",
		  "$");
		{
			Language lua;
			lua.names = { "lua", "haskell", "hs", "ada", "vhdl" };
			lua.lineComments = { "--" };
			lua.keywords =
			  set("and begin break case class data deriving do else elseif end "
				  "entity false for function goto if import in infixl instance "
				  "is let local module newtype nil not of or port procedure "
				  "process repeat return signal then true type until where "
				  "while");
			lua.types =
			  set("Bool Char Double Float Int Integer IO Maybe String "
				  "std_logic");
			list.append(lua);
			Language sql;
			sql.names = { "sql",		"mysql",  "postgres",
						  "postgresql", "sqlite", "plsql" };
			sql.lineComments = { "--" };
			sql.commentStart = "/*";
			sql.commentEnd = "*/";
			sql.anyCase = true;
			sql.keywords = set(
			  "add all alter and as asc begin between by cascade case check "
			  "column commit constraint create cross database default delete "
			  "desc distinct drop else end exists false foreign from full "
			  "function grant group having if in index inner insert into is "
			  "join key left like limit not null offset on or order outer "
			  "over partition primary procedure references returning right "
			  "rollback select set table then transaction trigger true union "
			  "unique update using values view when where with");
			sql.types = set(
			  "bigint blob boolean char date decimal double float int "
			  "integer interval json jsonb numeric real serial smallint text "
			  "time timestamp uuid varchar count sum avg min max");
			list.append(sql);
			Language markup;
			markup.names = { "html", "xml",	   "svg",	"xhtml",
							 "vue",	 "svelte", "plist", "xaml" };
			markup.flavor = Markup;
			markup.commentStart = "<!--";
			markup.commentEnd = "-->";
			list.append(markup);
			Language css;
			css.names = { "css", "scss", "sass", "less" };
			css.flavor = Style;
			css.commentStart = "/*";
			css.commentEnd = "*/";
			css.sigils = "@$";
			list.append(css);
			Language json;
			json.names = { "json", "json5", "jsonc" };
			json.flavor = Keys;
			json.lineComments = { "//" };
			json.types = set("true false null");
			list.append(json);
			Language yaml;
			yaml.names = { "yaml", "yml",		 "toml", "ini",	  "cfg",
						   "conf", "properties", "env",	 "dotenv" };
			yaml.flavor = Keys;
			yaml.lineComments = { "#", ";" };
			yaml.types = set("true false null yes no on off");
			yaml.sigils = "&*!";
			list.append(yaml);
			Language diff;
			diff.names = { "diff", "patch" };
			diff.flavor = Diff;
			list.append(diff);
		}
		return list;
	}();
	return all;
}

bool wordStart(QChar c)
{
	return c.isLetter() || c == '_';
}
bool wordPart(QChar c)
{
	return c.isLetterOrNumber() || c == '_';
}

class Scanner
{
  public:
	Scanner(const Language& rules, const QString& text, int& carried)
	  : language(rules)
	  , line(text)
	  , state(carried)
	{
	}
	QList<code::Span> run()
	{
		if (language.flavor == Diff)
			diff();
		else
			while (at < line.size())
				step();
		return std::move(result);
	}

  private:
	void add(qsizetype from, qsizetype to, code::Kind kind)
	{
		if (to > from)
			result.append({ int(from), int(to - from), kind });
	}
	[[nodiscard]] bool here(const QString& token) const
	{
		return !token.isEmpty() &&
			   QStringView(line).sliced(at).startsWith(token);
	}
	// Runs to the end marker or leaves the state for the next line.
	void until(const QString& end, int open, qsizetype from, code::Kind kind)
	{
		qsizetype stop = -1;
		for (auto i = at; (i = line.indexOf(end, i)) >= 0; i += end.size())
		{
			// An escaped quote does not end a string.
			auto before = i;
			while (kind == code::Kind::String && before > at &&
				   line.at(before - 1) == '\\')
				--before;
			if ((i - before) % 2 == 0)
			{
				stop = i + end.size();
				break;
			}
		}
		state = stop < 0 ? open : Nothing;
		at = stop < 0 ? line.size() : stop;
		add(from, at, kind);
	}
	void step()
	{
		const auto from = at;
		using enum code::Kind;
		if (state == ::Comment)
			return until(language.commentEnd, ::Comment, from, Comment);
		if (state == TripleDouble)
			return until("\"\"\"", TripleDouble, from, String);
		if (state == TripleSingle)
			return until("'''", TripleSingle, from, String);
		if (state == Template)
			return until("`", Template, from, String);
		state = Nothing;
		const auto c = line.at(at);
		if (here(language.commentStart))
		{
			at += language.commentStart.size();
			return until(language.commentEnd, ::Comment, from, Comment);
		}
		for (const auto& start : language.lineComments)
			if (here(start) &&
				// In a shell, $# and a#b are not comments.
				(start != "#" || !at || line.at(at - 1).isSpace()))
			{
				at = line.size();
				return add(from, at, Comment);
			}
		if (language.triple && (here("\"\"\"") || here("'''")))
		{
			const bool twice = c == '"';
			at += 3;
			return until(twice ? "\"\"\"" : "'''",
						 twice ? TripleDouble : TripleSingle,
						 from,
						 String);
		}
		if (language.templates && c == '`')
		{
			++at;
			return until("`", Template, from, String);
		}
		if (language.quotes.contains(c) && (language.flavor != Markup || inTag))
			return string(c);
		if (language.flavor == Markup)
			return markup();
		if (c.isDigit())
			return number();
		if (language.sigils.contains(c) && at + 1 < line.size() &&
			(wordStart(line.at(at + 1)) || line.at(at + 1) == '{'))
		{
			++at;
			while (at < line.size() && wordPart(line.at(at)))
				++at;
			return add(from, at, Meta);
		}
		if (language.flavor == Style && c == '#')
		{
			++at;
			while (at < line.size() && wordPart(line.at(at)))
				++at;
			return add(from, at, Number);
		}
		if (wordStart(c))
			return word();
		++at;
	}
	void string(QChar quote)
	{
		const auto from = at++;
		while (at < line.size() && line.at(at) != quote)
			at += line.at(at) == '\\' ? 2 : 1;
		at = std::min(at + 1, line.size());
		// In JSON, a string before a colon is a name.
		auto after = at;
		while (after < line.size() && line.at(after).isSpace())
			++after;
		const bool name = language.flavor == Keys && after < line.size() &&
						  line.at(after) == ':';
		add(from, at, name ? code::Kind::Keyword : code::Kind::String);
	}
	void number()
	{
		const auto from = at;
		while (at < line.size() &&
			   (wordPart(line.at(at)) || line.at(at) == '.' ||
				(line.at(at) == '\'' && at + 1 < line.size() &&
				 line.at(at + 1).isDigit())))
			++at;
		add(from, at, code::Kind::Number);
	}
	void word()
	{
		const auto from = at;
		const bool dashes = language.flavor == Style || language.flavor == Keys;
		while (at < line.size() &&
			   (wordPart(line.at(at)) ||
				(dashes && (line.at(at) == '-' || line.at(at) == '.'))))
			++at;
		auto text = line.sliced(from, at - from);
		if (language.anyCase)
			text = text.toLower();
		auto after = at;
		while (after < line.size() && line.at(after).isSpace())
			++after;
		const auto next = after < line.size() ? line.at(after) : QChar();
		const bool first =
		  std::all_of(line.cbegin(),
					  line.cbegin() + from,
					  [](QChar c) { return c.isSpace() || c == '-'; });
		if (dashes && first &&
			(next == ':' || (next == '=' && language.flavor == Keys)))
			add(from, at, code::Kind::Keyword);
		else if (language.keywords.contains(text))
			add(from, at, code::Kind::Keyword);
		else if (language.types.contains(text))
			add(from, at, code::Kind::Type);
	}
	void markup()
	{
		const auto from = at;
		if (line.at(at) == '<')
		{
			inTag = true;
			++at;
			while (at < line.size() &&
				   (wordPart(line.at(at)) ||
					QStringLiteral("/!?:-").contains(line.at(at))))
				++at;
			return add(from, at, code::Kind::Keyword);
		}
		if (line.at(at) == '>')
		{
			inTag = false;
			++at;
			return add(from, at, code::Kind::Keyword);
		}
		if (inTag && wordStart(line.at(at)))
		{
			while (at < line.size() &&
				   (wordPart(line.at(at)) ||
					QStringLiteral(":-@.").contains(line.at(at))))
				++at;
			return add(from, at, code::Kind::Meta);
		}
		if (line.at(at) == '&')
		{
			const auto end = line.indexOf(';', at);
			if (end > 0 && end - at < 12)
			{
				at = end + 1;
				return add(from, at, code::Kind::Number);
			}
		}
		++at;
	}
	void diff()
	{
		if (line.startsWith("+++") || line.startsWith("---") ||
			line.startsWith("diff ") || line.startsWith("index "))
			add(0, line.size(), code::Kind::Comment);
		else if (line.startsWith("@@"))
			add(0, line.size(), code::Kind::Meta);
		else if (line.startsWith('+'))
			add(0, line.size(), code::Kind::Added);
		else if (line.startsWith('-'))
			add(0, line.size(), code::Kind::Removed);
	}

	const Language& language;
	const QString& line;
	int& state;
	qsizetype at = 0;
	bool inTag = false;
	QList<code::Span> result;
};
} // namespace

namespace code
{
int language(QStringView info)
{
	auto name = info.trimmed();
	if (name.startsWith('{'))
		name = name.sliced(1);
	if (name.startsWith('.'))
		name = name.sliced(1);
	qsizetype end = 0;
	while (end < name.size() && !name.at(end).isSpace() &&
		   !QStringLiteral(",{}:").contains(name.at(end)))
		++end;
	const auto word = name.first(end).toString().toLower();
	for (int i = 0; i < languages().size(); ++i)
		if (languages().at(i).names.contains(word))
			return i;
	return 1;
}
QList<Span> spans(int language, const QString& line, int& state)
{
	const auto& all = languages();
	if (language <= 0 || language >= all.size() ||
		all.at(language).flavor == Plain)
	{
		state = 0;
		return {};
	}
	return Scanner(all.at(language), line, state).run();
}
QColor color(Kind kind, const Theme& theme)
{
	const auto own = kind == Kind::Keyword	 ? theme.keyword
					 : kind == Kind::String	 ? theme.string
					 : kind == Kind::Number	 ? theme.number
					 : kind == Kind::Type	 ? theme.type
					 : kind == Kind::Meta	 ? theme.meta
					 : kind == Kind::Added	 ? theme.added
					 : kind == Kind::Removed ? theme.removed
											 : QColor{};
	if (own.isValid())
		return own;
	const bool dark = theme.paper.lightness() < 128;
	switch (kind)
	{
		case Kind::Comment:
			return theme.muted;
		case Kind::Keyword:
			return theme.link;
		case Kind::String:
		case Kind::Added:
			return dark ? 0x8cc79f : 0x3b7d54;
		case Kind::Number:
			return dark ? 0xe0a078 : 0xa8552a;
		case Kind::Type:
			return dark ? 0xc0a5ee : 0x7650b8;
		case Kind::Meta:
			return dark ? 0xd9bd6c : 0x8a6414;
		case Kind::Removed:
			return dark ? 0xea8f8f : 0xb03a3a;
	}
	return theme.ink;
}
} // namespace code
