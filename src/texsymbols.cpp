#include "texsymbols.h"
#include <QStringList>

namespace tex
{
const QHash<QString, Symbol>& symbols()
{
	static const auto all = []
	{
		QHash<QString, Symbol> table;
		const auto add = [&](Class kind, Face face, const char* list)
		{
			const auto words =
			  QString::fromUtf8(list).split(' ', Qt::SkipEmptyParts);
			for (qsizetype i = 0; i + 1 < words.size(); i += 2)
				table.insert(
				  words.at(i),
				  { words.at(i + 1).toUcs4().first(), kind, face });
		};
		add(Class::Ordinary,
			Face::Italic,
			"alpha α beta β gamma γ delta δ epsilon ϵ varepsilon ε zeta ζ "
			"eta η theta θ vartheta ϑ iota ι kappa κ lambda λ mu μ nu ν xi ξ "
			"omicron ο pi π varpi ϖ rho ρ varrho ϱ sigma σ varsigma ς tau τ "
			"upsilon υ phi ϕ varphi φ chi χ psi ψ omega ω");
		add(Class::Ordinary,
			Face::Main,
			"Gamma Γ Delta Δ Theta Θ Lambda Λ Xi Ξ Pi Π Sigma Σ Upsilon Υ "
			"Phi Φ Psi Ψ Omega Ω infty ∞ partial ∂ nabla ∇ forall ∀ exists ∃ "
			"neg ¬ lnot ¬ emptyset ∅ hbar ℏ ell ℓ Re ℜ Im ℑ aleph ℵ wp ℘ "
			"angle ∠ triangle △ prime ′ bot ⊥ top ⊤ clubsuit ♣ diamondsuit ♢ "
			"heartsuit ♡ spadesuit ♠ flat ♭ natural ♮ sharp ♯ backslash \\ "
			"degree ° % % # # & & $ $ _ _ vdots ⋮ surd √ pounds £ "
			"mathsterling £ copyright © P ¶ S § sect § textdollar $ "
			"textsterling £ textdegree ° textdagger † textdaggerdbl ‡ "
			"textunderscore _ textendash – textemdash — textasciitilde ~ "
			"textasciicircum ^ textellipsis … textquoteleft ‘ "
			"textquoteright ’ textquotedblleft “ textquotedblright ” "
			"textless < textgreater > textbar | textbardbl ∥ textbraceleft { "
			"textbraceright } textbackslash \\ lq ‘ rq ’ ss ß ae æ AE Æ "
			"oe œ OE Œ o ø O Ø i ı j ȷ");
		add(Class::Ordinary,
			Face::Symbols,
			"varnothing ∅ nexists ∄ hslash ℏ complement ∁ Finv Ⅎ Game ⅁ "
			"mho ℧ eth ð Bbbk k backprime ‵ square □ Box □ blacksquare ■ "
			"blacktriangle ▲ blacktriangledown ▼ triangledown ▽ lozenge ◊ "
			"Diamond ◊ blacklozenge ⧫ bigstar ★ measuredangle ∡ "
			"sphericalangle ∢ circledS Ⓢ circledR ® textregistered ® "
			"checkmark ✓ maltese ✠ yen ¥ beth ℶ gimel ℷ daleth ℸ digamma ϝ "
			"varkappa ϰ diagup ╱ diagdown ╲");
		add(Class::Binary,
			Face::Main,
			"pm ± mp ∓ times × div ÷ cdot ⋅ ast ∗ star ⋆ circ ∘ bullet ∙ "
			"cap ∩ cup ∪ uplus ⊎ sqcap ⊓ sqcup ⊔ vee ∨ lor ∨ wedge ∧ land ∧ "
			"setminus ∖ wr ≀ oplus ⊕ ominus ⊖ otimes ⊗ oslash ⊘ odot ⊙ "
			"dagger † dag † ddagger ‡ ddag ‡ amalg ⨿ diamond ⋄ bigcirc ◯ "
			"triangleleft ◃ triangleright ▹ bigtriangleup △ "
			"bigtriangledown ▽ And &");
		add(Class::Binary,
			Face::Symbols,
			"dotplus ∔ smallsetminus ∖ Cap ⋒ doublecap ⋒ Cup ⋓ doublecup ⋓ "
			"barwedge ⊼ veebar ⊻ doublebarwedge ⩞ boxminus ⊟ boxtimes ⊠ "
			"boxdot ⊡ boxplus ⊞ divideontimes ⋇ ltimes ⋉ rtimes ⋊ "
			"leftthreetimes ⋋ rightthreetimes ⋌ curlywedge ⋏ curlyvee ⋎ "
			"circleddash ⊝ circledast ⊛ circledcirc ⊚ centerdot ⋅ "
			"intercal ⊺ lhd ⊲ rhd ⊳ unlhd ⊴ unrhd ⊵ lessdot ⋖ gtrdot ⋗");
		add(Class::Relation,
			Face::Main,
			"le ≤ leq ≤ ge ≥ geq ≥ ll ≪ gg ≫ equiv ≡ sim ∼ simeq ≃ cong ≅ "
			"approx ≈ propto ∝ asymp ≍ doteq ≐ in ∈ ni ∋ owns ∋ subset ⊂ "
			"supset ⊃ subseteq ⊆ supseteq ⊇ sqsubseteq ⊑ sqsupseteq ⊒ prec ≺ "
			"succ ≻ preceq ⪯ succeq ⪰ mid ∣ parallel ∥ perp ⊥ vdash ⊢ "
			"dashv ⊣ models ⊨ to → rightarrow → gets ← leftarrow ← "
			"leftrightarrow ↔ uparrow ↑ downarrow ↓ updownarrow ↕ "
			"Rightarrow ⇒ Leftarrow ⇐ Leftrightarrow ⇔ Uparrow ⇑ "
			"Downarrow ⇓ Updownarrow ⇕ mapsto ↦ longrightarrow ⟶ "
			"longleftarrow ⟵ longleftrightarrow ⟷ Longrightarrow ⟹ "
			"Longleftarrow ⟸ Longleftrightarrow ⟺ longmapsto ⟼ nearrow ↗ "
			"searrow ↘ swarrow ↙ nwarrow ↖ hookrightarrow ↪ "
			"hookleftarrow ↩ rightharpoonup ⇀ rightharpoondown ⇁ "
			"leftharpoonup ↼ leftharpoondown ↽ rightleftharpoons ⇌ "
			"bowtie ⋈ Join ⋈ smile ⌣ frown ⌢ lt < gt >");
		add(Class::Relation,
			Face::Symbols,
			"leqq ≦ geqq ≧ leqslant ⩽ geqslant ⩾ eqslantless ⪕ "
			"eqslantgtr ⪖ lesssim ≲ gtrsim ≳ lessapprox ⪅ gtrapprox ⪆ "
			"approxeq ≊ lll ⋘ llless ⋘ ggg ⋙ gggtr ⋙ lessgtr ≶ gtrless ≷ "
			"lesseqgtr ⋚ gtreqless ⋛ lesseqqgtr ⪋ gtreqqless ⪌ doteqdot ≑ "
			"Doteq ≑ risingdotseq ≓ fallingdotseq ≒ backsim ∽ backsimeq ⋍ "
			"subseteqq ⫅ supseteqq ⫆ Subset ⋐ Supset ⋑ sqsubset ⊏ "
			"sqsupset ⊐ preccurlyeq ≼ succcurlyeq ≽ curlyeqprec ⋞ "
			"curlyeqsucc ⋟ precsim ≾ succsim ≿ precapprox ⪷ succapprox ⪸ "
			"vartriangleleft ⊲ vartriangleright ⊳ trianglelefteq ⊴ "
			"trianglerighteq ⊵ vartriangle △ blacktriangleleft ◀ "
			"blacktriangleright ▶ vDash ⊨ Vdash ⊩ Vvdash ⊪ smallsmile ⌣ "
			"smallfrown ⌢ bumpeq ≏ Bumpeq ≎ eqsim ≂ circeq ≗ eqcirc ≖ "
			"triangleq ≜ thicksim ∼ thickapprox ≈ shortmid ∣ "
			"shortparallel ∥ between ≬ pitchfork ⋔ varpropto ∝ "
			"backepsilon ∍ therefore ∴ because ∵ multimap ⊸ nless ≮ ngtr ≯ "
			"nleq ≰ ngeq ≱ lneq ⪇ gneq ⪈ lneqq ≨ gneqq ≩ lnsim ⋦ gnsim ⋧ "
			"lnapprox ⪉ gnapprox ⪊ nprec ⊀ nsucc ⊁ npreceq ⋠ nsucceq ⋡ "
			"precnsim ⋨ succnsim ⋩ precneqq ⪵ succneqq ⪶ precnapprox ⪹ "
			"succnapprox ⪺ nsim ≁ ncong ≆ nmid ∤ nparallel ∦ nvdash ⊬ "
			"nvDash ⊭ nVdash ⊮ nVDash ⊯ ntriangleleft ⋪ ntriangleright ⋫ "
			"ntrianglelefteq ⋬ ntrianglerighteq ⋭ nsubseteq ⊈ nsupseteq ⊉ "
			"subsetneq ⊊ supsetneq ⊋ subsetneqq ⫋ supsetneqq ⫌ "
			"dashrightarrow ⇢ dashleftarrow ⇠ leftleftarrows ⇇ "
			"rightrightarrows ⇉ leftrightarrows ⇆ rightleftarrows ⇄ "
			"Lleftarrow ⇚ Rrightarrow ⇛ twoheadleftarrow ↞ "
			"twoheadrightarrow ↠ leftarrowtail ↢ rightarrowtail ↣ "
			"looparrowleft ↫ looparrowright ↬ leftrightharpoons ⇋ "
			"curvearrowleft ↶ curvearrowright ↷ circlearrowleft ↺ "
			"circlearrowright ↻ Lsh ↰ Rsh ↱ upuparrows ⇈ downdownarrows ⇊ "
			"upharpoonleft ↿ upharpoonright ↾ restriction ↾ "
			"downharpoonleft ⇃ downharpoonright ⇂ leftrightsquigarrow ↭ "
			"rightsquigarrow ⇝ leadsto ⇝ nleftarrow ↚ nrightarrow ↛ "
			"nLeftarrow ⇍ nRightarrow ⇏ nLeftrightarrow ⇎ nleftrightarrow ↮");
		add(Class::Opening,
			Face::Main,
			"{ { lbrace { langle ⟨ lfloor ⌊ lceil ⌈ lbrack [ lparen ( "
			"lvert ∣ lVert ∥ lgroup ⟮ lmoustache ⎰ llbracket ⟦ lBrace ⦃");
		add(Class::Closing,
			Face::Main,
			"} } rbrace } rangle ⟩ rfloor ⌋ rceil ⌉ rbrack ] rparen ) "
			"rvert ∣ rVert ∥ rgroup ⟯ rmoustache ⎱ rrbracket ⟧ rBrace ⦄");
		add(Class::Opening, Face::Symbols, "ulcorner ┌ llcorner └");
		add(Class::Closing, Face::Symbols, "urcorner ┐ lrcorner ┘");
		add(Class::Punctuation, Face::Main, "cdotp ⋅ ldotp .");
		add(Class::Inner,
			Face::Main,
			"ldots … dotsc … dotso … mathellipsis … cdots ⋯ dotsb ⋯ dotsm ⋯ "
			"dotsi ⋯ ddots ⋱");
		table.insert("|", { U'∥', Class::Ordinary });
		table.insert("Vert", { U'∥', Class::Ordinary });
		table.insert("vert", { U'∣', Class::Ordinary });
		table.insert("smallint", { U'∫', Class::Operator });
		// The fonts keep these in their private area.
		table.insert("imath", { 0xE131, Class::Ordinary, Face::Italic });
		table.insert("jmath", { 0xE237, Class::Ordinary, Face::Italic });
		const std::pair<const char*, char32_t> negated[]{
			{ "nshortmid", 0xE006 },	 { "nshortparallel", 0xE007 },
			{ "lvertneqq", 0xE00C },	 { "gvertneqq", 0xE00D },
			{ "ngeqq", 0xE00E },		 { "ngeqslant", 0xE00F },
			{ "nleqslant", 0xE010 },	 { "nleqq", 0xE011 },
			{ "nsubseteqq", 0xE016 },	 { "varsubsetneqq", 0xE017 },
			{ "nsupseteqq", 0xE018 },	 { "varsupsetneqq", 0xE019 },
			{ "varsubsetneq", 0xE01A }, { "varsupsetneq", 0xE01B }
		};
		for (const auto& [name, code] : negated)
			table.insert(name, { code, Class::Relation, Face::Symbols });
		return table;
	}();
	return all;
}
const Symbol* symbolFor(char32_t code)
{
	static const auto all = []
	{
		QHash<char32_t, Symbol> table;
		// Text symbols and later names must not replace the usual class.
		for (const auto& name :
			 { "vert",	 "Vert",	 "emptyset", "bullet",	 "cdot",
			   "dagger", "ddagger",	 "to",		 "gets",	 "mid",
			   "perp",	 "parallel", "models",	 "triangle", "hbar",
			   "lnot",	 "setminus", "sim",		 "approx",	 "propto",
			   "smile",	 "frown",	 "lhd",		 "rhd",		 "unlhd",
			   "unrhd",	 "bigcirc",	 "ldots",	 "cdots",	 "bigtriangledown" })
		{
			const auto symbol = symbols().value(name);
			table.insert(symbol.code, symbol);
		}
		for (const auto& symbol : symbols())
			if (symbol.code >= 128 && symbol.kind != Class::Operator &&
				!table.contains(symbol.code))
				table.insert(symbol.code, symbol);
		table.insert(U'·', { U'⋅', Class::Binary });
		table.insert(U'•', { U'∙', Class::Binary });
		table.insert(U'⟂', { U'⊥', Class::Relation });
		table.insert(U'Ω', { U'Ω', Class::Ordinary });
		table.insert(U'µ', { U'μ', Class::Ordinary, Face::Italic });
		return table;
	}();
	const auto found = all.constFind(code);
	return found == all.cend() ? nullptr : &*found;
}
QString commandFor(char32_t code)
{
	static const QHash<char32_t, const char*> all{
		{ U'≠', "\\ne" },		  { U'∉', "\\notin" },
		{ U'∌', "\\notni" },	  { U'≔', "\\coloneqq" },
		{ U'≕', "\\eqqcolon" }, { U'⩴', "\\Coloneqq" },
		{ U'∷', "\\dblcolon" }, { U'⊶', "\\origof" },
		{ U'⊷', "\\imageof" },  { U'⦵', "\\minuso" },
		{ U'↤', "\\mapsfrom" }
	};
	return QString::fromLatin1(all.value(code, ""));
}
const QHash<QString, char32_t>& bigOperators()
{
	static const QHash<QString, char32_t> all{
		{ "sum", U'∑' },	  { "prod", U'∏' },		 { "coprod", U'∐' },
		{ "int", U'∫' },	  { "oint", U'∮' },		 { "iint", U'∬' },
		{ "iiint", U'∭' },	  { "bigcap", U'⋂' },	 { "bigcup", U'⋃' },
		{ "bigsqcup", U'⨆' }, { "bigvee", U'⋁' },	 { "bigwedge", U'⋀' },
		{ "bigodot", U'⨀' },  { "bigotimes", U'⨂' }, { "bigoplus", U'⨁' },
		{ "biguplus", U'⨄' }, { "oiint", U'∯' },	 { "oiiint", U'∰' },
		{ "intop", U'∫' }
	};
	return all;
}
char32_t delimiterCode(const QString& token)
{
	static const auto accepted =
	  QStringLiteral("()[]/.{}\\⟨⟩⌊⌋⌈⌉∣∥↑↓↕⇑⇓⇕⟮⟯⎰⎱┌┐└┘⟦⟧⦃⦄").toUcs4();
	if (token.isEmpty())
		return 0;
	if (token == "<" || token == "\\lt")
		return U'⟨';
	if (token == ">" || token == "\\gt")
		return U'⟩';
	if (token == "|")
		return U'∣';
	char32_t code = 0;
	if (token.startsWith('\\'))
	{
		const auto found = symbols().constFind(token.sliced(1));
		if (found != symbols().cend() && !token.startsWith("\\text"))
			code = found->code;
	}
	else if (token != "{" && token != "}")
		code = token.toUcs4().first();
	return accepted.contains(code) ? code : 0;
}
const QHash<QString, QString>& shorthands()
{
	static const auto all = []
	{
		QHash<QString, QString> table{
			// Spaces around these are part of the command.
			{ "iff", "\\;\\Longleftrightarrow\\;" },
			{ "implies", "\\;\\Longrightarrow\\;" },
			{ "impliedby", "\\;\\Longleftarrow\\;" },
			{ "colon", "\\mskip2mu\\mathord{:}\\mskip6mu" },
			{ "ne", "\\mathrel{\\not=}" },
			{ "neq", "\\mathrel{\\not=}" },
			{ "notin", "\\mathrel{\\not\\in}" },
			{ "notni", "\\mathrel{\\not\\ni}" },
			{ "vcentcolon", "\\mathrel{\\vcenter{:}}" },
			{ "ratio", "\\vcentcolon" },
			{ "dblcolon", "\\mathrel{{\\ratio}\\mkern-.9mu{\\ratio}}" },
			{ "coloneqq", "\\mathrel{{\\ratio}\\mkern-1.2mu{=}}" },
			{ "Coloneqq", "\\mathrel{{\\dblcolon}\\mkern-1.2mu{=}}" },
			{ "coloneq", "\\mathrel{{\\ratio}\\mkern-1.2mu{-}}" },
			{ "Coloneq", "\\mathrel{{\\dblcolon}\\mkern-1.2mu{-}}" },
			{ "eqqcolon", "\\mathrel{{=}\\mkern-1.2mu{\\ratio}}" },
			{ "Eqqcolon", "\\mathrel{{=}\\mkern-1.2mu{\\dblcolon}}" },
			{ "eqcolon", "\\mathrel{{-}\\mkern-1.2mu{\\ratio}}" },
			{ "Eqcolon", "\\mathrel{{-}\\mkern-1.2mu{\\dblcolon}}" },
			{ "colonapprox", "\\mathrel{{\\ratio}\\mkern-1.2mu{\\approx}}" },
			{ "Colonapprox",
			  "\\mathrel{{\\dblcolon}\\mkern-1.2mu{\\approx}}" },
			{ "colonsim", "\\mathrel{{\\ratio}\\mkern-1.2mu{\\sim}}" },
			{ "Colonsim", "\\mathrel{{\\dblcolon}\\mkern-1.2mu{\\sim}}" },
			{ "approxcolon", "\\mathrel{{\\approx}\\mkern-1.2mu{\\ratio}}" },
			{ "approxcoloncolon",
			  "\\mathrel{{\\approx}\\mkern-1.2mu{\\dblcolon}}" },
			{ "simcolon", "\\mathrel{{\\sim}\\mkern-1.2mu{\\ratio}}" },
			{ "simcoloncolon", "\\mathrel{{\\sim}\\mkern-1.2mu{\\dblcolon}}" },
			{ "origof", "\\mathrel{{\\circ}\\mkern-3mu{-}\\mkern-3mu{\\bullet}}" },
			{ "imageof",
			  "\\mathrel{{\\bullet}\\mkern-3mu{-}\\mkern-3mu{\\circ}}" },
			{ "minuso",
			  "\\mathbin{\\mathrlap{-}\\kern.139em{\\circ}\\kern.139em}" },
			{ "mapsfrom", "\\mathrel{\\mathreflectbox{\\mapsto}}" },
			{ "stackrel", "\\mathrel{\\overset{#1}{#2}}" },
			{ "argmax", "\\operatorname*{arg\\,max}" },
			{ "argmin", "\\operatorname*{arg\\,min}" },
			{ "injlim", "\\operatorname*{inj\\,lim}" },
			{ "projlim", "\\operatorname*{proj\\,lim}" },
			{ "liminf", "\\operatorname*{lim\\,inf}" },
			{ "limsup", "\\operatorname*{lim\\,sup}" },
			{ "plim", "\\operatorname*{plim}" },
			{ "varinjlim", "\\operatorname*{\\underrightarrow{lim}}" },
			{ "varprojlim", "\\operatorname*{\\underleftarrow{lim}}" },
			{ "varliminf", "\\operatorname*{\\underline{lim}}" },
			{ "varlimsup", "\\operatorname*{\\overline{lim}}" },
			{ "operatornamewithlimits", "\\operatorname*{#1}" },
			{ "bra", "\\mathinner{\\langle{#1}|}" },
			{ "ket", "\\mathinner{|{#1}\\rangle}" },
			{ "braket", "\\mathinner{\\langle{#1}\\rangle}" },
			{ "Bra", "\\left\\langle#1\\right|" },
			{ "Ket", "\\left|#1\\right\\rangle" },
			{ "mathstrut", "\\vphantom{(}" },
			{ "underbar", "\\underline{\\text{#1}}" },
			{ "angln", "{\\angl n}" },
			{ "newline", "\\\\" },
			{ "arraystretch", "1" },
			{ "TeX",
			  "\\text{\\textrm{T}\\kern-.1667em\\raisebox{-.5ex}{E}"
			  "\\kern-.125emX}" },
			{ "LaTeX",
			  "\\text{\\textrm{L}\\kern-.36em\\raisebox{.21em}{\\scriptsize "
			  "A}\\kern-.15em\\TeX}" },
			{ "KaTeX",
			  "\\text{\\textrm{K}\\kern-.17em\\raisebox{.21em}{\\scriptsize "
			  "A}\\kern-.15em\\TeX}" },
			{ "AA", "\\text{\\r{A}}" },
			{ "aa", "\\text{\\r{a}}" }
		};
		// The first name is short for the second.
		const auto alias = [&](const char* list)
		{
			const auto words =
			  QString::fromUtf8(list).split(' ', Qt::SkipEmptyParts);
			for (qsizetype i = 0; i + 1 < words.size(); i += 2)
				table.insert(words.at(i), '\\' + words.at(i + 1));
		};
		alias(
		  "alef aleph alefsym aleph bull bullet clubs clubsuit "
		  "diamonds diamondsuit hearts heartsuit spades spadesuit "
		  "Dagger ddagger empty emptyset exist exists image Im infin infty "
		  "isin in lang langle rang rangle plusmn pm real Re sdot cdot "
		  "sub subset sube subseteq supe supseteq thetasym vartheta weierp wp "
		  "harr leftrightarrow hArr Leftrightarrow Harr Leftrightarrow "
		  "lrarr leftrightarrow lrArr Leftrightarrow Lrarr Leftrightarrow "
		  "larr leftarrow lArr Leftarrow Larr Leftarrow rarr rightarrow "
		  "rArr Rightarrow Rarr Rightarrow uarr uparrow uArr Uparrow "
		  "Uarr Uparrow darr downarrow dArr Downarrow Darr Downarrow "
		  "coloncolon dblcolon colonequals coloneqq coloncolonequals Coloneqq "
		  "colonminus coloneq coloncolonminus Coloneq equalscolon eqqcolon "
		  "equalscoloncolon Eqqcolon minuscolon eqcolon "
		  "minuscoloncolon Eqcolon coloncolonapprox Colonapprox "
		  "coloncolonsim Colonsim Bbb mathbb frak mathfrak bold mathbf");
		for (const auto* name :
			 { "Gamma",	  "Delta", "Theta", "Lambda", "Xi", "Pi", "Sigma",
			   "Upsilon", "Phi",   "Psi",	"Omega" })
			table.insert("var" + QString(name),
						 "\\mathit{\\" + QString(name) + "}");
		const auto letters = [&](const char* list, const QString& font)
		{
			const auto words =
			  QString::fromUtf8(list).split(' ', Qt::SkipEmptyParts);
			for (qsizetype i = 0; i + 1 < words.size(); i += 2)
				table.insert(words.at(i),
							 '\\' + font + '{' + words.at(i + 1) + '}');
		};
		letters("Alpha A Beta B Epsilon E Zeta Z Eta H Iota I Kappa K Mu M "
				"Nu N Omicron O Rho P Tau T Chi X",
				"mathrm");
		letters("R R reals R Reals R N N natnums N Z Z cnums C Complex C",
				"mathbb");
		return table;
	}();
	return all;
}
} // namespace tex
