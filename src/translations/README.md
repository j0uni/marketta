# Translations

Each language is one UTF-8 file here, named by its code: `de.txt`, `zh-CN.txt`. The app has a name for these codes: de en es fr it ja ko nl pl pt ru tr zh-CN zh-TW. `pt` is Brazilian Portuguese. For another language, add its name to `languages()` in `src/translation.cpp`.

`en.txt` is the list of all English texts. `tools/translations.py update` writes it from the sources, so do not add texts there by hand.

## Add or finish a language

Python 3 is enough for the tool. Run it from the root of the project.

```sh
python3 tools/translations.py add de       # makes de.txt, or adds new texts to it
python3 tools/translations.py check de     # counts the texts and lists mistakes
cmake --build --preset local
mkdir -p build/pictures
MARKETTA_PICTURES=$PWD/build/pictures QT_QPA_PLATFORM=offscreen build/local/bin/translation_tests
```

The test opens the windows, dialogs and menus in every language of the build, and fails when a text is cut. Look at its pictures too, such as `build/pictures/de-preferences-0.png`.

To use the app in a language, start it with `--language de`. The option also takes the path of a file, which needs no build: `--language src/translations/de.txt`. In Preferences > General the language appears once its file is in the build.

An empty text shows in English, so an unfinished file works.

`add` keeps your translations. It drops texts that the app no longer has and prints them, so you can reuse the words.

## Format

```
# Menu (menus.cpp)
en: &File
to: &Datei

# Sidebar, search or word count (window.cpp)
en: %n word(s)
one: %n Wort
other: %n Wörter

# Menu (appearance.cpp)
en: Light
context: themes
to: Hell
```

- An empty line ends a text. Lines with `#` say where the text appears.
- `en:` and `context:` find the text. Never change them. The same English word can appear with several contexts, and each has its own translation.
- `to:` is the translation, on one line. Write quotation marks as they are, a line break as `\n` and a backslash as `\\`.
- Texts with `%n` have a line for each form of the number instead of `to:`.

| Languages | Forms |
| --- | --- |
| ja ko tr zh-CN zh-TW | `other` for every number |
| de en es it nl | `one` for 1, `other` for the rest |
| fr pt | `one` for 0 and 1, `other` for the rest |
| pl | `one` for 1, `few` for 2–4, 22–24 and so on, `many` for the rest |
| ru | `one` for 1, 21, 31, `few` for 2–4, 22–24, `many` for the rest |

## Rules

- `%1`, `%2` and `%n` stand for a name or number. Keep all of them. Their order is free. `one` may leave `%n` out where it only means 1.
- `&` marks the letter that opens a menu from the keyboard on Windows and Linux. Put it before a letter of your word, and use different letters in one menu. Chinese, Japanese and Korean usually write `文件(&F)`. You can also leave it out. `&&` is the character &.
- Keep `…` at the end, and the same number of `\n`.
- Do not translate Markdown, HTML, `{page}`, `${filename}`, file formats, names of programs, or Marketta.
- Use the words of your system: what macOS and Windows call Preferences, Quit, Paste or Trash in your language. The names of the buttons and keys follow it as well.
- A title in capitals, such as OUTLINE, is a text of its own. Use capitals only if your language does that.
- Be short, plain and calm. English is casual but never funny. Address the reader the way good editors do in your language, and stay with one form.
- English writes menu commands and buttons with capitals, Like This. Follow the habit of your language instead.
- Quotation marks, spaces before punctuation and the like follow your language.
- When a text names a command, use the same words as the command itself.
- Up to 40% more length than in English fits everywhere. Longer words can be cut in the sidebar, the find bar and the tabs of dialogs, so look at them.

The app writes dates and decimal numbers in the form of the language. What goes into a note or an exported file stays English, and so does the help of the command line.

## Words to keep the same

Choose one word for each of these before you begin, and keep a list.

| English | Meaning |
| --- | --- |
| note | A Markdown document. Not a footnote and not the alert "Note". |
| tab | An open note at the top of the window. The Tab key is another thing. |
| window | A window of the app. |
| sidebar | The panel on the left. It shows the outline, files, file tree or search. |
| outline | The list of the headings in a note. |
| file tree | Folders and files as a tree. |
| folder | What a file manager shows, not "directory". |
| heading | A title in the text, level 1 to 6. |
| paragraph | A block of ordinary text. Also the menu for all blocks. |
| block | Any part of a note between empty lines: a paragraph, list, table or quote. |
| quote | A block with `>` before its lines. |
| alert | A colored quote with a title, such as Note, Tip, Important, Warning and Caution. Use the names GitHub shows, or plain words. It is not an alarm. |
| task list | A list with check boxes. |
| code block | Lines of code in their own box. |
| fence | The line of ``` or ~~~ around a code block. |
| inline code | Code within a sentence. |
| formula | Mathematics written in LaTeX. |
| diagram | A picture drawn from a code block, such as Mermaid. |
| footnote | A numbered remark at the end of a note. |
| front matter | Settings in YAML at the top of a note. Keep the English term if people do. |
| table of contents | The list of headings that `[TOC]` puts into the text. Not the outline. |
| link, hyperlink | An address behind some words. |
| highlight | Text marked with a color behind it. |
| source code mode | Shows the Markdown text as it is in the file. |
| focus mode | Fades everything but the paragraph you write. |
| typewriter mode | Keeps the line you write in the middle. |
| theme | Colors and fonts of the window. The names of themes stay as they are. |
| export | Write the note in another format. Not "save". |
| recovery copy | What the app keeps in case of a crash. |
| shortcut | Keys that run a command. |

## In the code

Give each text to `tr()` as one whole sentence with `%1` for its parts, and run `tools/translations.py update`. `translation_tests` fails when the list is out of date.

- In a table, use `QT_TR_NOOP("Text")`, or `QT_TRANSLATE_NOOP3("", "Text", "context")` when a word has two meanings, and `tr()` where it shows.
- Write numbers as `tr("%n note(s)", nullptr, count)`, and their English forms into `en.txt` after `update`.
- A comment `//: Label of a button` before the text becomes its hint.
- Commands have an English name in the property `command`. Shortcuts, settings and tests use that one, so never look an action up by `text()`.
- `tools/translations.py unmarked` lists literals that may have been forgotten. The pseudo language in `translation_tests` finds most of them.
