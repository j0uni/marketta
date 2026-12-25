# Credits

The Marketta contributors provide the editor, icons, example document, and illustration under the [MIT License](LICENSE).

## Qt

Marketta uses Qt 6 Widgets and Print Support, and Qt Network when it is available. The test suite uses Qt Test. When you build the editor yourself, these libraries are installed separately and retain their own licenses.

The packages on the releases page contain unmodified Qt 6.10.2 libraries, copyright The Qt Company Ltd. and other contributors, under the [GNU Lesser General Public License 3](third_party/qt/LGPL-3.0.txt), which adds to the [GNU General Public License 3](third_party/qt/GPL-3.0.txt). They are separate files, so you can replace them with your own build. The source is at [download.qt.io](https://download.qt.io/archive/qt/6.10/6.10.2/). Qt also contains [third-party code](https://doc.qt.io/qt-6/licenses-used-in-qt.html). The Linux package has the ICU libraries as well, under the [Unicode License](https://www.unicode.org/license.txt), and the Windows package the runtime libraries of GCC and MinGW-w64.

## Mermaid

The macOS build embeds [Mermaid 13.0.0](https://registry.npmjs.org/mermaid/-/mermaid-13.0.0.tgz), copyright 2014–2026 Knut Sveidqvist. The [unmodified browser bundle](third_party/mermaid/dist/mermaid.min.js) ships with its [MIT license](third_party/mermaid/LICENSE) and [third-party notices](third_party/mermaid/THIRD_PARTY_NOTICES).

## Color schemes

The colors of these themes come from published palettes. Marketta adjusts shades that would be hard to read.

[Ayu](https://github.com/ayu-theme/ayu-colors), [Catppuccin](https://github.com/catppuccin/catppuccin), [cyberdream](https://github.com/scottmckendry/cyberdream.nvim), [Dracula](https://github.com/dracula/dracula-theme), [Everforest](https://github.com/sainnhe/everforest), [Gruvbox](https://github.com/morhetz/gruvbox), [Horizon](https://github.com/jolaleye/horizon-theme-vscode), [Kanagawa](https://github.com/rebelot/kanagawa.nvim), [Material Design](https://m2.material.io/design/color/dark-theme.html), [Monokai Pro](https://monokai.pro), [Nightfox](https://github.com/EdenEast/nightfox.nvim), [Nord](https://github.com/nordtheme/nord), [One Dark](https://github.com/atom/one-dark-syntax), [Oxocarbon](https://github.com/nyoom-engineering/oxocarbon.nvim), [Palenight](https://github.com/whizkydee/vscode-palenight-theme), [Rosé Pine](https://github.com/rose-pine/rose-pine-theme), [Solarized](https://github.com/altercation/solarized), [Synthwave '84](https://github.com/robb0wen/synthwave-vscode) and [Tokyo Night](https://github.com/enkia/tokyo-night-vscode-theme).

## MD4C

HTML, PDF and rich text copies are parsed with [MD4C 0.6.0](https://github.com/mity/md4c/tree/v0.6.0), copyright © 2016-2026 Martin Mitáš. The parser and its entity table are [included](third_party/md4c) with their [MIT license](third_party/md4c/LICENSE.md). The entity table is unmodified. Marketta changes `md4c.c` and `md4c.h`, so that exports agree with its editor:

- New flags: `MD_FLAG_CJKEMPHASIS`, `MD_FLAG_GFMMATH`, `MD_FLAG_BACKSLASHMATH`, `MD_FLAG_DOUBLEBACKSLASHMATH`, `MD_FLAG_INLINEDIFF` (with the spans `MD_SPAN_DIFF_INS` and `MD_SPAN_DIFF_DEL`), and `MD_FLAG_FANCYLISTS` (with the style and parentheses of a list in `MD_BLOCK_OL_DETAIL`).
- `md_is_east_asian` and `md_read_list_mark` are public, and the editor uses them too.
- `~~` and `==` open and close by the flanking rules of `**`, and a single `~` never strikes text out.

## gemoji

The [emoji names](third_party/gemoji/emoji.txt) are generated from the database of [gemoji 4.1.0](https://github.com/github/gemoji/tree/v4.1.0), copyright (c) 2019 GitHub, Inc. It is available under the [MIT license](third_party/gemoji/LICENSE).

## KaTeX fonts

Formulas are drawn with [fonts from KaTeX 0.19.1](https://registry.npmjs.org/katex/-/katex-0.19.1.tgz), copyright (c) 2013-2020 Khan Academy and other contributors. The [unmodified font files](third_party/katex-fonts) ship with their [MIT license](third_party/katex-fonts/LICENSE). Marketta uses none of KaTeX's code.

## Vega and Vega-Lite

The macOS build draws `vega-lite` charts with [Vega 6.4.4](https://registry.npmjs.org/vega/-/vega-6.4.4.tgz) and [Vega-Lite 6.5.0](https://registry.npmjs.org/vega-lite/-/vega-lite-6.5.0.tgz), copyright (c) 2015-2023 University of Washington Interactive Data Lab. The [unmodified browser bundles](third_party/vega) ship with their BSD 3-Clause licenses ([Vega](third_party/vega/LICENSE), [Vega-Lite](third_party/vega/LICENSE-vega-lite)) and [third-party notices](third_party/vega/THIRD_PARTY_NOTICES).
