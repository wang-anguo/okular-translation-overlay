# Docling → Okular 翻译数据转换器设计文档

**版本：** 1.0.1
**状态：** 设计基线（尚未实现）
**项目：** `docling-okular-converter`
**日期：** 2026-12-31
**目标输出：** Okular Translation Overlay Manifest 与 Chapter JSON

---

## 文档说明

本文档定义从 Docling JSON 与原始 PDF 构建 Okular 翻译覆盖层数据的转换器架构、内部数据模型、处理流水线、页码与坐标映射、输出契约、校验、缓存和实施计划。

本文是设计规范，不代表转换器已经实现。文中 CLI、文件结构和算法均为规划接口；实现时必须通过测试确认。Okular 输出格式以当前项目 C++ Parser 的实际行为为准，而不是以转换器内部模型为准。

### 版本 1.0.1 修订重点

1. 统一所有自动生成中间 JSON 的 `metadata + data` 封装；Okular 最终输出不使用该封装。
2. 分离用户配置的 PageMapping 规则、运行时映射结果和映射报告。
3. 统一 DisplayBlock 完整字段，并确立其为 TranslationBlock 的唯一生成依据。
4. 补齐 SourceObject → Paragraph → Sentence → DisplayBlock → TranslationBlock 的字符映射追溯链。
5. 补齐运行环境、依赖版本、Git commit、配置和输入哈希等可复现记录。
6. 将人工跨页分段记录为结构化 overrides。
7. 明确当前 Okular C++ 页码映射只支持固定偏移；非线性 explicit mapping 在扩展 Okular 前不得导出为可用结果。

---

# 1. 总体架构

## 1.1 项目目标

建立一个独立的 Python 转换器，将 Docling 对 PDF 提取的结构化数据转换为 Okular 翻译覆盖层可加载的数据。

主要目标：

- 保留原始 PDF、Docling 对象、文本和页面来源信息。
- 从 Docling 的对象级结构重建逻辑阅读顺序和文档结构。
- 以 Paragraph 作为段落级翻译单位。
- 以 Sentence 和 AlignmentGroup 支持语义追踪及中英文多对多对齐。
- 将逻辑段落映射为单页 DisplayBlock。
- 生成符合当前 Okular Parser 的 Manifest 和 Chapter JSON。
- 通过阶段报告、哈希和 overrides 支持检查、人工修订、断点续处理与复现。

第一版重点是可靠性、可追溯性和与当前 Okular 的兼容性，不追求对任意 PDF 的全自动完美重排。

## 1.2 系统边界

**输入：**

- 原始 PDF。
- Docling JSON。
- 转换器文档配置 `config/document.json`。
- 默认配置、类型映射和术语表。
- 可选的人工 overrides。
- 可选的人工或机器翻译包。

**输出：**

- 分阶段中间 JSON。
- 人工修正文件（独立保存）。
- 分阶段校验报告和运行记录。
- Okular `manifest.json` 与 `chapter_XX.json`。

**不负责：**

- 执行 PDF OCR/Docling 提取本身。
- 修改原始 PDF 页面内容。
- 实现翻译模型本身；转换器只定义翻译任务和 Provider 接口。
- 在转换器中实现 Okular 字体渲染、自动换行和绘制。
- 将所有复杂跨页段落无条件自动拆译。

## 1.3 三层数据架构

```text
L1 Source Data
  PDF + Docling JSON + document config + overrides
        |
        v
L2 Intermediate Data
  SourceObject → ReadingItem → Structure/Paragraph
  → Sentence → Translation → TargetSentence/AlignmentGroup
  → PageMapping/DisplayBlock
        |
        v
L3 Okular Output Data
  Manifest + Chapter JSON + TranslationBlock
```

### L1：Source Data

保存原始输入及来源证据：

- Docling 原始对象及 Docling ID。
- label、text、orig、provenance、bbox。
- pages、groups 及引用关系。
- PDF 页面尺寸、MediaBox、CropBox、旋转等信息。
- 原始文件指纹。

尽可能保留源数据，不在这一层改变原始对象语义。

### L2：Intermediate Data

用于重建逻辑文档结构和翻译数据，包含：

- SourceObject、ReadingItem。
- Document、Chapter、List、ListItem。
- Paragraph、Sentence。
- Translation、TargetSentence、AlignmentGroup。
- PageMapping、DisplayBlock。

L2 可以保留比 Okular 输出更丰富的 provenance、字符范围、哈希、状态和人工修正信息。

### L3：Okular Output Data

只保存当前 Okular Parser 和绘制端需要的数据：

- Manifest。
- Chapter。
- TranslationBlock。
- 印刷页码、归一化 bbox、原文和译文。
- `paragraph_id`、`sentence_ids`、`segment`、`type`。

L2 内部结构不得直接等同于 L3。导出必须经过 Exporter 和最终 Validator。

## 1.4 核心对象关系

```text
SourceObject  ←→  Paragraph
                     |
                     +── Sentence (1:N)
                     |
                     +── Translation (1:N, 可保留历史)
                               |
                               +── TargetSentence (1:N)
                               |
Sentence ↔ TargetSentence 通过 AlignmentGroup 多对多关联

Paragraph (1:N) → DisplayBlock (1:1) → TranslationBlock
```

关系约束：

- SourceObject 与 Paragraph 可以多对多。
- 一个 Paragraph 可以由多个 SourceObject 组成。
- 一个 Paragraph 可以跨越多个 PDF 页面。
- Paragraph 是逻辑翻译单位。
- Sentence 是原文语义和位置追踪单位。
- Translation 是段落级翻译结果。
- TargetSentence 是译文句子实体。
- AlignmentGroup 表示原文句子与译文句子的多对多关系。
- 一个 Paragraph 可以生成多个 DisplayBlock。
- 每个 DisplayBlock 只属于一个物理 PDF 页面。
- 每个 DisplayBlock 恰好生成一个 TranslationBlock。
- DisplayBlock 是 TranslationBlock 的唯一生成依据，Exporter 不得绕过它直接从 Paragraph 或 Sentence 生成输出块。

## 1.5 模块划分

| 模块 | 职责 |
|---|---|
| InputLoader | 读取 PDF、Docling JSON 和配置 |
| SourceNormalizer | 解析并规范化 SourceObject |
| ReadingOrderBuilder | 建立阅读顺序 |
| StructureBuilder | 识别标题、段落、列表及逻辑结构 |
| ParagraphBuilder | 建立 Paragraph 和字符来源映射 |
| SentenceProcessor | 句子切分及字符范围 |
| TranslationManager | 翻译任务、Provider、译文版本管理 |
| AlignmentProcessor | TargetSentence 和 AlignmentGroup |
| PageMapping | 物理页、印刷页和 Okular 页索引映射 |
| CoordinateConverter | 页面坐标转换 |
| DisplayLayout | 生成 DisplayBlock 和显示区域 |
| OkularExporter | 生成 Manifest 和 Chapter JSON |
| Validator | 阶段校验、关联校验和最终校验 |
| RunManager | 缓存、运行记录和断点续处理 |

这些是逻辑模块，不要求每个模块在第一版都对应独立 Python 文件。

## 1.6 关键设计原则

1. **原始数据可追溯：** 每个最终翻译块都能追溯到来源对象、页面和原始文本。
2. **逻辑结构优先：** Docling 文本对象边界不等于段落或句子边界。
3. **翻译与版面分离：** 更换翻译引擎不应影响结构解析和坐标模块。
4. **内部与输出分离：** L2 保存丰富数据，L3 服从 Okular 契约。
5. **异常可追踪：** 不确定的阅读顺序、段落边界、页面归属和坐标必须报告，不能静默猜测。
6. **分阶段验证：** 每个阶段都可独立检查。
7. **人工数据独立保存：** 自动生成文件与人工 overrides 分离。
8. **不做无依据推断：** 不以中英文字符长度比例分配跨页译文，不以数组顺序作为唯一阅读顺序依据。

---

# 2. 输入数据与 SourceNormalizer

## 2.1 输入文件

第一版必需输入：

```text
input/
├── source.pdf
└── docling.json

config/
└── document.json
```

可选输入：

- `config/default.json`
- `config/type_mapping.json`
- `config/glossary.json`
- `intermediate/*.overrides.json`
- 外部 Translation Package

`document.json` 是转换器的文档级配置，不是 Docling JSON，也不是自动生成的中间 JSON。

## 2.2 Docling JSON 结构与版本差异

Docling JSON 可能包含：

- `schema_name`、`version`、`name`、`origin`
- `furniture`
- `body`
- `groups`
- `texts`
- `pictures`
- `tables`
- `key_value_items`
- `form_items`
- `pages`

不同 Docling 版本或导出方式可能造成字段缺失、类型变化或引用方式差异。解析器必须进行字段存在性和类型检查，不能假设所有字段都存在。

当前测试样本的 `body` 是空对象。不能将 `body.children` 作为唯一入口；需要结合 `texts`、`groups`、`pages`、provenance 和对象引用关系恢复内容。

## 2.3 SourceObject 模型

每个源对象规范化为统一结构：

| 字段 | 类型 | 说明 |
|---|---|---|
| `source_id` | string | 转换器内部稳定 ID |
| `source_type` | string | text、formula、picture、table 等 |
| `docling_id` | string/null | Docling 原始对象 ID |
| `label` | string/null | Docling label |
| `text` | string/null | 提取文本 |
| `orig` | string/null | 原始文本字段 |
| `normalized_text` | string/null | 规范化文本，不覆盖原文 |
| `provenance` | object/array | 原始来源信息 |
| `bbox` | object/array/null | 原始边界框 |
| `references` | array | 引用的其他对象 |
| `raw_data` | object | 原始对象快照或可追溯引用 |

`text`、`orig`、`normalized_text` 必须分开。规范化不得覆盖原始字段。

## 2.4 解析原则

SourceNormalizer 负责解析和统一表达，不负责逻辑段落合并、句子切分或翻译。

- 解析 texts、groups、pages 和相关对象。
- 保留 Docling ID、label、provenance、bbox 和引用关系。
- 记录页面标识来源及其原始值。
- 对缺失字段采用明确的 null/空集合策略。
- 对无法解析的引用生成报告。
- 不假定 `body` 一定非空或一定存在。

以下内容不得被无条件删除或改写：

- `■`、`(a)`、`1.` 等列表标记。
- 数学符号、希腊字母、上下标、连字符。
- 参考文献编号、单位和数字。
- `\x07` 等控制字符：先记录并分类，只有确认是提取噪声后才允许清理。

输入解析阶段不执行：

- Paragraph 合并。
- Sentence 切分。
- 列表编号删除。
- 公式改写。
- 翻译。
- 最终 Okular bbox 生成。

## 2.5 页面和坐标来源

必须区分：

- Docling 页面标识或 `page_no`。
- PDF 物理页码（从 1 开始）。
- 印刷页码（从 1 开始）。
- Okular 页面索引（从 0 开始）。

这些值不能因数值相同而混用。

页面尺寸、单位、坐标原点、旋转和裁剪信息必须从 Docling 输出与 PDF 页面几何交叉核对。无法确认时，不生成最终 bbox。

## 2.6 本阶段输出

自动文件：

- `intermediate/01_source_objects.json`

报告：

- `reports/01_input_report.json`
- `reports/01_source_report.json`

完成条件：

1. 输入文件可读且 JSON 可解析。
2. Docling 对象被完整登记或明确报告跳过原因。
3. 原始文本和规范化文本分离。
4. provenance、引用和页面来源可追溯。
5. 未确认坐标不会进入最终导出。

---

# 3. ReadingOrderBuilder 与 StructureBuilder

## 3.1 ReadingOrderBuilder 目标

将 SourceObject 组织成有序的 ReadingItem 序列。该阶段不直接生成 Paragraph 或 TranslationBlock。

ReadingItem 至少记录：

- `reading_item_id`
- `source_ids`
- `order`
- `page_nos`
- `page_regions`
- `item_type`
- `order_source`
- `confidence`
- `needs_review`

`confidence` 没有可靠评分算法时为 null，不得伪造数值。

## 3.2 阅读顺序证据优先级

建议按以下优先级组合证据：

1. Docling 主体结构中的明确顺序引用。
2. group children 的组内顺序。
3. provenance 中的页面归属、来源和字符范围。
4. bbox 几何位置。
5. 文本内容、标点及上下文连续性。
6. 原始数组顺序仅作为最后参考。

provenance 可以证明页面和来源关系，但不能自动证明整篇文档的完整阅读顺序。

## 3.3 当前样本特殊情况

当前测试样本 `body` 为空对象，groups 共 16 个且全部为 list，children 引用 text 对象。因此必须从 texts、groups 和 provenance 构建阅读流，不能等待 body.children。

## 3.4 阅读顺序规则

- 单栏页面可按页面内从上到下的几何顺序作为辅助依据。
- 多栏、跨栏、浮动图表或复杂布局不能简单按 bbox 排序。
- 公式、图片等非正文对象保留为阅读流锚点。
- page_header、page_footer 默认作为辅助信息，不自动并入正文。
- 跨页 ReadingItem 保留 `page_nos` 和 `page_regions`。
- 去重只处理同一源对象被重复引用的情况；不能因为不同对象文本相同就删除其中一个。

无法可靠确定顺序时设置 `needs_review=true`，保留证据与候选顺序。

## 3.5 ReadingOrder overrides

自动文件：

`intermediate/02_reading_order.json`

人工修正：

`intermediate/02_reading_order.overrides.json`

overrides 至少包含：

- `schema_version`
- `document_id`
- `stage`
- `base_data_hash`
- 修正操作及目标对象 ID

不得使用数组下标或模糊文本相似度作为唯一目标定位方式。

报告：

`reports/02_reading_order_report.json`

## 3.6 StructureBuilder 目标

StructureBuilder 接收 ReadingItem，生成逻辑文档结构。负责识别：

- document_title
- chapter_title
- section_title
- body_paragraph
- list
- list_item
- caption
- footnote
- formula
- picture

必须区分三种类型：

1. Docling source label。
2. 转换器内部逻辑类型。
3. Okular `type` 样式类型。

三者不能混为一个字段。

## 3.7 标题层级和段落构建

标题层级判断依据：

- Docling 显式层级信息。
- 编号模式。
- 上下文关系。
- 页面布局和字体/样式线索（若可用）。
- 人工修正。

证据不足时标记 `needs_review`，不强制猜测层级。

Paragraph 可以由多个 SourceObject 组成，也可以跨页。合并必须保守，并保存：

- `source_ids`
- 原文顺序
- `source_fragments`
- `page_regions`
- 合并依据
- `detection_method`
- `confidence`
- `needs_review`

`source_text` 是逻辑段落文本，不能替代各个 SourceObject 的 `text`/`orig`。

## 3.8 列表、公式和图片

- List 是独立容器。
- ListItem 是独立翻译单位。
- marker 与正文分开保存，不能擅自删除编号。
- 公式作为阅读顺序和结构锚点保留；不意味着每个公式都要切断段落。
- picture 保留为锚点和来源对象；第一版公式和图片不生成 TranslationBlock。

## 3.9 Paragraph 模型

| 字段 | 类型 | 说明 |
|---|---|---|
| `paragraph_id` | string | 逻辑段落唯一 ID |
| `paragraph_type` | string | 内部逻辑类型 |
| `source_ids` | array | 来源 SourceObject ID |
| `source_text` | string | 逻辑段落原文 |
| `source_fragments` | array | 按顺序保存的源文本片段 |
| `source_spans` | array | 段落字符与源对象字符映射 |
| `page_numbers` | array | PDF 物理页码 |
| `page_regions` | array | 各页来源区域 |
| `parent_heading_id` | string/null | 所属标题 |
| `order` | integer | 文档内顺序 |
| `detection_method` | string | 识别依据 |
| `confidence` | number/null | 置信度；无可靠算法则 null |
| `needs_review` | boolean | 是否需要人工检查 |

## 3.10 source_spans 字符映射

每个 `source_spans` 项至少包含：

| 字段 | 类型 | 说明 |
|---|---|---|
| `source_id` | string | SourceObject ID |
| `paragraph_char_start` | integer | 段落文本起始位置 |
| `paragraph_char_end` | integer | 段落文本结束位置 |
| `source_char_start` | integer | 源对象文本起始位置 |
| `source_char_end` | integer | 源对象文本结束位置 |
| `page_numbers` | array | 对应 PDF 物理页码 |

范围统一采用左闭右开 `[start, end)`。规范化改变字符数量时，必须保留规范化前后映射，不能简单沿用旧偏移。

## 3.11 本阶段输出

- `intermediate/02_reading_order.json`
- `intermediate/03_document_structure.json`
- `intermediate/03_document_structure.overrides.json`
- `reports/02_reading_order_report.json`
- `reports/03_structure_report.json`

---

# 4. Paragraph、Sentence、Translation 与 Alignment

## 4.1 数据职责

- Paragraph：翻译的基本组织单位。
- Sentence：原文语义和位置追踪单位。
- Translation：段落级译文。
- TargetSentence：译文句子实体。
- AlignmentGroup：原文句子与译文句子的多对多对应关系。

第一版默认整段翻译，不逐句独立调用翻译引擎。

## 4.2 段落文本建立

ParagraphBuilder 按 ReadingOrder 和 `source_fragments`/provenance 合并文本。

- 连接片段时使用明确规则，不得无条件插入空格。
- 保留原始文本、规范化文本及其映射。
- 保留数字、单位、标点、数学符号、上下标和引用。
- 对不确定的换行、连字符断词或段落边界标记人工检查。

## 4.3 Sentence 切分

英文句子切分需考虑学术文本：

- 句号、问号、感叹号。
- 引号、括号。
- `Fig.`、`Eq.`、`Dr.` 等缩写。
- 小数点和数字。
- 参考文献标记。
- 公式附近标点。

不能使用简单的 `text.split(".")` 作为句子切分算法。可以采用句子切分库，再通过规则和人工修正处理学术文本边界。

## 4.4 Sentence 模型

| 字段 | 类型 | 说明 |
|---|---|---|
| `sentence_id` | string | 句子唯一 ID |
| `paragraph_id` | string | 所属段落 |
| `sentence_order` | integer | 段落内顺序 |
| `source_text` | string | 原文句子 |
| `char_start` | integer | 段落原文起始字符位置 |
| `char_end` | integer | 段落原文结束字符位置 |
| `source_ids` | array | 对应 SourceObject |
| `page_numbers` | array | 涉及物理页面 |
| `needs_review` | boolean | 是否需要检查 |

字符索引采用 Python Unicode 码点索引，不是 UTF-8 byte offset，也不是 UTF-16 code unit。范围为 `[char_start, char_end)`，以规范化 Paragraph 文本为基准，同时保留映射到原始 SourceObject 文本的关系。

一个 Sentence 可以涉及多个页面。页面归属不能替代最终 bbox。

## 4.5 跨页 Paragraph

跨页时 paragraph_id 保持不变。Sentence 不因页面切换而被强制截断。每个 Sentence 记录全部实际涉及的物理页码。

若句子来源不能准确映射到页面，设置 `needs_review=true`。

## 4.6 Translation 模型

| 字段 | 类型 | 说明 |
|---|---|---|
| `translation_id` | string | 译文版本唯一 ID |
| `paragraph_id` | string | 所属逻辑段落 |
| `source_hash` | string | 规范化原文哈希 |
| `translation_text` | string | 段落译文 |
| `target_language` | string | 目标语言 |
| `glossary_version` | string/null | 使用的术语表版本 |
| `provider` | string/null | 翻译服务提供方 |
| `model` | string/null | 模型标识 |
| `status` | string | pending/translated/reviewed/needs_revision/error/stale |

保留机器译文、人工译文、最终译文和历史记录。原文 hash 变化时旧译文标记 stale，不覆盖历史数据。

## 4.7 TargetSentence 与 AlignmentGroup

TargetSentence 至少包含：

- `target_sentence_id`
- `translation_id`
- `paragraph_id`
- `sentence_order`
- `target_text`
- `char_start`
- `char_end`

AlignmentGroup 至少包含：

| 字段 | 类型 | 说明 |
|---|---|---|
| `alignment_id` | string | 对齐组唯一 ID |
| `paragraph_id` | string | 所属段落 |
| `source_sentence_ids` | array | 原文句子 ID |
| `target_sentence_ids` | array | 译文句子 ID |
| `alignment_type` | string | one_to_one / one_to_many / many_to_one / many_to_many |
| `confidence` | number/null | 对齐置信度 |
| `needs_review` | boolean | 是否需要人工检查 |

允许一对一、一对多、多对一和多对多。不允许仅根据中英文字符数量比例推断对应关系。无法可靠自动对齐时允许人工指定。

## 4.8 修改传播

原文段落发生变化时，必须重新检查：

- `source_spans`
- Sentence 字符范围及来源映射
- source_hash
- 旧 Translation 是否 stale
- AlignmentGroup 是否仍有效
- 后续 DisplayBlock 是否需要重建

只修改 bbox 或显示区域时，不应要求重新翻译。

## 4.9 Overrides

分别保存：

- `intermediate/04_paragraphs.overrides.json`
- `intermediate/05_sentences.overrides.json`
- `intermediate/06_translations.overrides.json`
- `intermediate/07_alignments.overrides.json`

每个文件记录 `schema_version`、`document_id`、`stage`、`base_data_hash` 和结构化操作。不得依赖数组下标或模糊文本匹配定位目标。

自动文件：

- `intermediate/04_paragraphs.json`
- `intermediate/05_sentences.json`
- `intermediate/06_translations.json`
- `intermediate/07_alignments.json`

---

# 5. Translation Package

## 5.1 目的

Translation Package 是转换器与外部翻译流程之间的交换格式。它不是 Okular 最终输出，也不等同于阶段中间 JSON。

Package 允许将翻译任务导出到外部服务或人工工作流，再将结果导入转换器。

## 5.2 根结构

```json
{
  "schema_version": 1,
  "package_id": "PKG_001",
  "document_id": "BOOK_001",
  "created_at": "2026-12-31T00:00:00Z",
  "source_language": "en",
  "target_language": "zh-CN",
  "tasks": []
}
```

## 5.3 Task 字段

每个 task 包含：

- `task_id`
- `paragraph_id`
- `chapter_id`
- `source_hash`
- `task_hash`
- `source_text`
- `context_before`
- `context_after`
- `heading_context`
- `paragraph_type`
- `terms`
- `translation`
- `status`

`task_id` 标识一次翻译任务；`paragraph_id` 标识逻辑段落。同一段落可有多个 task_id。失败重试可沿用 task_id；任务输入发生变化时生成新 task_id。

## 5.4 Hash 与上下文

`source_hash` 基于规范化段落原文。

`task_hash` 至少包含：

- source_hash
- 目标语言
- 实际参与翻译的上下文
- 实际参与翻译的术语及其版本
- 影响翻译结果的配置

上下文只是辅助信息，不是正文；若参与翻译，必须纳入 task_hash。

术语表独立保存在 `config/glossary.json`。实际参与任务的术语和版本必须可追溯。

## 5.5 状态与导入

状态建议：

- pending
- translated
- reviewed
- needs_revision
- error
- stale

导入时逐条校验：

- package/document/schema 是否匹配。
- task_id 是否存在。
- source_hash/task_hash 是否匹配。
- 目标语言是否一致。
- 重复 task_id 不得静默覆盖。
- 未知任务必须报告。
- 原文已变化的译文标记 stale。

机器译文与人工译文分别保存。人工译文优先级高于机器译文，但只有在 source_hash 匹配时才能应用。

## 5.6 与 TargetSentence 的关系

Translation Package 默认承载段落级译文。TargetSentence 和 AlignmentGroup 在导入后由 Sentence/Alignment 阶段建立，或由外部结构化对齐结果导入。Package 不要求翻译引擎逐句翻译。

---

# 6. PageMapping、坐标转换与 DisplayLayout

## 6.1 设计目标

本阶段把物理 PDF 页面和 Docling 坐标映射到 Okular 的印刷页码和归一化显示区域，并生成 DisplayBlock。

职责：

- 读取并验证页面尺寸和坐标信息。
- 建立物理页码与印刷页码映射。
- 转换 Docling bbox 到 Okular 坐标。
- 分离 source_bbox 与 display_bbox。
- 处理跨页段落的单页显示块。
- 生成 DisplayBlock。
- 检查页面边界、重叠和布局异常。

不负责 PDF 原文修改，也不负责 Okular 最终字体排版。

## 6.2 三种页码

| 名称 | 定义 | 起始值 |
|---|---|---:|
| `physical_page` | PDF 物理页码 | 1 |
| `printed_page` | 书籍印刷页码 | 1 |
| `okular_page` | Okular 内部页面索引 | 0 |

不得混用。

当前测试样本的临时关系：

| physical_page | printed_page | okular_page |
|---:|---:|---:|
| 25 | 1 | 24 |
| 26 | 2 | 25 |
| … | … | … |
| 54 | 30 | 53 |

这只是当前样本的临时映射，不能将偏移 24 写死在程序中。

## 6.3 PageMapping 配置与运行数据分离

### 用户配置：`config/document.json`

配置只描述用户确认的映射规则，例如：

```json
{
  "page_mapping": {
    "mode": "offset",
    "physical_to_printed_offset": -24,
    "verified": false
  }
}
```

`mode` 支持：

- `offset`：连续固定偏移。
- `explicit`：逐页显式映射。

两种模式互斥。`verified:false` 表示尚未完成验证；正式导出前必须由用户确认，并通过 PDF 页面核验。

### 运行结果：`intermediate/08_page_mapping.json`

保存转换器根据配置计算、核验后的页面映射结果。它不是用户配置文件。

### 映射报告：`reports/08_page_mapping_report.json`

保存缺页、重复映射、非连续关系、越界和未验证状态等检查结果。

## 6.4 当前 Okular 页码映射兼容边界

当前 Okular C++ 实现采用固定偏移逻辑：

```cpp
pdfPage = bookPage + coverPages + contentsPages;
okularPage = pdfPage - 1;
```

因此当前 Okular 只能表达连续固定偏移映射。

转换器内部可以识别 `explicit` 非连续映射，但当前 Okular 输出端不能直接消费任意非线性映射。若 explicit mapping 不是当前固定偏移所能表达的关系，必须：

1. 拒绝生成可供当前 Okular 使用的最终 Manifest；或
2. 先扩展 Okular 页码映射实现，并完成相应 Parser/运行时测试。

不得生成看似成功但页面定位错误的 JSON。

## 6.5 bbox 定义

内部必须区分：

- `source_bbox`：Docling 对应原文的实际区域。
- `normalized_bbox`：转换到统一坐标参考系后的原文区域。
- `display_bbox`：Okular 最终用于绘制译文的显示区域。

最终 Okular JSON 的 `bbox` 使用 `display_bbox`。

第一版若不做区域调整，`display_bbox` 可以等于 `normalized_bbox`，但字段仍独立保存。

## 6.6 Okular 归一化坐标

统一格式：

```text
[left, top, right, bottom]
```

- 页面左上角为原点。
- X 向右，Y 向下。
- 页面宽高分别归一化为 1。

必须满足：

```text
0 <= left < right <= 1
0 <= top < bottom <= 1
```

## 6.7 Docling BOTTOMLEFT 转换

若已确认 Docling 使用左下角原点，页面宽高为 W、H，原始 bbox 为 `[l,t,r,b]`，其中 t、b 为距页面底部坐标，则：

```python
bbox = [
    l / W,
    1 - t / H,
    r / W,
    1 - b / H
]
```

若 Docling 已是 TOPLEFT，则不得再次翻转 Y 轴。必须根据实际坐标元数据和 PDF 核验，不能仅凭字段名或数值猜测。

## 6.8 页面几何和旋转

必须核对：

- PDF MediaBox。
- PDF CropBox。
- Docling 页面尺寸。
- Okular 页面裁剪后几何。
- 页面旋转角度 0/90/180/270 度。

不能假设 Docling 页面尺寸等于 Okular 裁剪尺寸。存在 CropBox 偏移、尺寸差异或旋转时，必须实现并测试对应变换。无法确认时停止该页面的最终 bbox 导出。

内部计算使用 double；JSON 保留足够精度，不提前转成整数像素。

## 6.9 跨页显示原则

一个 Paragraph 可以跨页，但不能生成跨页 bbox。

每个 DisplayBlock：

- 只属于一个 physical_page。
- 有独立的 printed_page。
- 有单页 source_bbox/normalized_bbox/display_bbox。
- 对应当前页面实际显示的原文片段和译文片段。

跨页段落在逻辑层保持一个 paragraph_id，在显示层生成多个 DisplayBlock。

## 6.10 DisplayBlock 驱动 TranslationBlock（方案 A）

**方案 A 已确认：DisplayBlock 是 TranslationBlock 的唯一生成依据。**

Paragraph 是逻辑翻译单位，DisplayBlock 是页面级显示单位。每个 DisplayBlock 一对一生成一个 TranslationBlock。

DisplayBlock 完整字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `display_block_id` | string | 内部显示块唯一 ID |
| `paragraph_id` | string | 所属逻辑段落 |
| `translation_id` | string | 使用的译文版本 |
| `segment` | integer | 同一 Paragraph 内从 1 开始 |
| `physical_page` | integer | PDF 物理页码 |
| `printed_page` | integer | 印刷页码 |
| `source_sentence_ids` | array | 当前块对应的原文 Sentence ID |
| `target_sentence_ids` | array | 当前块对应的译文句子 ID，可空 |
| `alignment_ids` | array | 对齐组 ID，可空 |
| `source_fragment` | string | 当前显示块对应的原文片段 |
| `translation_fragment` | string | 当前显示块对应的译文片段 |
| `source_bbox` | array/object | 原始区域 |
| `normalized_bbox` | array | 统一坐标区域 |
| `display_bbox` | array | 最终显示区域 |
| `layout_status` | string | 布局状态 |
| `needs_review` | boolean | 是否需人工检查 |

`source_fragment` 必须是当前显示块对应的原文片段，不能无条件复制完整 Paragraph.source_text。

`target_sentence_ids` 和 `alignment_ids` 允许为空，但为空时必须根据跨页策略决定是否可以导出。

## 6.11 跨页译文分配

按以下优先级：

1. 存在可靠 AlignmentGroup：按句子对齐关系分配译文片段。
2. 无可靠自动对齐但有人工分段：使用结构化 overrides 指定各页译文片段。
3. 两者都没有：不按中英文字符比例切分；标记 `layout_status=needs_translation_segmentation`、`needs_review=true`，不得作为有效 TranslationBlock 导出。

人工跨页分段 override 至少记录：

- `operation`
- `target_id`
- `paragraph_id`
- `translation_id`
- `physical_page`
- `source_sentence_ids`
- `target_sentence_ids`（可空）
- `translation_fragment`

同时保留分段来源、操作时间或修订记录（若实现支持）和 base_data_hash。

## 6.12 第一版布局策略

- 优先使用原文区域。
- 不自动移动原文对应区域。
- 不允许 bbox 超出页面。
- 不跨页扩大显示区域。
- 不覆盖公式、图片和其他已识别内容。
- 空间不足时记录 overflow。
- 不通过压缩字符间距解决显示问题。

转换器提供 bbox 和文本。Okular 绘制端负责字体、换行、字号、行距和实际溢出检测。

## 6.13 本阶段文件

自动文件：

- `intermediate/08_page_mapping.json`
- `intermediate/08_display_layout.json`

人工修正：

- `intermediate/08_display_layout.overrides.json`

报告：

- `reports/08_page_mapping_report.json`
- `reports/08_layout_report.json`

---

# 7. Okular JSON 输出（OkularExporter）

## 7.1 设计目标

Exporter 将 L2 数据转换为当前 Okular 翻译覆盖层可加载的 JSON：

- 生成章节文件。
- 将 DisplayBlock 转换为 TranslationBlock。
- 将物理页码映射为印刷页码。
- 生成 Manifest。
- 执行 Parser 契约检查。

Exporter 不重新识别段落、不翻译文本、不修改 PDF，也不绕过 DisplayBlock。

## 7.2 当前确认的 Manifest 格式

```json
{
  "version": 1,
  "document": {
    "title": "A First Course in the Finite Element Method"
  },
  "page_mapping": {
    "cover_pages": 0,
    "contents_pages": 24
  },
  "styles": {},
  "chapters": [
    {
      "id": "CHAPTER_01",
      "title": "Introduction",
      "file": "chapter_01.json",
      "start_page": 1,
      "end_page": 30
    }
  ]
}
```

约束：

- `version` 为整数 1。
- `document.title` 为非空字符串。
- `page_mapping.cover_pages` 和 `contents_pages` 为非负整数。
- `styles` 为对象。
- `chapters` 为数组。
- 每个 chapter 的 `id`、`title`、`file`、`start_page`、`end_page` 必须满足当前 Parser。
- `file` 必须是同目录普通文件名，不允许绝对路径、`/`、`\`、`.` 或 `..` 路径穿越；不得重名；文件必须存在且可读。

Manifest 的 `page_mapping` 是 Okular Parser 的输出字段，不等同于转换器内部 PageMapping 配置或运行结果。

## 7.3 Chapter JSON 格式

```json
{
  "chapter_id": "CHAPTER_01",
  "translations": [
    {
      "id": "B000001",
      "paragraph_id": "P000001",
      "sentence_ids": ["S000001", "S000002"],
      "segment": 1,
      "type": "body",
      "page": 1,
      "bbox": [0.1, 0.2, 0.9, 0.3],
      "source": "The source fragment.",
      "translation": "对应的中文译文。"
    }
  ]
}
```

集合字段必须是 `translations`，不是 `blocks`。

## 7.4 TranslationBlock 字段映射

当前 Okular C++ TranslationBlock 对应字段：

| JSON 字段 | C++ 成员 | 唯一来源 |
|---|---|---|
| `id` | id | Exporter 生成的全文档唯一 ID |
| `paragraph_id` | paragraphId | DisplayBlock.paragraph_id |
| `sentence_ids` | sentenceIds | DisplayBlock.source_sentence_ids |
| `segment` | segment | DisplayBlock.segment |
| `type` | type | 内部逻辑类型经 type_mapping 映射 |
| `page` | bookPage | DisplayBlock.printed_page |
| `bbox` | bbox | DisplayBlock.display_bbox |
| `source` | sourceText | DisplayBlock.source_fragment |
| `translation` | translatedText | DisplayBlock.translation_fragment |

`display_block_id` 是 L2 内部 ID，不直接替代 Okular `TranslationBlock.id`。Exporter 为每个输出块生成独立 `id`，并确保全文档（跨章节）唯一。

`sentence_ids` 指原文 Sentence，不是 TargetSentence 或 AlignmentGroup。

`segment` 同一 Paragraph 内从 1 开始。当前 Parser 的章节模式要求正整数，不能使用旧草稿中的 0。

## 7.5 type 映射

建议第一版默认映射：

| 内部逻辑类型 | Okular type |
|---|---|
| document_title | header |
| chapter_title | header |
| section_title | header |
| body_paragraph | body |
| list_item | body |
| caption | caption |
| footnote | body |
| formula | 不输出 |
| picture | 不输出 |

`type` 是非空字符串，不是 Parser 固定枚举。对应样式必须在 Manifest `styles` 中定义。新增样式类型时，需同时更新配置、Manifest styles 和 Okular 绘制端支持。

## 7.6 页码转换

Okular 输出的 `page` 是印刷页码，不是 physical_page，也不是 okular_page。

当前 C++ 逻辑：

```cpp
int TranslationDocument::bookPageToPdfPage(int bookPage) const
{
    if (bookPage < 1) return -1;
    const qint64 pdfPage =
        static_cast<qint64>(bookPage)
        + m_coverPages
        + m_contentsPages;
    // 后续进行范围检查
}

int TranslationDocument::bookPageToOkularPage(int bookPage) const
{
    const int pdfPage = bookPageToPdfPage(bookPage);
    if (pdfPage < 1) return -1;
    return pdfPage - 1;
}
```

当前样本临时配置 `cover_pages=0`、`contents_pages=24`，使物理页 25 对应印刷页 1、Okular 索引 24。该偏移必须来自已验证配置。

## 7.7 Parser 校验模式

当前 Parser 区分：

- 单文件模式：`requireExtendedFields=false`。
- Manifest 章节模式：`requireExtendedFields=true`。

正式输出必须满足章节模式要求，包括：

- `source` 字符串。
- `translation` 字符串。
- 非空 `paragraph_id`。
- `sentence_ids`。
- 正整数 `segment`。

Parser 允许 `source`/`translation` 为空字符串，但转换器可以对空译文发出 WARNING。`sentence_ids` 需为非空、无重复的原文 Sentence ID 列表。

其他字段：

- `id` 转字符串后非空且不重复。
- `type` 为非空字符串。
- `page` 为正整数。
- `bbox` 为四个有限数值，均在 `[0,1]`，且 right>left、bottom>top。

## 7.8 输出分层边界

以下内容属于转换器内部，不直接写入 Okular TranslationBlock：

- task_id、source_hash、task_hash。
- TargetSentence。
- AlignmentGroup。
- source_spans。
- Docling provenance。
- DisplayBlock 内部状态和报告字段。

最终输出 UTF-8 编码。中间 JSON 的 `metadata + data` 封装不得套到 Manifest 或 Chapter JSON 上。

## 7.9 输出文件

```text
output/
├── manifest.json
├── chapter_01.json
├── chapter_02.json
└── ...
```

布局和校验报告放在项目 `reports/`，不是 Okular Manifest/Chapter 格式的一部分。

---

# 8. Validation 与错误处理

## 8.1 严重级别

| 级别 | 含义 | 处理 |
|---|---|---|
| INFO | 提示信息 | 记录，不阻断 |
| WARNING | 可继续但需注意 | 记录，按策略允许继续 |
| ERROR | 当前阶段结果无效 | 阻止依赖该结果的后续阶段 |
| FATAL | 任务级不可恢复错误 | 停止整个任务 |

错误必须有稳定的 `code`，不能只保存自然语言消息。建议错误记录包含：

- `code`
- `severity`
- `stage`
- `message`
- `document_id`
- `object_id`（如适用）
- `source_ids`（如适用）
- `details`

## 8.2 分阶段校验

### 输入与 Source

- 文件存在、可读、格式正确。
- Docling JSON 结构可解析。
- 引用目标存在或已报告。
- 原始文本、provenance、页面来源可追溯。
- 未知坐标系不进入最终布局。

### ReadingOrder

- ReadingItem ID 唯一。
- source_ids 有效。
- 顺序无非法重复或缺失。
- 不确定排序明确标记 needs_review。

### Structure/Paragraph

- Paragraph ID 唯一。
- source_ids 有效。
- source_spans 范围合法且映射有效。
- page_numbers 为有效物理页码。
- 标题父子关系无环。
- 列表 marker 保留。

### Sentence

- Sentence ID 唯一。
- paragraph_id 存在。
- `[char_start,char_end)` 合法。
- source_ids 和 page_numbers 可追溯。
- Sentence 文本与 Paragraph 对应字符片段一致，或有明确规范化映射。

### Translation/Alignment

- Translation paragraph_id 存在。
- source_hash 与当前原文匹配，否则 stale。
- TargetSentence ID 唯一。
- AlignmentGroup 引用有效 Sentence/TargetSentence。
- alignment_type 与成员数量关系一致。
- 不以字符比例推断对齐。

### PageMapping/DisplayLayout

- 映射无重复、无越界。
- 映射规则已验证。
- 当前 Okular 能表达该映射。
- 页面尺寸、坐标系、旋转和裁剪关系已确认。
- bbox 有效且属于正确物理页面。
- 每个 DisplayBlock 仅属于一页。
- 跨页译文未分段时不得导出。
- 显示区域冲突和 overflow 有报告。

### OkularExporter

- Manifest 与 Chapter JSON 符合当前 Parser。
- 文件名安全、唯一、文件存在。
- TranslationBlock ID 全文档唯一。
- paragraph_id 和 sentence_ids 关联有效。
- `segment` 正整数。
- `type` 非空且 styles 中有对应样式。
- `page` 为有效印刷页码。
- bbox 合法。
- source/translation 字符串存在。

## 8.3 Parser 结构校验与转换器语义校验

Parser 结构校验只证明 JSON 形状和字段类型符合要求，不代表引用关系真实有效。

例如：

- `sentence_ids` 是字符串数组，不代表这些 ID 一定存在。
- `paragraph_id` 非空，不代表该 Paragraph 存在。
- `page` 为正整数，不代表其位于当前章节范围。
- `id` 在单文件内唯一，不代表跨章节唯一。

这些必须由转换器语义校验补足。

## 8.4 Overrides 校验

导入 overrides 时检查：

- schema_version
- document_id
- stage
- base_data_hash
- 目标对象 ID
- operation 是否允许
- 修改字段是否在白名单中
- 引用对象是否仍存在

base_data_hash 不匹配时，不得静默应用，也不得静默丢弃全部修正。应评估依赖字段，能安全确认的保留，其余进入冲突报告供人工处理。不得以数组下标或模糊文本匹配作为自动定位依据。

## 8.5 报告文件

```text
reports/
├── 01_input_report.json
├── 01_source_report.json
├── 02_reading_order_report.json
├── 03_structure_report.json
├── 04_paragraph_report.json
├── 05_sentence_report.json
├── 06_translation_report.json
├── 07_alignment_report.json
├── 08_page_mapping_report.json
├── 08_layout_report.json
└── final_validation_report.json
```

## 8.6 最终集成验证

最终 JSON 必须通过：

1. JSON 解析。
2. 转换器 Schema/语义校验。
3. 当前 Okular Parser 章节模式。
4. Okular 实际加载测试。
5. 页面定位和 bbox 可视化回归测试。

仅通过 Python JSON Schema 检查不能视为完成。

---

# 9. 项目目录结构与模块实施

## 9.1 项目目录

```text
docling-okular-converter/
├── README.md
├── pyproject.toml
├── .gitignore
├── config/
│   ├── default.json
│   ├── document.json
│   ├── type_mapping.json
│   └── glossary.json
├── src/
│   └── converter/
│       ├── __init__.py
│       ├── cli.py
│       ├── pipeline.py
│       ├── models.py
│       ├── config.py
│       ├── hashing.py
│       ├── overrides.py
│       ├── run_manager.py
│       ├── input/
│       ├── source/
│       ├── structure/
│       ├── translation/
│       ├── layout/
│       │   ├── page_mapping.py
│       │   ├── coordinate_converter.py
│       │   └── display_layout.py
│       ├── output/
│       └── validation/
├── intermediate/
├── output/
├── reports/
├── runs/
├── tests/
│   ├── unit/
│   ├── integration/
│   ├── regression/
│   └── fixtures/
└── docs/
```

建议使用 `pyproject.toml` 作为主要项目和依赖配置，不必无理由同时维护两套重复依赖清单。

## 9.2 模块职责

- `cli.py`：解析参数、选择输入和执行阶段，不实现核心算法。
- `pipeline.py`：组织阶段顺序、依赖、重跑和恢复。
- `models.py`：统一内部数据模型。
- `config.py`：加载、校验并生成有效配置。
- `hashing.py`：文件哈希、内容哈希和任务哈希。
- `overrides.py`：加载、校验、合并和冲突报告。
- `run_manager.py`：运行记录、阶段状态和缓存。
- `source/`：Docling 解析和 SourceObject。
- `structure/`：阅读顺序、逻辑结构、Paragraph、Sentence。
- `translation/`：任务、Provider、术语和对齐。
- `layout/`：PageMapping、坐标和 DisplayBlock。
- `output/`：Manifest/Chapter JSON 导出。
- `validation/`：各阶段和最终校验。

内部模型与 Okular 输出模型必须分离，不能直接复用同一个类代表两种契约。

## 9.3 开发实施顺序

建议按以下顺序实施：

1. D1：配置模型与配置校验。
2. D2：InputLoader 和 Docling 版本适配。
3. D3：SourceNormalizer。
4. D4：ReadingOrderBuilder。
5. D5：StructureBuilder。
6. D6：ParagraphBuilder 与 source_spans。
7. D7：SentenceProcessor。
8. D8：Translation Package 与 TranslationManager。
9. D9：TargetSentence/AlignmentProcessor。
10. D10：PageMapping 与 coordinate_converter。
11. D11：DisplayLayout/DisplayBlock。
12. D12：OkularExporter。
13. D13：Validator、报告和缓存。
14. D14：Okular 集成测试与回归测试。

不得为了先看到一个 JSON 而跳过 Sentence、Alignment、PageMapping、CoordinateConverter 或 DisplayLayout；这些阶段是正确导出的必要数据基础。

## 9.4 测试策略

- 单元测试：每个模块的字段、边界和异常。
- 集成测试：相邻阶段数据契约。
- 回归测试：固定教材样本。
- Parser 测试：使用当前 Okular 真实 Parser。
- 页面测试：物理页、印刷页、Okular 索引和 bbox 对照。
- Overrides 测试：hash 一致、不一致、目标缺失和字段非法。
- 缓存测试：配置或输入变化后只重跑必要阶段。

---

# 10. 配置、版本、缓存与人工 Overrides

## 10.1 配置类型

| 文件 | 职责 |
|---|---|
| `config/default.json` | 通用默认参数 |
| `config/document.json` | 当前 PDF 的文档级参数和页面映射规则 |
| `config/type_mapping.json` | 内部逻辑类型到 Okular type/styles 的映射 |
| `config/glossary.json` | 术语表及版本 |

`config_version` 使用整数，表示配置结构版本。普通参数变化或术语更新不应自动升级配置结构版本。

## 10.2 配置优先级

普通可覆盖参数的优先级：

```text
CLI > document config > default config
```

只允许白名单字段被上层覆盖。领域配置文件（type_mapping、glossary）按自身结构独立管理，不进行无约束的全量深度合并。

每次运行记录：

- 原始配置文件 hash。
- CLI 覆盖项。
- 合并后的 effective_config。
- 各阶段实际参与计算的配置子集及 hash。

## 10.3 类型映射和术语表

- type_mapping 的输出值必须是非空字符串。
- 每个输出 type 必须在 Manifest `styles` 中定义。
- glossary 的内容变化通过内容 hash 或 glossary_version 追踪。
- 术语表变化不要求升级 config_version。
- 只修改 type_mapping 通常只需重跑 Exporter 和最终校验。
- 术语变化影响相关翻译任务，不需要重跑 Docling 解析和阅读顺序。

## 10.4 中间 JSON 统一封装

所有自动生成的中间 JSON 统一使用 `metadata + data`：

```json
{
  "metadata": {
    "schema_version": 1,
    "converter_version": "0.1.0",
    "document_id": "BOOK_001",
    "stage": "paragraphs",
    "generated_at": "2026-12-31T00:00:00Z"
  },
  "data": {
    "paragraphs": []
  }
}
```

Metadata 至少包括：

- `schema_version`：整数，当前中间数据结构版本。
- `converter_version`：转换器版本。
- `document_id`：文档唯一标识。
- `stage`：阶段标识。
- `generated_at`：生成时间，建议 ISO 8601 UTC。

每个阶段的 `data` 结构独立定义。禁止将所有阶段都强行塞入同一种数组结构。

该封装只适用于自动生成的中间 JSON。以下不使用该封装：

- Okular Manifest。
- Okular Chapter JSON。
- 独立 overrides 文件。
- 外部 Translation Package（其自身有独立根结构）。

## 10.5 Hash 类型

必须区分：

- **文件 SHA-256：** 输入文件字节指纹。
- **source_hash：** 规范化 Paragraph 原文指纹。
- **task_hash：** 翻译任务全部有效输入的指纹。
- **base_data_hash：** overrides 所依据的基础阶段数据指纹。
- **effective_config_hash：** 有效配置指纹。

不能将不同用途的 hash 混用。

## 10.6 缓存依赖

缓存依赖覆盖：

- SourceNormalizer
- ReadingOrderBuilder
- StructureBuilder
- ParagraphBuilder
- SentenceProcessor
- TranslationManager
- AlignmentProcessor
- PageMapping
- CoordinateConverter
- DisplayLayout
- OkularExporter
- Validator

典型失效规则：

| 变化 | 需要重跑 |
|---|---|
| PDF/Docling JSON 改变 | Source 及所有受影响下游阶段 |
| ReadingOrder 配置改变 | ReadingOrder 及下游结构阶段 |
| Paragraph 合并规则改变 | Structure/Paragraph 及下游相关阶段 |
| Sentence 切分规则改变 | Sentence 及翻译对齐、布局相关阶段 |
| glossary 改变 | 相关翻译任务及后续相关阶段 |
| type_mapping 改变 | Exporter、最终校验 |
| 页码映射改变 | PageMapping、相关 Layout、Exporter、最终校验 |
| bbox/布局策略改变 | DisplayLayout、Exporter、最终校验 |
| 只修改译文 | 对应 Translation/Alignment/Layout/Exporter，不重跑 Source |

缓存命中必须基于阶段实际输入依赖 hash，而不是简单看输出文件是否存在。

## 10.7 Overrides 格式与合并

overrides 是独立文件，不使用自动中间数据的 `metadata + data` 根结构。建议：

```json
{
  "schema_version": 1,
  "document_id": "BOOK_001",
  "stage": "reading_order",
  "base_data_hash": "sha256:...",
  "overrides": []
}
```

合并时：

1. 检查 schema_version、document_id、stage。
2. 检查 base_data_hash。
3. 根据稳定对象 ID 定位目标。
4. 校验 operation 和字段白名单。
5. 应用可确认的修正。
6. 对无法安全应用的条目生成冲突报告。
7. 保留原始 override，不静默覆盖。

base_data_hash 不匹配时，不因对象 ID 仍存在就自动认定修正仍有效；也不应全部静默丢弃。需要评估修正依赖字段，无法确认的交由人工处理。

## 10.8 翻译数据持久化

翻译记录至少保存：

- paragraph_id
- task_id
- source_text/source_hash
- translation_text
- target_language
- glossary_version
- provider
- model
- status
- 历史版本

原文变化时旧译文 stale，不覆盖历史。只改 bbox 不重新翻译。

## 10.9 每次运行的可复现记录

建议目录：

```text
runs/
└── <run_id>/
    ├── run_manifest.json
    ├── effective_config.json
    ├── input_hashes.json
    ├── stage_status.json
    └── logs/
```

`run_manifest.json` 至少记录：

- run_id、document_id。
- converter_version。
- Git commit。
- Python 版本。
- 关键依赖版本。
- 开始和结束时间。
- 有效配置 hash。
- 输入文件 hash。
- 最终运行状态。
- 输出路径。

`stage_status.json` 记录每个阶段的输入依赖、状态、开始结束时间、输出 hash、错误和警告。

这样能够判断某个中间 JSON 是由何种输入、配置和程序环境生成。

---

# 11. 端到端测试方案

## 11.1 固定测试对象

第一版固定回归样本：

**A First Course in the Finite Element Method**

输入文件建议：

```text
A_First_Course_in_the_Finite_Element_Method.pdf
A_First_Course_in_the_Finite_Element_Method.docling.json
```

第一版测试样本包含 30 个提取页面，对应 PDF 物理页 25–54，临时映射到印刷页 1–30。

注意：25–54 是本次测试样本覆盖的物理页范围，不代表原始 PDF 总页数。

## 11.2 当前 Docling 样本统计

| 对象类别 | 数量 |
|---|---:|
| text | 182 |
| list_item | 136 |
| page_header | 59 |
| page_footer | 30 |
| section_header | 26 |
| formula | 13 |
| caption | 13 |
| footnote | 1 |
| 合计文本对象 | 460 |
| groups | 16 |

当前样本 body 为空对象，groups 全部为 list，children 引用 text 对象。端到端测试必须覆盖这一真实结构。

## 11.3 端到端处理流程

```text
PDF + Docling JSON + document config
                |
                v
        SourceNormalizer
                |
                v
       ReadingOrderBuilder
                |
                v
        StructureBuilder
                |
                v
         ParagraphBuilder
                |
                v
        SentenceProcessor
                |
                v
        TranslationManager
                |
                v
       AlignmentProcessor
                |
                v
 PageMapping + CoordinateConverter
                |
                v
          DisplayLayout
                |
                v
         OkularExporter
                |
                v
            Validator
                |
                v
       Okular 实际加载测试
```

每一阶段必须落盘中间 JSON，并生成对应报告，保证可以检查、人工修改和断点续处理。

## 11.4 分阶段测试

### Test A：SourceNormalizer

检查：

- Docling JSON 正确读取。
- texts/groups/pages 解析。
- 空 body 不导致失败。
- SourceObject 数量和类别统计。
- provenance、bbox 和页面来源保留。

### Test B：ReadingOrderBuilder

检查：

- list group children 的顺序。
- 页面内阅读顺序。
- header/footer 处理。
- 公式、图片锚点。
- 多栏或不确定区域标记。

### Test C：StructureBuilder

检查：

- 标题层级。
- 正文 Paragraph 合并。
- List/ListItem 结构。
- Caption/Footnote。
- 跨页 Paragraph ID 稳定。
- 合并依据可追溯。

### Test D：Paragraph/Sentence

检查：

- source_spans 与源对象字符映射。
- Sentence 字符范围。
- 缩写、小数和公式标点。
- 跨页 Sentence 页面来源。
- 文本规范化前后偏移。

### Test E：Translation/Alignment

检查：

- Translation Package 导出导入。
- source_hash/task_hash。
- stale 检查。
- TargetSentence。
- 多对多 AlignmentGroup。
- 人工修订历史。

### Test F：PageMapping/Layout

检查：

- 物理页 25–54 对印刷页 1–30 的临时映射。
- Okular 页索引 24–53。
- 页面尺寸和 CropBox。
- 坐标原点和旋转。
- bbox 归一化。
- DisplayBlock 单页约束。
- 跨页译文分段策略。
- explicit mapping 与当前 Okular 能力边界。

### Test G：Exporter/Okular

检查：

- Manifest 结构。
- Chapter `translations` 字段。
- TranslationBlock 必需字段。
- 全文档 ID 唯一。
- segment 从 1 开始。
- type/style 对应。
- bbox 和 page 正确。
- Parser 章节模式加载。
- Okular 实际页面定位和显示。

## 11.5 Validator 数据范围

Validator 不只检查最终 JSON。还应读取 Paragraph、Sentence、Translation、Alignment、PageMapping 和 DisplayBlock 中间数据，核验关联、字符范围、stale 状态和页面映射。

## 11.6 验收标准

**数据完整性**

- 原始来源可追溯。
- 关键文本无静默丢失。
- 人工修正可复用。

**结构正确性**

- Paragraph/Sentence 关系正确。
- 列表、标题、公式和图片锚点处理合理。
- 跨页段落逻辑 ID 稳定。

**坐标正确性**

- 页码映射经确认。
- bbox 与实际页面一致。
- 旋转、裁剪和页面边界处理正确。

**Okular 兼容性**

- Manifest 和 Chapter JSON 通过当前 Parser。
- Okular 能实际加载。
- 页面定位和覆盖层显示符合预期。

**可维护性**

- 中间 JSON 可检查。
- overrides 独立保存。
- 缓存依赖可解释。
- 运行记录可复现。
- 错误可定位到阶段和对象。

## 11.7 第一版边界

第一版优先支持固定测试教材和结构相对明确的页面。复杂多栏、非连续页码映射、无法可靠分段的跨页翻译等情况必须报告并允许人工处理，不承诺全部自动完成。

---

# 12. 交付物、风险与后续实施

## 12.1 第一版交付物

1. Python 转换器源码。
2. 配置模板及配置校验。
3. 中间数据模型与版本定义。
4. Docling 输入适配。
5. ReadingOrder/Structure/Paragraph/Sentence 流程。
6. Translation Package 导入导出接口。
7. Alignment 和 DisplayBlock 流程。
8. PageMapping 与 CoordinateConverter。
9. Okular Exporter。
10. 分阶段 Validator 和报告。
11. 固定教材回归测试。
12. Okular 实际加载验证。
13. README、设计文档和字段字典。

## 12.2 主要风险

| 风险 | 影响 | 控制措施 |
|---|---|---|
| Docling schema 变化 | 输入解析失败或字段丢失 | 版本适配、原始对象保留、输入报告 |
| 阅读顺序不确定 | 段落拼接错误 | 证据优先级、needs_review、overrides |
| Paragraph 合并错误 | 翻译语义错误 | 保守合并、保留 source_fragments |
| 字符映射错位 | Sentence/DisplayBlock 无法追溯 | source_spans 和规范化映射 |
| 译文跨页分配不可靠 | 内容错页 | Alignment 或人工分段，禁止字符比例切分 |
| PDF 裁剪/旋转差异 | bbox 定位错误 | 页面几何核验和旋转测试 |
| Okular 只支持固定页码偏移 | explicit mapping 不兼容 | 拒绝导出或扩展 Okular |
| Parser 与设计文档漂移 | JSON 无法加载 | 以真实 Parser 为契约，集成测试 |
| 缓存错误复用 | 输出与输入不一致 | 阶段依赖 hash 和 run_manifest |
| overrides 失效 | 人工工作丢失 | 独立保存、base_data_hash、冲突报告 |

## 12.3 Git 管理建议

适合纳入版本控制：

- 转换器源码。
- 配置模板（不含密钥）。
- Schema/数据规范。
- 测试代码和小型 fixture。
- 文档、README、变更记录。

大型 PDF、完整 Docling JSON、运行缓存、临时输出和日志通常不应直接提交。应在 `.gitignore` 中明确处理。

文档建议路径：

```text
docs/translation/
├── Docling-Okular-Converter-Design-v1.0.1.md
└── Docling-Okular-Converter-Data-Dictionary-v1.0.1.md
```

旧设计草稿、既有 v1.0 规范和字段字典应保留，不以本文件覆盖历史资料。

## 12.4 尚需在实现阶段验证的事项

以下事项是明确的实现验证点，不应在设计阶段假定已经解决：

1. 当前 Docling JSON 的完整版本信息和所有字段变体。
2. Docling bbox 的实际坐标原点、单位和页面尺寸。
3. PDF CropBox/MediaBox 与 Okular 页面几何的对应关系。
4. 页面旋转变换。
5. 当前 Okular Parser 对所有字段的实际校验边界。
6. Manifest styles 的具体结构和绘制端支持。
7. 当前 Okular 固定页码偏移与 document config 的映射关系。
8. TranslationBlock ID 的持久化策略。
9. 句子切分器在教材样本中的准确性。
10. DisplayBlock 生成与中文实际排版之间的误差。

## 12.5 设计冻结原则

在进入实现前，必须确保：

- L2 与 L3 字段边界明确。
- 中间 JSON 封装一致。
- PageMapping 配置、运行结果和报告分离。
- DisplayBlock 是 TranslationBlock 唯一来源。
- 跨页译文不按字符比例切分。
- 当前 Okular 页码映射限制被明确执行。
- Parser 集成测试纳入验收。
- 计划功能没有被描述为已实现功能。

---

# 附录 A：统一文件命名

| 阶段 | 自动数据 | Overrides | 报告 |
|---|---|---|---|
| 输入/Source | `01_source_objects.json` | — | `01_input_report.json`、`01_source_report.json` |
| ReadingOrder | `02_reading_order.json` | `02_reading_order.overrides.json` | `02_reading_order_report.json` |
| Structure | `03_document_structure.json` | `03_document_structure.overrides.json` | `03_structure_report.json` |
| Paragraph | `04_paragraphs.json` | `04_paragraphs.overrides.json` | `04_paragraph_report.json` |
| Sentence | `05_sentences.json` | `05_sentences.overrides.json` | `05_sentence_report.json` |
| Translation | `06_translations.json` | `06_translations.overrides.json` | `06_translation_report.json` |
| Alignment | `07_alignments.json` | `07_alignments.overrides.json` | `07_alignment_report.json` |
| PageMapping | `08_page_mapping.json` | 由 document config 管理规则 | `08_page_mapping_report.json` |
| DisplayLayout | `08_display_layout.json` | `08_display_layout.overrides.json` | `08_layout_report.json` |
| Final | Manifest/Chapter JSON | — | `final_validation_report.json` |

注意：`08_page_mapping.json` 与 `08_display_layout.json` 是两个不同阶段产物，不得混称。

# 附录 B：关键 ID 约定

| 对象 | 字段 | 作用 |
|---|---|---|
| SourceObject | `source_id` | 源对象内部 ID |
| ReadingItem | `reading_item_id` | 阅读流项 ID |
| Paragraph | `paragraph_id` | 逻辑段落 ID |
| Sentence | `sentence_id` | 原文句子 ID |
| Translation | `translation_id` | 译文版本 ID |
| Translation task | `task_id` | 翻译任务 ID |
| TargetSentence | `target_sentence_id` | 译文句子 ID |
| AlignmentGroup | `alignment_id` | 对齐组 ID |
| DisplayBlock | `display_block_id` | 内部页面显示块 ID |
| Okular TranslationBlock | `id` | Exporter 生成的输出块 ID |
| List | `list_id` | 列表 ID |
| ListItem | `list_item_id` | 列表项目 ID |

保留 Okular JSON 的 `id` 与 `type` 两个字段：`id` 唯一标识 TranslationBlock，`type` 选择样式类别。内部 `display_block_id` 不替代 Okular `id`。

# 附录 C：术语

| 术语 | 定义 |
|---|---|
| SourceObject | 对 Docling 原始对象的规范化表示 |
| ReadingItem | 阅读顺序阶段输出的有序内容项 |
| Paragraph | 逻辑段落和段落级翻译单位 |
| Sentence | 原文句子及其字符/页面追踪单位 |
| Translation | Paragraph 级译文版本 |
| TargetSentence | 译文句子实体 |
| AlignmentGroup | 原文句子与译文句子的多对多关联 |
| PageMapping | physical_page、printed_page 和 okular_page 的映射 |
| DisplayBlock | 单页显示单位，是 TranslationBlock 唯一生成依据 |
| TranslationBlock | Okular C++/JSON 的页面级翻译显示对象 |
| Override | 独立保存的人工修正记录 |
| Translation Package | 转换器与外部翻译流程的交换包 |

---

**文档结束 — Docling → Okular 翻译数据转换器设计文档 v1.0.1**
