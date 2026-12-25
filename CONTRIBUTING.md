# Contributing to Marketta

## Report a bug

Open an issue with the steps to reproduce the problem, what you expected, and what happened. Include your operating system and Qt version. For rendering problems, a small Markdown sample helps. Remove private text and file paths before sharing it.

## Make a change

Follow the [build instructions](README.md#build-and-run). Keep changes focused and add a regression test in `tests/` when fixing a bug. `safety_tests.cpp` covers saving and recovery, `export_tests.cpp` HTML and PDF, and `writing_tests.cpp` the editor. Describe how you tested the change in your pull request.

Every text that a user sees goes through `tr()`. After changing one, run `python3 tools/translations.py update`. The [guide for translations](src/translations/README.md) explains the format and how to add a language.

The repository uses `.clang-format` for C++, Objective-C++, and headers. Run the following from the repository root with clang-format on your path.

```sh
clang-format -i src/*.cpp src/*.h src/*.mm tests/*.cpp
clang-format --dry-run --Werror src/*.cpp src/*.h src/*.mm tests/*.cpp
```

## Run the tests

```sh
cmake --build --preset local --parallel
ctest --preset local
```

CTest runs Qt offscreen with a temporary settings profile. On Windows, the tests open real windows, because Qt has no fonts offscreen there. GitHub Actions builds and tests the editor on macOS, Linux, and Windows for pull requests and pushes to `main`, and keeps the packages for download.

## Make a release

Set the version in `project()` in `CMakeLists.txt`, in `src/main.cpp`, and in the text of **About Marketta** in `src/menus.cpp`. Then push a tag with the same version, such as `v1.0`. The workflow makes a draft release with the packages. Try them, then publish the draft.

To make a package on your own computer, run `cmake --install build/local --prefix "$PWD/dist"` after building. Use a Qt from qt.io for packages that go to other people.

## Check with sanitizers

On macOS, use the checked preset with Clang to run AddressSanitizer and UndefinedBehaviorSanitizer. The same build produces a compilation database for clang-tidy.

```sh
cmake --preset checked
cmake --build --preset checked --parallel
ctest --preset checked
clang-tidy -p build/checked src/*.cpp src/*.mm tests/*.cpp
```

For changes to diagram rendering, run the cancellation and editing tests under ThreadSanitizer in a separate build.

```sh
cmake --preset local -B build/tsan -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer" \
  -DCMAKE_OBJCXX_FLAGS="-fsanitize=thread -fno-omit-frame-pointer"
cmake --build build/tsan --parallel
QT_QPA_PLATFORM=offscreen ./build/tsan/bin/writing_tests diagramCancellation diagramEditing windows
```

To check startup, rendering, and shutdown together, capture the example document in an isolated window.

```sh
QT_QPA_PLATFORM=offscreen ./build/local/bin/marketta --screenshot build/marketta.png
```

After changing the editor's display, open `tests/fixtures/scenarios.md` and scroll through it. It covers headings, inline formats, lists, quotes, tables, code, math, images, and diagrams.

```sh
./build/local/bin/marketta tests/fixtures/scenarios.md
```
