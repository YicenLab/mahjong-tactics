# Tactics Sans SC: bundled Chinese text faces

## 一、Origin and license

These Regular and Bold faces are modified character subsets of the official [Noto Sans CJK SC release Sans2.004](https://github.com/notofonts/noto-cjk/tree/523d033d6cb47f4a80c58a35753646f5c3608a78), commit `523d033d6cb47f4a80c58a35753646f5c3608a78`. The static Simplified Chinese faces are from `Sans/OTF/SimplifiedChinese/` in that release, not from a local OS installation.

Copyright 2014-2021 Adobe (http://www.adobe.com/). Noto is a trademark of Google Inc. Both subsets remain licensed under the SIL Open Font License, version 1.1. Distribute the unmodified upstream [OFL.txt](OFL.txt) and this notice with the fonts. Original copyright, authorship and license records are also retained in the fonts. The new family name identifies a downstream subset, not an upstream release or endorsement.

| Input in release | SHA-256 |
| --- | --- |
| [NotoSansCJKsc-Regular.otf](https://raw.githubusercontent.com/notofonts/noto-cjk/523d033d6cb47f4a80c58a35753646f5c3608a78/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf) | `2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b` |
| [NotoSansCJKsc-Bold.otf](https://raw.githubusercontent.com/notofonts/noto-cjk/523d033d6cb47f4a80c58a35753646f5c3608a78/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Bold.otf) | `b5f0d1a190a7f9b43c310a8850630af12553df32c4c050543f9059732d9b4c0a` |
| [LICENSE](https://raw.githubusercontent.com/notofonts/noto-cjk/523d033d6cb47f4a80c58a35753646f5c3608a78/LICENSE) | `6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2` |

## 二、Coverage and budget

| Distributed file | Bytes | Mapped Unicode scalars | SHA-256 |
| --- | ---: | ---: | --- |
| [TacticsSansSC-Regular.otf](TacticsSansSC-Regular.otf) | 1,828,036 | 7,517 | `0b3b2d7d2ee780b98932e1f0f57078508989ed588034214619bae6af30cc4698` |
| [TacticsSansSC-Bold.otf](TacticsSansSC-Bold.otf) | 1,038,792 | 4,544 | `4f44633176838c621d139fed0f6a6b1ed77ba9864449875e758d990223a84ab2` |

[Regular ranges](unicodes-Regular.txt) and [Bold ranges](unicodes-Bold.txt) enumerate the exact `cmap` entries. The starting set is the shipped source/notes/puzzle filenames and text (`src/**/*.{cpp,hpp}`, `data/**/*.md`, `data/puzzles/**/*.json`), plus Dear ImGui 1.91.9's Simplified Chinese common range and GB2312 level 1. Regular adds GB2312 level 2 for body prose. For optional ranges only codepoints mapped by the original face were retained. This is not a general-purpose font for arbitrary external documents or every possible AI response. The headless glyph tests compare all shipped non-ASCII text against the actual baked fonts.

The host supplies its read-only `data/fonts` path, independent of the working directory. Desktop keeps the installed system face when available. The mobile preset prefers the bundled face and caps font scale at 1.45× for the 4096-pixel texture budget. Rendering needs only the OTF files, not a network connection or font tools.

## 三、How the subsets were made

FontTools 4.59.2 was used offline with the two pinned source files. Starting from the two manifests, the equivalent `pyftsubset` options are `--unicodes-file=<manifest> --layout-features= --drop-tables+=GDEF,GPOS,GSUB,VORG,vhea,vmtx --name-IDs=* --name-languages=* --name-legacy --notdef-outline --no-recalc-timestamp`. CFF outlines, widths and hinting were retained. Vertical and shaping tables are not consumed by this ImGui/stb_truetype renderer.

The downstream name table family and full names (IDs 1, 4 and 16 where present) and CFF names were changed to `Tactics Sans SC` / `TacticsSansSC-<weight>`. Name ID 3 is `2.004;TacticsSubset;TacticsSansSC-<weight>`, ID 5 is `Version 2.004; Tactics character subset`, and ID 6 matches the downstream PostScript name. Keep the original SFNT timestamps and notices when saving. An update must verify the new SFNT `cmap` against the current project text, record new checksums and pass the real atlas tests before distribution.
