# 字库和拼音表

固件和主机测试都直接使用 `assets/` 的只读数据。常规构建不需要上游工作树，不在设备上解析文本词表，也不在 SD 卡上安装字体。版本和许可见 [NOTICE.md](../NOTICE.md)。

需要重建时，在仓库根目录用 Python 3、C++17 编译器和 FreeType 2.13.2（本次用 freetype-py 2.5.1 的 macOS arm64 wheel）执行以下命令。生成器会校验词表和字体的 SHA-256，双拼和布局请使用同一版本的手自笔录。

```sh
python3 -m pip install freetype-py==2.5.1
python3 scripts/build_assets.py --shouzibilu ~/git/shouzibilu \
  --font ~/git/source-han-mono/Regular/OTC/SourceHanMonoSC-Regular.otf
git diff --stat -- assets
```

拼音表按词长分成六段，每段按音节编号序列排序，同音词按分数降序。记录由 N 个音节编号、N 个 Unicode 基本区汉字和一个分数组成，全部是小端 16 位数。分数最高位为 1 表示禁止自动拼句。音节编号从 1 开始，0 表示无效。双拼表按首键 a–z、次键 a–z 和分号索引。改格式时同步生成器、读表代码和测试。

字体每行从最高位开始，1 为墨点。窄字符 12×24，宽字符 24×24，行末按字节补齐。`font.inc` 记录每段 Unicode 范围、起始字节和行跨度。点阵库包含基本汉字区 U+4E00–U+9FFF、ASCII 及常用标点等。缺字时编辑器仍保留原文。
