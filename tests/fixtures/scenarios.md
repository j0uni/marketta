# Rendering scenarios

Open this file to check how Marketta displays each feature. Every section states what to expect.

[TOC]

## Headings

# Level 1
## Level 2
### Level 3
#### Level 4
##### Level 5
###### Level 6

## Inline formats

**Bold**, __bold__, *italic*, _italic_, ~~struck out~~, ==highlighted==, <u>underlined</u>, `inline code`, $x^2$ and a [link](https://example.com).

A paragraph with snake_case_name, 2 * 3 * 4 and an unclosed **marker stays as typed. Accents and symbols: äö å é, 日本語, العربية, 🎉 and →.

A long paragraph wraps inside the page. It has **bold words**, `code_that_is_long_enough_to_matter` and [a link with several words](https://example.com/a/very/long/address/that/is/hidden) so that hidden markers fall near the line breaks, and every line still starts at the left edge of the page.

Averylongunbrokenwordabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij

## Lists

Wrapped lines align with the text of the item, not with the marker.

- Short item
- This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
- `0x123456789` starts with code. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page, **with bold** and `0x987654321`.
  - Nested with two spaces. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
    - Nested with four spaces. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
	- Nested with a tab. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
* Star marker. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
+ Plus marker. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
-	Tab after the marker. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.

1. First numbered item
2. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
10. Two digits. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
100. Three digits. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
3) Parenthesis. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.

- [ ] Open task. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
- [x] Finished task. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.
  - [ ] Nested task. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page.

An empty item follows.

- 

## Quotes

> Short quote

> Wrapped quote. This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page. The text stays to the right of the bar on every line.

## Tables

### Long cells

Cells wrap. No text is cut off, and the right border is visible.

| Operation | Notes |
| --- | --- |
| Indentation | 0x123456789 changes the level of the item and restores the selection after the view has processed the change, which can take up to 50 ms in a large document. The last word is END. |
| Copy | First-time setup 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, 0x123456789, END |
| Find and replace | Short |
| No spaces | 0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/0x123456789/END |

### Alignment and formats

| Left | Center | Right |
| :--- | :---: | ---: |
| a | b | c |
| This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page. | This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page. | This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page. |
| **bold** and `code` | [link](https://example.com/a/long/address/that/is/hidden/in/the/table) | escaped \| pipe |
|  | empty cells |  |

### Twelve columns

| Column 1 | Column 2 | Column 3 | Column 4 | Column 5 | Column 6 | Column 7 | Column 8 | Column 9 | Column 10 | Column 11 | Column 12 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| value 1 | value 2 | value 3 | value 4 | value 5 | value 6 | value 7 | value 8 | value 9 | value 10 | value 11 | value 12 |

### One column

| Only |
| --- |
| This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page. |

### Compact source

|A|B|
|-|-|
|1|2|

## Code

```cpp
// Comment
int main() {
	const auto text = "string";
	return 42; // This item is long enough to wrap onto at least one more line in a normal window, because it keeps going well past the right edge of the page
}
```

~~~
- not a list
| not | a table |
~~~

## Math

$$
\frac{a}{b} + \sqrt{x^2} = \alpha_1
$$

## Rules

Above the rule

---

Below the rule

## Images

![Gradient](data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAPAAAABQCAMAAAAQlwhOAAAA8FBMVEUvf8ExgMA0gL82gb05grw7grs+g7pAhLlDhLdFhbZIhrVKh7RNh7NPiLFSibBUia9Xiq5Zi61ci6tejKphjaljjahmjqdoj6Vrj6RtkKNwkaJykaF0kp93k555lJ18lJx+lZuBlpmDlpiGl5eImJaLmJWNmZOQmpKSmpGVm5CXnI6anI2cnYyfnouhnoqkn4imoIepoIaroYWuooSwo4Kyo4G1pIC3pX+6pX68pny/p3vBp3rEqHnGqXjJqXbLqnXOq3TQq3PTrHLVrXDYrW/arm7dr23fsGzisGrksWnnsmjpsmfss2butGTxtGPztWKlVeZ7AAAA0klEQVR42uXBB0IBAABA0S9URqKsMpPRMlpESsgoyv1v4yD/PbAJyHAgQ1CGkAxhGQ5lOJLhWIaIDFEZYjLEZTiRISHDqQxJGVIynMlwLkNahowMWRlyMuRluJDhUoaCDEUZSjKUZajIUJXhSoaaDNcy1GVoyNCUoSXDjQy3MtzJcC/DgwxtGToydGXoyfAow5MMzzK8yPAqQ1+GgQxvMgxlGMnwLsNYhg8ZPmWYyPAlw1SGmQxzGb5lWMiwlGElw1qGHxl+ZdjIsJXhT4Z/GXYye3z9kyZf8/7aAAAAAElFTkSuQmCC)

The next image is missing, so only its description is displayed.

![Missing](missing.png)

## Mermaid

```mermaid
flowchart LR
	Open --> Edit --> Save
```

```mermaid
flowchart LR
	this is not valid -->
```

## End

The last paragraph.
