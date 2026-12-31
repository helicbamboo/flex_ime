# Third-Party Notices

Flex IME's own source code is licensed under the MIT License. See
[LICENSE](LICENSE).

## Qt 6

The application uses Qt 6 Core, Gui, and Widgets, and uses `windeployqt` when
packaging a Windows build. Qt is not vendored in this repository; users must
install a compatible Qt build separately.

Qt is offered under commercial, GPLv3, and LGPLv3 licensing terms. Anyone
distributing binaries that include Qt libraries must comply with the applicable
Qt license, including its notice, source-availability, and relinking
requirements where relevant.

- Project: <https://www.qt.io/>
- Licensing information: <https://doc.qt.io/qt-6/licensing.html>

## pypinyin 0.55.0

The vendored `pypinyin` package under `tools/python_vendor/pypinyin/` is used
when regenerating the initial dictionary. It is licensed under the MIT License.

- Project: <https://github.com/mozillazg/python-pinyin>
- License text:
  [`tools/python_vendor/pypinyin-0.55.0.dist-info/licenses/LICENSE.txt`](tools/python_vendor/pypinyin-0.55.0.dist-info/licenses/LICENSE.txt)

## General Standard Chinese Characters order data

`tools/reference/general_standard_characters.txt` comes from
<https://github.com/jaywcjlove/table-of-general-standard-chinese-characters>
and is licensed under the MIT License. The source URL, provenance, and license
text are recorded in [`tools/reference/SOURCE.md`](tools/reference/SOURCE.md).

## Unicode Unihan data

`tools/reference/Unihan_Readings_TGHZ2013.txt` is extracted from the Unicode
Unihan database and is distributed under the Unicode License V3. See
[`tools/reference/UNICODE-LICENSE.txt`](tools/reference/UNICODE-LICENSE.txt)
and [`tools/reference/SOURCE.md`](tools/reference/SOURCE.md).

- Project: <https://www.unicode.org/>
- Unihan data: <https://www.unicode.org/Public/UCD/latest/ucd/Unihan.zip>

## Build-only tools

CMake, Ninja, and MinGW-w64 are used to build the application but are not
vendored in this repository. They remain subject to their respective licenses.
