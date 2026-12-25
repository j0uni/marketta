# Marketta

Marketta is a desktop Markdown editor for local files. Write with headings, tables, and images displayed in place, then switch to the Markdown source without losing your cursor position or undo history. You can work offline without an account.

![Marketta showing a trail guide with a document outline, a coastal illustration, and an interactive packing list](.github/assets/marketta.png)

## Main features

- **Write and format** headings, lists, quotes, links, code blocks, and local images. Click an image to edit its Markdown.
- **Write without leaving the keyboard.** Type `/` on an empty line to insert a block, or `:` and two letters to pick an emoji. Brackets, quotes, and Markdown markers close themselves. Select text to format it from a small bar, or drag a block, table row, or column by its handle.
- **Organize notes** in tabs or separate windows. Browse a folder tree, open recent files, and jump between headings in the outline.
- **Manage files** in the sidebar. Open several folders in one window, and right-click to create, rename, move, copy, paste, or trash notes and folders. Nothing is ever replaced. Sort files in **View → Sort Files**, and drag an opened file to move its tab.
- **Look before you open.** A click on a file in the sidebar shows it in a tab with an italic name, which the next click reuses. Edit the note or double-click its tab to keep it. Right-click a tab to close others, rename the note, or copy its path.
- **Place the outline** in the sidebar or, with **View → Outline on the Right**, in a column of its own beside the files.
- **Go anywhere** with the keyboard. **File → Open Quickly** finds a note by name and **View → Command Palette** runs any command. Change shortcuts in **Help → Keyboard Shortcuts**, which warns about conflicts.
- **Find text** across open notes, recent files, and your folders with their subfolders. Results list every matching line, and `.gitignore` files are respected. Match case, whole words, or regular expressions, also when replacing in a document, where `\1` or `$1` stands for a group.
- **Customize the editor** with 39 light and dark themes, zoom, full screen, and read-only mode. **Themes → Follow System Theme** switches between a light and a dark theme with the system. Focus Mode dims the surrounding text. Typewriter Mode keeps the current line near the center of the window.
- **Track progress** with word, character, and line counts. Select a passage to count its words and characters, or set your reading speed to estimate reading time.
- **Set it up your way** in **Preferences**, with fonts, text size, line height and width, line numbers, and right-to-left text. Every change except the language applies at once, and a search field finds the setting you need.
- **Use it in your language.** Marketta follows the language of the system: English, Chinese (Simplified and Traditional), Dutch, French, German, Italian, Japanese, Korean, Polish, Portuguese, Russian, Spanish, or Turkish. Corrections are welcome in [src/translations](src/translations/README.md).
- **Print or export** a document as PDF, HTML with or without styles, or plain text. Exports follow CommonMark and GitHub Flavored Markdown, including nested lists, footnotes, alerts, reference links, and emoji names such as `:tada:`. Raw HTML keeps formatting tags only, so an exported note cannot run scripts. **File → Export → Export Options** sets the paper, margins, fonts, heading numbers, a table of contents, headers and footers, and one of three export themes. Add your own themes as CSS files with **File → Export → Open Export Themes Folder**, or a style sheet for every export with **Custom Style Sheet**.

## Special capabilities

- **Interactive tasks.** Click a checkbox to update the Markdown. Press Return to continue the list or Return on an empty item to finish it.
- **Table editing.** Type `| Stop | Distance |` and press Return to create a table. Click a cell to edit it in place. Tab and Shift+Tab move between cells, and Tab in the last cell adds a row. Use **View → Source Code Mode** to edit the pipe syntax.
- **Table of contents.** Put `[TOC]` on its own line to preview the first 20 headings as clickable entries.
- **Extended syntax.** The editor styles front matter, footnotes, reference links, plain web addresses, `H~2~O` and `x^2^`, underlined headings, emoji names, and alerts such as `> [!NOTE]`. Command-click a link or footnote to follow it. Links such as `#place` also reach `<a name="place">`. Letter and Roman lists, `>>>` quotes, and `{+added+}` and `{-removed-}` text can be turned on in the preferences.
- **HTML blocks.** Tables, centered text, `<details>`, and other formatting tags appear as they will in an export. Click one to edit its source.
- **Code.** Fenced blocks are colored for about 40 languages, from C++ and Python to YAML and diffs, in the editor, PDF, and styled HTML.
- **Folding.** Point at a heading and click the arrow at its right edge, or choose **View → Fold Section**, to hide the text below it. Folding never changes the file.
- **Math.** Write `$x^2$` in a line or put a formula between `$$` lines. Marketta typesets nearly all the TeX that KaTeX supports offline, in the editor, PDF, and HTML: environments such as `align` and `cases`, macros within a formula, colors, `\tag`, and chemistry with `\ce` and `\pu`. Formulas between `\(` and `\)` or `\[` and `\]` can be turned on in the preferences. A formula with a command it does not know is shown with plain symbols instead.
- **Formatted copy and paste.** Copy from the writing view to put both Markdown and formatted HTML on the clipboard. Paste HTML to convert it to Markdown.
- **Your source stays yours.** Marketta saves the characters you typed and nothing else. List markers, hard wraps, line endings, and a missing final newline stay as they were, even in files with mixed line endings.
- **Recovery.** Marketta keeps a private copy of unsaved changes, also for notes that were never saved, and offers it after a crash. Saving or discarding the changes removes the copy.
- **Pictures.** Point at an image on its own line to align, resize, or edit it, and open images and diagrams in a viewer with zoom. Sizes and alignment are kept in the Markdown and in exports.
- **Pasted images.** Paste an image from the clipboard to store it in an `assets` folder beside the note and link to it. Existing files are never replaced. Images in a note without a file are kept until you save it. The **Format** menu changes the folder and can also copy images you drop or insert.
- **Autosave and conflict detection.** After the first manual save, Auto Save saves a note five minutes after your last change. Set another delay in **Preferences**. When another program changes an open file, Marketta loads the new version if you have no unsaved changes and otherwise asks which version to keep.
- **Sessions.** The next start brings back your windows, tabs, and cursor positions. Turn this off in **File → Restore Windows at Startup**.

### Spelling on macOS

Turn on **Edit → Check Spelling** to mark misspelled words with the system's checker and dictionaries. Right-click a word for suggestions. Code, formulas, and addresses are skipped. Other platforms do not have this command.

### Diagrams on macOS

Open this README in Marketta and click the diagram to edit its source. Change a label, then move the cursor outside the block to see the updated diagram.

```mermaid
flowchart LR
    A[North Bay] --> B[The dunes]
    B --> C[Beacon Point]
    C -->|Return by the ridge| A
```

**Paragraph → Mermaid Diagram** offers ten templates, including flowcharts, sequence diagrams, Gantt charts, and mind maps. The renderer works offline without a browser or Node.js. PDF and HTML exports include rendered diagrams as images. Plain-text exports keep the diagram instructions.

Code blocks named `flowchart` and `sequence` use the simpler syntax of flowchart.js and js-sequence-diagrams. A `vega-lite` block draws a chart from the data inside it. Marketta refuses charts that load data from a file or an address.

Other platforms keep these blocks editable as Markdown. On macOS, Marketta previews up to 32 diagrams per document, with a limit of 50,000 characters per diagram.

### Network use

Marketta contacts no server until you turn on one of these in **Preferences**:

- **Remote images** loads pictures from the web addresses in your notes.
- **PlantUML** sends the text of `plantuml` blocks to the server you enter, which returns the picture.
- **Uploads** hand your images to a [PicGo](https://github.com/Molunerfinn/PicGo) program that you choose.

## Download

Packages for macOS 13 or newer, Linux, and Windows (64-bit) are on the [releases page](https://github.com/j0uni/marketta/releases). They contain Qt, so nothing else needs to be installed.

- **macOS** (Apple silicon and Intel): unpack the file and move Marketta to your Applications folder. The app is not notarized by Apple, so macOS blocks the first start. Allow it in **System Settings → Privacy & Security** with **Open Anyway**.
- **Linux** (x86-64): unpack the file and run `bin/marketta`. It is built on Ubuntu 24.04 and needs a system of about the same age or newer.
- **Windows** (x86-64): unpack the file and run `bin\marketta.exe`. The program is not signed, so Windows may warn before the first start.

`SHA256SUMS` on the same page has the checksums.

## Build and run

Marketta requires a C++20 compiler, CMake 3.25 or newer, and Qt 6.5 or newer with Widgets, Print Support, and Test. Qt Network is optional. Without it, remote images and PlantUML are not available.

On macOS, install the Xcode command line tools and use Homebrew for the dependencies.

```sh
brew install cmake qtbase
```

Clone the repository, build the editor, and open this README.

```sh
git clone https://github.com/j0uni/marketta.git
cd marketta
cmake --preset local
cmake --build --preset local --parallel
./build/local/bin/marketta README.md
```

On Linux and Windows, use GCC (on Windows, the MinGW version of Qt and its compiler). Many Linux distributions have an older Qt than 6.5. The [build workflow](.github/workflows/build.yml) shows the exact steps for each system.

If CMake cannot find Qt, set `CMAKE_PREFIX_PATH` to your Qt installation directory before configuring.

Run `./build/local/bin/marketta` without arguments to start with a blank note. Choose **Help → Example Document** to try the illustrated trail guide. Check an item in the packing list, then choose **View → Source Code Mode** to see how the Markdown changed.

## Working with files

- Marketta opens UTF-8, UTF-16, and Windows-1252 (Latin-1) files, and with a Qt that includes ICU also Cyrillic, Greek, Chinese, Japanese, Korean, and other encodings. The macOS package on the releases page has no ICU, but a build with Homebrew does. Marketta recognizes the Cyrillic and East Asian encodings. For the rest, choose **File → Reopen with Encoding**. **Save with Encoding** changes the encoding and refuses when a character would be lost. Files can have up to 8 MiB with at most 250,000 line breaks. A Windows CRLF pair counts as one break. Files keep their encoding when you save them. Edits can take a saved file beyond these limits, so split large documents before saving if you need to reopen them.
- The table editor supports up to 64 columns and 1,000 body rows. Wider rows remain editable as Markdown.
- The editor loads local images, and remote ones only when you allow them. Without that, HTML exports turn remote images into links. They retain relative image paths, so keep linked images alongside the exported document.

### Open With on macOS

The build makes `build/local/bin/Marketta.app`. Copy it to your Applications folder and start it from there, so that Finder keeps finding it:

```sh
cp -R build/local/bin/Marketta.app /Applications/
```

Finder then lists Marketta under **Open With** for Markdown and text files. The first start asks once whether Markdown files should always open in it. To decide later, choose **File → Make Default for Markdown Files**. Files opened from Finder go to the window that is already open. The copy still uses the Qt installed by Homebrew, so it does not run on a Mac without it.

### Pandoc

With [Pandoc](https://pandoc.org) installed and turned on in the settings, **File → Import** converts other documents to a new note and **File → Convert with Pandoc** writes Word, OpenDocument, EPUB, LaTeX, and other files. Pandoc runs on your computer. Pictures on the web become links unless remote images are allowed.

### Command line

`marketta notes.md folder` opens notes and folders. A name without a file starts a note that is saved there. Add `--read-only` to open the notes without allowing changes, `--new-window` to skip the last session, `--safe` to ignore changed shortcuts, `--user-data-dir` to keep settings elsewhere, and `--help` to list all options.

## Status and limitations

Marketta 1.0 is developed and used on macOS. The Linux and Windows versions are new: the tests pass on Linux, and Windows has had little testing. Please report what does not work.

- Diagrams, charts, and spelling work on macOS only.
- Right-to-left text is supported, but HTML tables are not mirrored in it.
- Equations are not numbered automatically. Use `\tag` instead.
- The translations were written with AI and have not been checked by native speakers.

## Tests and contributions

Run `ctest --preset local` after building. See [Contributing](CONTRIBUTING.md) for formatting, sanitizer checks, and bug reports.

## License

Marketta is available under the [MIT License](LICENSE). See [Credits](CREDITS.md) for dependencies and third-party notices.
