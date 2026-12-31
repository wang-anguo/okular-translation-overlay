# Okular 双语翻译转换器数据规范

**版本：** 1.0（设计稿）  
**项目：** okular add translate  
**目标环境：** Ubuntu 24.04 / Qt 6 / Okular  
**输入：** Docling JSON、原始 PDF  
**输出：** Okular Manifest、Chapter JSON、排版检查报告

## 1. 项目目标

建立一套从 Docling 文档结构到 Okular 翻译覆盖层的数据转换流程，实现英文 PDF 教材的中文翻译显示。

基本原则：

1. 保留原始 PDF，不修改原始页面内容。
2. 中文译文通过 Okular TranslationBlock 覆盖层显示。
3. 保留英文原文与中文译文之间的逻辑关联。
4. 支持跨页段落、列表、标题、图注和脚注。
5. 公式与图片继续使用原始 PDF 内容；第一版不生成其翻译块。
6. 转换器负责文本结构分析、翻译组织、坐标转换和排版检查。
7. Okular 负责加载翻译数据和绘制译文。

## 2. 输入文件与环境

### 2.1 当前测试文件

原始 PDF：

`~/sky/hit/03_finite_element/A_First_Course_in_the_Finite_Element_Method.pdf`

Docling JSON：

`~/docling/chapter1_25_54_no_ocr/A_First_Course_in_the_Finite_Element_Method.json`

当前测试范围：

- 第一章：Introduction
- PDF 物理页：25–54
- 图书印刷页：1–30
- Docling：2.159.2
- Python：3.14.4
- spaCy：3.8.21
- 英文模型：en_core_web_sm 3.8.0
- Qt：6.10.2

### 2.2 页码定义

| 名称 | 含义 | 起始值 |
|---|---|---:|
| PDF physical page | PDF 物理页码 | 1 |
| book page | 图书印刷页码 | 1 |
| Okular page index | Okular 内部页面索引 | 0 |

映射公式：

```text
bookPage = physicalPage - cover_pages - contents_pages
physicalPage = bookPage + cover_pages + contents_pages
```

当前测试暂时采用 `cover_pages=0`、`contents_pages=24`。这两个值仍是临时配置，正式使用前应根据 PDF 实际封面和目录页数确定。

## 3. 总体数据处理流程

```text
原始 PDF + Docling JSON
          |
          v
      文档结构解析
          |
          v
      阅读顺序重建
          |
          v
      段落与列表识别
          |
          v
      句子切分与页面归属
          |
          v
        整段翻译
          |
          v
       句子组对齐
          |
          v
   TranslationBlock 生成
          |
          v
      bbox 坐标转换
          |
          v
      中文排版与溢出检查
          |
          +------> Chapter JSON
          +------> 排版检查报告
                         |
                         v
                      Manifest
                         |
                         v
                       Okular
```

## 4. Docling 对象处理规则

### 4.1 Label 映射

| Docling label | Okular type | 处理方式 |
|---|---|---|
| text | body | 普通正文，按逻辑段落整段翻译 |
| list_item | body | 每个列表项目独立翻译 |
| section_header | header1 | 独立翻译 |
| caption | body | 独立翻译 |
| footnote | body | 独立翻译 |
| formula | 不生成 | 保留原 PDF |
| page_header | 不生成 | 忽略 |
| page_footer | 不生成 | 忽略 |
| picture | 不生成 | 忽略 |
| group/list | 不生成 | 保留列表逻辑关系 |

### 4.2 标题、图注与脚注

- 第一版所有 `section_header` 统一映射为 `header1`，不根据标题编号推测层级。
- 图注和脚注分别作为独立翻译对象，保留各自 bbox，映射为 `body`。
- 图注翻译不依赖图片对象建立关系。
- 脚注不并入正文。

### 4.3 公式与图片

第一版不翻译公式。公式对象保留在内部阅读流中，作为非语言锚点，用于判断正文连续性。公式的线性化内容 `orig` 可用于上下文验证，但不作为普通正文送入翻译流程。

第一版完全忽略图片位置和图片内容。原 PDF 中的图片继续显示，不生成图片翻译块。

## 5. 阅读顺序与段落识别

### 5.1 阅读顺序

优先使用 Docling 的 `body.children` 顺序。不能仅按照 bbox 坐标排序，因为正文、公式和其他对象可能交错。

阅读流应保留普通文本、公式、列表容器和列表项目之间的顺序关系。

### 5.2 段落边界推断

当 Docling 没有提供明确的段落分组信息时，允许转换器自动推断。依据优先级：

1. Docling 明确提供的逻辑结构。
2. `parent` 关系。
3. `body.children` 阅读顺序。
4. 页面位置与 bbox。
5. 文本标点和语义。

约束：

- 不允许仅凭空间距离合并段落。
- 标题、列表项目和脚注不得随意并入普通正文。
- 公式不能被视为句子结束标志。
- 跨页对象应保持逻辑连续性。
- 无法可靠确定的边界必须标记为 `needs_review`。

转换器内部可记录：

```json
{
  "paragraph_id": "P001",
  "boundary_method": "reading_order_and_bbox",
  "confidence": "medium",
  "status": "needs_review"
}
```

这些字段属于转换器内部数据，不要求写入第一版 Okular JSON。

## 6. 翻译单位与句子对齐

### 6.1 翻译单位

| 内容类型 | 翻译单位 |
|---|---|
| 普通正文 | 逻辑段落 |
| 列表 | 单个列表项目 |
| 标题 | 单个标题 |
| 图注 | 单个图注 |
| 脚注 | 单个脚注 |
| 公式 | 不翻译 |

### 6.2 翻译策略

普通正文采用整段翻译方案：

1. 对完整英文段落进行翻译。
2. 对英文句子与中文译文进行句子组对齐。
3. 必要时允许第二次模型调用完成对齐。
4. 对齐允许多对多：一个英文句子可对应多个中文句子，多个英文句子也可对应一个中文句子。

不允许根据中英文字符数比例直接切分译文。

### 6.3 对齐失败处理

检查英文句子覆盖、中文译文覆盖、顺序、重复和遗漏。失败时可以重试；重试仍失败时，保留完整段落译文并标记人工处理，不强行分配错误的句子对应关系。

## 7. 跨页段落与句子归属

- 同一个逻辑段落可以跨越多个 PDF 页面。
- 每个页面独立生成 TranslationBlock，但共享同一个 `paragraph_id`。
- 一个句子跨页时不拆分，整个句子及其中文译文归属于起始页面。
- 该句子不在下一页重复。
- 同一段落、同一页面内的多个句子合并为一个 TranslationBlock。
- 只有跨页时才生成新的 TranslationBlock。
- 每个块的 `sentence_ids` 只记录实际归属于该块的英文句子。

跨页译文允许在起始页面内扩大显示区域，但不得超出页面边界。空间不足时必须记录排版问题。

## 8. 列表处理

一个 Docling `group` 对应一个逻辑列表；每个 `list_item` 独立翻译、独立生成 TranslationBlock。

列表标记与正文分开保存。转换器内部保留：

- `list_id`
- `list_item_id`
- `list_marker`
- `list_enumerated`

规则：

1. 保留 Docling 原始 marker。
2. 不自动重新编号。
3. 不从 `orig` 中重复提取已有 marker。
4. 不把列表标记并入正文翻译。
5. Okular 独立绘制列表标记和正文。

当前 `TranslationBlock` 尚未确认支持这些扩展字段，因此第一版先在转换器内部保存，最终 JSON 不添加未经 parser 支持的字段。

当前数据中存在 `■`、`(a)`、`1.` 等标记，以及 `list_item` 文本中的 `\x07` 控制字符。清洗规则尚未确定，不得未经验证直接删除。

## 9. TranslationBlock 数据结构

当前 C++ 结构：

```cpp
struct TranslationBlock
{
    QString id;
    QString paragraphId;
    QStringList sentenceIds;
    int segment = 0;
    QString type = QStringLiteral("body");
    int bookPage = 0;
    QRectF bbox;
    QString sourceText;
    QString translatedText;
};
```

### 9.1 字段定义

| JSON 字段 | C++ 字段 | 含义 |
|---|---|---|
| id | id | 显示块唯一 ID |
| paragraph_id | paragraphId | 逻辑段落 ID |
| sentence_ids | sentenceIds | 该块包含的英文句子 ID |
| segment | segment | 段落内显示顺序 |
| type | type | 样式类别 |
| page | bookPage | 图书印刷页码 |
| bbox | bbox | 归一化显示区域 |
| source | sourceText | 英文源文 |
| translation | translatedText | 中文译文 |

`id` 必须全局唯一；`paragraph_id` 用于关联跨页块；`segment` 在同一段落内从 1 开始递增。

### 9.2 JSON 示例

```json
{
  "id": "text_286_p49",
  "paragraph_id": "text_286",
  "sentence_ids": ["text_286_s001"],
  "segment": 1,
  "type": "body",
  "page": 26,
  "bbox": [0.135, 0.12, 0.85, 0.22],
  "source": "English text segment",
  "translation": "中文译文片段"
}
```

示例中的 ID、页码和坐标仅用于说明格式。

## 10. bbox 坐标规范

Okular 使用归一化坐标 `[left, top, right, bottom]`，原点位于裁剪后页面左上角，Y 轴向下。

```text
0 <= left < right <= 1
0 <= top < bottom <= 1
```

Docling bbox 使用 `BOTTOMLEFT` 坐标原点。假设页面尺寸为 W × H，Docling 坐标为 `[l, t, r, b]`，转换为：

```python
bbox = [
    l / W,
    1 - t / H,
    r / W,
    1 - b / H
]
```

该公式适用于当前测试中页面尺寸一致、无旋转和裁剪差异的情况。

同一段落在同一页面有多个英文文本区域时，使用联合 bbox：最小 left、最小 top、最大 right、最大 bottom。公式不参与合并；不同页面分别计算。

转换器内部区分：

- `source_bbox`：英文原文区域。
- `display_bbox`：中文译文实际显示区域。

最终 Okular JSON 的 `bbox` 对应 `display_bbox`。显示区域不得超出页面边界，也不得覆盖相邻 PDF 页面。

## 11. 中文排版规范

第一版采用 Qt `QTextDocument`：

- 固定字号优先。
- 自动换行。
- 保留逻辑段落边界。
- 忽略英文原文行内换行。
- 中文按显示区域宽度自动换行。
- 左对齐、顶部对齐。
- 不压缩字符间距。
- 使用正常行距。
- 不允许文字静默截断。

空间不足时，优先尝试调整字号并重新测量；仍无法容纳时标记 `overflow`。不得静默截断或跨页面覆盖。

排版报告状态：

- `ok`
- `overflow`
- `needs_review`

示例：

```json
{
  "block_id": "P001_page25",
  "status": "overflow",
  "reason": "translation_exceeds_page_height",
  "page": 1
}
```

排版报告由转换器生成，第一版不要求 Okular parser 加载。

## 12. Okular 数据文件组织

```text
okular_translation/
├── manifest.json
├── chapter_01.json
├── chapter_02.json
└── layout_report.json
```

Manifest 示例：

```json
{
  "title": "A First Course in the Finite Element Method",
  "cover_pages": 0,
  "contents_pages": 24,
  "chapters": [
    {
      "id": "chapter_01",
      "title": "Introduction",
      "file": "chapter_01.json",
      "start_page": 1,
      "end_page": 30
    }
  ]
}
```

Chapter JSON 示例：

```json
{
  "chapter_id": "chapter_01",
  "translations": []
}
```

Chapter JSON 中每个 TranslationBlock 的 `page` 都必须是图书印刷页码，并且落在章节 `start_page` 和 `end_page` 范围内。

## 13. Okular 当前实现兼容性

已检查的代码表明：

1. `TranslationBlock` 已包含 id、paragraphId、sentenceIds、segment 等字段。
2. Manifest 加载器支持章节文件管理。
3. 章节 JSON 使用扩展字段验证模式。
4. bbox 使用归一化页面坐标。
5. 绘制位置基于 `croppedGeometry()`。
6. 当前绘制端使用固定矩形绘制译文。
7. 当前绘制端没有自动扩展 TranslationBlock 的 bbox。
8. 当前自动字号根据 bbox 高度计算，不能直接用于任意扩大的译文框。
9. 当前绘制代码使用 `Qt::AlignCenter`，尚未实现本文规定的左上对齐和 QTextDocument 排版。

因此，部分排版能力属于后续需要实现的功能，并非当前 Okular 已经具备的能力。

## 14. 第一版暂不实现

- 图片内容翻译。
- 图片位置分析与图片译文定位。
- 公式翻译。
- 自动判断标题层级。
- 自动重新编号列表。
- 跨页面绘制。
- 超出页面边界的译文显示。
- 未经验证的额外 JSON 字段。
- 复杂 PDF 页面旋转与裁剪差异处理。

## 15. 待确认与待实现事项

| 项目 | 当前状态 |
|---|---|
| Docling label 映射 | 已确定 |
| 普通正文翻译单位 | 已确定 |
| 多对多句子组对齐 | 已确定 |
| 跨页句子归属 | 已确定 |
| TranslationBlock 字段 | 已确认 |
| bbox 转换公式 | 已验证当前测试页面 |
| 中文排版引擎 | 已选择 QTextDocument |
| 段落边界推断 | 已允许，需实现 |
| 列表 marker 与控制字符清洗 | 待进一步验证 |
| 列表标记独立绘制 | 需要 Okular 扩展 |
| 左上对齐 | 需要 Okular 绘制端修改 |
| QTextDocument 排版 | 需要实现 |
| 自动字号与溢出检查 | 需要实现 |
| 封面页、目录页真实数量 | 待确认 |
| PDF 页面旋转与裁剪差异 | 后续支持 |

**开发原则：** 先完成数据规范和测试样例，再开发 Python 转换器；转换器稳定后，再修改 Okular C++ 绘制端。所有尚未验证的功能必须明确标注，不允许以推测代替实际代码验证。
