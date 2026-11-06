# 《通用规范汉字表》顺序数据

`general_standard_characters.txt` 来自：

https://github.com/jaywcjlove/table-of-general-standard-chinese-characters

文件共 8105 行，每行一个汉字，并保留《通用规范汉字表》中的顺序：

- 第 1 至 3500 行：一级字表
- 第 3501 至 6500 行：二级字表
- 第 6501 至 8105 行：三级字表

该数据仓库使用 MIT License：

```text
MIT License

Copyright (c) 2026 小弟调调

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

# 《通用规范汉字字典》读音数据

`Unihan_Readings_TGHZ2013.txt` 是从 Unicode Unihan 数据库的
`Unihan_Readings.txt` 中提取的 `kTGHZ2013` 属性行，来源为：

https://www.unicode.org/Public/UCD/latest/ucd/Unihan.zip

当前快照为 Unicode 18.0.0（2026-07-31）。`kTGHZ2013` 收录《通用规范
汉字字典》（商务印书馆，2013）中的汉语拼音读音，共覆盖 8105 个汉字。
文件只保留原始注释头和 `kTGHZ2013` 数据行；字段含义见：

https://www.unicode.org/reports/tr38/#kTGHZ2013

该数据使用 Unicode License V3，许可全文见 `UNICODE-LICENSE.txt`。
