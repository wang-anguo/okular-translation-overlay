# Okular 双语翻译转换器字段级数据字典

**版本：** 1.0（设计稿）  
**对应文档：** Okular 双语翻译转换器数据规范 v1.0

## 1. 数据层次

转换器内部采用三层数据结构：

| 层次 | 名称 | 职责 |
|---|---|---|
| L1 | Source Data | Docling 原始数据 |
| L2 | Intermediate Data | 转换器内部标准化数据 |
| L3 | Output Data | Okular JSON 数据 |

```text
Docling JSON
    |
    v
Source Data
    |
    v
Intermediate Data
    |-- 文档结构
    |-- 阅读顺序
    |-- 段落与列表
    |-- 句子及对齐
    |-- 页面归属
    |-- bbox
    |-- 排版信息
    |
    v
Output Data
    |-- manifest.json
    |-- chapter_XX.json
    |-- layout_report.json
```

## 2. L1：Docling 原始数据字段

### 2.1 文档级字段

| 字段 | 含义 | 处理方式 |
|---|---|---|
| schema_name | JSON schema 标识 | 读取 |
| version | Docling 数据版本 | 保存 |
| name | 文档名称 | 保存 |
| origin | 来源信息 | 暂存/解析 |
| furniture | 页面页眉页脚等信息 | 按规则处理 |
| body | 正文结构 | 解析 |
| groups | 分组对象集合 | 解析 |
| texts | 文本对象集合 | 解析 |
| pictures | 图片对象集合 | 第一版忽略 |
| tables | 表格对象集合 | 待确认处理策略 |
| key_value_items | 键值对象集合 | 待确认处理策略 |
| form_items | 表单对象集合 | 待确认处理策略 |
| pages | 页面信息 | 读取尺寸及页码 |

注意：当前真实 JSON 根节点直接包含 `schema_name`、`version`、`name`、`origin`、`furniture`、`body`、`groups`、`texts`、`pictures`、`tables`、`key_value_items`、`form_items`、`pages`。不存在 `document` 包装层。`body` 是对象，但本次检查发现其 keys 为空、`children` 数量为 0；不能据此继续假定 `document.body.children` 路径。应根据真实 JSON 的 `groups`、`texts` 和 `body` 内容重新确认阅读顺序来源。

### 2.2 文本对象字段

| 字段 | 含义 | 转换规则 |
|---|---|---|
| self_ref | 对象引用 ID | 保存为 source_ref |
| parent | 父对象引用 | 用于结构识别 |
| children | 子对象引用 | 用于阅读流重建（若存在） |
| label | Docling 对象类型 | 决定处理类别 |
| text | 当前文本内容 | 主要文本输入 |
| orig | 原始线性化文本 | 辅助验证 |
| prov | 来源信息 | 页面归属和坐标 |
| content_layer | 内容层级 | 暂存，后续评估 |
| enumerated | 是否有序编号 | 列表属性 |
| marker | 列表标记 | 原样保留 |
| level | 标题层级等结构信息 | 仅在实际存在时读取 |

字段必须先在真实对象中确认存在，再进入解析器。不得把逻辑字段路径当成已验证的 JSON 路径。

### 2.3 provenance 字段

| 字段 | 含义 | 转换规则 |
|---|---|---|
| prov.page_no | PDF 物理页码 | 转换为 bookPage |
| prov.bbox | 原始对象坐标 | 转换为归一化坐标 |
| prov.charspan | 原文字符范围 | 用于文本来源验证 |
| charspan.start | 字符起始位置 | 半开区间起点 |
| charspan.end | 字符结束位置 | 半开区间终点 |

字符范围采用半开区间 `[start, end)`。

注意：

1. `charspan` 对应 `orig`，不能默认对应 `text`。
2. `list_item` 的 `orig` 可能包含 marker 前缀，而 `text` 不包含。
3. 不得直接使用 `charspan` 切割所有类型的 `text`。
4. 跨页对象可能存在多个 provenance 记录。
5. 多个 provenance 记录必须按实际字符范围与页面信息关联。

### 2.4 页面字段

| 字段 | 含义 | 转换规则 |
|---|---|---|
| page_no | PDF 物理页码 | 作为来源页码 |
| size.width | 页面宽度 | bbox 归一化 |
| size.height | 页面高度 | bbox 归一化及 Y 轴转换 |

当前测试页面没有发现旋转和裁剪尺寸差异。第一版暂按页面尺寸一致处理。

## 3. L2：转换器内部标准化字段

内部字段不受 Okular 当前 JSON 格式限制，可以保留分析和排版所需的额外信息。

### 3.1 Document

| 字段 | 类型 | 含义 |
|---|---|---|
| document_id | string | 文档唯一标识 |
| title | string | 文档标题 |
| source_pdf | string | 原始 PDF 路径 |
| source_json | string | Docling JSON 路径 |
| cover_pages | integer | 封面页数 |
| contents_pages | integer | 目录页数 |
| chapters | array | 章节集合 |

### 3.2 Chapter

| 字段 | 类型 | 含义 |
|---|---|---|
| chapter_id | string | 章节唯一 ID |
| title | string | 章节标题 |
| start_page | integer | 起始图书印刷页码 |
| end_page | integer | 结束图书印刷页码 |
| source_page_start | integer | 起始 PDF 物理页码 |
| source_page_end | integer | 结束 PDF 物理页码 |
| reading_stream | array | 章节阅读流 |

### 3.3 SourceObject

| 字段 | 类型 | 含义 |
|---|---|---|
| source_ref | string | Docling self_ref |
| parent_ref | string/null | 父对象引用 |
| label | string | Docling label |
| text | string | 原始 text |
| orig | string | 原始 orig |
| marker | string | 原始列表标记 |
| enumerated | boolean | 是否有序列表 |
| source_pages | array | 对象涉及的 PDF 物理页 |
| source_bboxes | array | 原始页面 bbox |
| charspans | array | 字符来源范围 |
| reading_order | integer | 章节阅读流顺序 |

### 3.4 ReadingItem

阅读流用于保留文本、公式和列表之间的顺序关系。

| 字段 | 类型 | 含义 |
|---|---|---|
| reading_item_id | string | 阅读流对象 ID |
| reading_order | integer | 顺序编号 |
| item_kind | enum | text / formula / list |
| source_ref | string | 原始对象引用 |
| parent_ref | string/null | 父对象 |
| text | string/null | 可读文本 |
| source_pages | array | 涉及页面 |

公式对象必须作为阅读流锚点保留，但不作为普通翻译文本。

### 3.5 Paragraph

| 字段 | 类型 | 含义 |
|---|---|---|
| paragraph_id | string | 逻辑段落唯一 ID |
| source_refs | array | 来源对象 ID |
| paragraph_type | enum | body / header / caption / footnote |
| source_text | string | 完整英文段落 |
| source_pages | array | 涉及页面 |
| sentences | array | 英文句子集合 |
| boundary_method | string | 段落边界判断方法 |
| confidence | enum | high / medium / low |
| status | enum | ok / needs_review |

示例：

```json
{
  "paragraph_id": "P001",
  "boundary_method": "reading_order_and_bbox",
  "confidence": "medium",
  "status": "needs_review"
}
```

### 3.6 Sentence

| 字段 | 类型 | 含义 |
|---|---|---|
| sentence_id | string | 句子唯一 ID |
| paragraph_id | string | 所属段落 |
| sentence_index | integer | 段落内顺序 |
| source_text | string | 英文句子 |
| source_start | integer | 在段落中的起始字符位置 |
| source_end | integer | 在段落中的结束字符位置 |
| start_page | integer | 起始 PDF 物理页码 |
| end_page | integer | 结束 PDF 物理页码 |
| crosses_page | boolean | 是否跨页 |

句子页面归属以 `start_page` 为准。

### 3.7 Translation

| 字段 | 类型 | 含义 |
|---|---|---|
| translation_id | string | 翻译记录 ID |
| paragraph_id | string | 所属逻辑段落 |
| source_text | string | 完整英文段落 |
| translated_text | string | 完整中文译文 |
| model | string | 翻译模型标识 |
| status | enum | pending / translated / failed |
| alignment_status | enum | pending / aligned / needs_review |

### 3.8 AlignmentGroup

| 字段 | 类型 | 含义 |
|---|---|---|
| alignment_id | string | 对齐组 ID |
| paragraph_id | string | 所属段落 |
| source_sentence_ids | array | 英文句子 ID |
| translated_sentences | array | 对应中文句子 |
| order | integer | 对齐组顺序 |
| status | enum | ok / needs_review |

一个对齐组允许多个英文句子对应多个中文句子。不能按中英文字符数比例拆分翻译结果。

### 3.9 List 与 ListItem

List：

| 字段 | 类型 | 含义 |
|---|---|---|
| list_id | string | 列表唯一 ID |
| source_ref | string | Docling group 引用 |
| list_items | array | 列表项目 |
| source_pages | array | 涉及页面 |

ListItem：

| 字段 | 类型 | 含义 |
|---|---|---|
| list_item_id | string | 列表项目 ID |
| list_id | string | 所属列表 |
| source_ref | string | Docling list_item 引用 |
| source_text | string | 英文项目文本 |
| translated_text | string | 中文项目文本 |
| marker | string | 原始 marker |
| enumerated | boolean | 是否有序列表 |
| source_bbox | object | 原始正文区域 |
| status | enum | ok / needs_review |

列表 marker 与正文分开保存。

### 3.10 DisplayBlock

| 字段 | 类型 | 含义 |
|---|---|---|
| id | string | TranslationBlock 唯一 ID |
| paragraph_id | string | 所属段落 |
| sentence_ids | array | 包含的英文句子 ID |
| segment | integer | 段落内显示顺序 |
| type | string | Okular 样式类型 |
| book_page | integer | 图书印刷页码 |
| source_bbox | object | 英文原文区域 |
| display_bbox | object | 中文实际显示区域 |
| source_text | string | 当前块英文文本 |
| translated_text | string | 当前块中文译文 |
| layout_status | enum | ok / overflow / needs_review |

最终 Okular JSON 的 `bbox` 对应 `display_bbox`。

## 4. L3：Okular 输出字段

### 4.1 Manifest

| 字段 | 类型 | 必需 | 含义 |
|---|---|---|---|
| title | string | 是 | 文档标题 |
| cover_pages | integer | 是 | 封面页数 |
| contents_pages | integer | 是 | 目录页数 |
| chapters | array | 是 | 章节列表 |

章节条目：

| 字段 | 类型 | 必需 | 含义 |
|---|---|---|---|
| id | string | 是 | 章节 ID |
| title | string | 是 | 章节标题 |
| file | string | 是 | 章节 JSON 文件名 |
| start_page | integer | 是 | 起始图书印刷页码 |
| end_page | integer | 是 | 结束图书印刷页码 |

### 4.2 Chapter JSON

| 字段 | 类型 | 必需 | 含义 |
|---|---|---|---|
| chapter_id | string | 是 | 章节 ID |
| translations | array | 是 | 翻译块集合 |

### 4.3 TranslationBlock

| JSON 字段 | 类型 | 必需 | 含义 |
|---|---|---|---|
| id | string | 是 | 唯一显示块 ID |
| paragraph_id | string | 是 | 逻辑段落 ID |
| sentence_ids | array | 是 | 英文句子 ID |
| segment | integer | 是 | 段落内顺序 |
| type | string | 是 | 显示类型 |
| page | integer | 是 | 图书印刷页码 |
| bbox | array[4] | 是 | 归一化显示区域 |
| source | string | 是 | 英文源文 |
| translation | string | 是 | 中文译文 |

字段映射：

| 内部字段 | Okular JSON |
|---|---|
| id | id |
| paragraph_id | paragraph_id |
| sentence_ids | sentence_ids |
| segment | segment |
| type | type |
| book_page | page |
| display_bbox | bbox |
| source_text | source |
| translated_text | translation |

内部字段 `source_bbox`、`layout_status`、`alignment_status`、`boundary_method` 等不直接写入当前 Okular JSON。

## 5. 排版检查报告

| 字段 | 类型 | 含义 |
|---|---|---|
| block_id | string | 对应显示块 ID |
| status | enum | ok / overflow / needs_review |
| reason | string | 问题原因 |
| page | integer | 图书印刷页码 |
| measured_width | number/null | 实际排版宽度 |
| measured_height | number/null | 实际排版高度 |
| available_width | number/null | 可用宽度 |
| available_height | number/null | 可用高度 |
| font_size | number/null | 最终使用字号 |

原因代码建议：

- `translation_exceeds_page_height`
- `translation_exceeds_page_width`
- `alignment_incomplete`
- `paragraph_boundary_uncertain`
- `source_text_mismatch`
- `invalid_bbox`

## 6. ID 命名规则

| 对象 | 示例 |
|---|---|
| 原始对象 | `texts_286` |
| 逻辑段落 | `P001` |
| 英文句子 | `P001_s001` |
| 列表 | `L001` |
| 列表项目 | `L001_i001` |
| 显示块 | `P001_page49` |
| 句子组对齐 | `P001_a001` |

ID 必须稳定、唯一。重新生成数据时，不能只依赖数组当前下标而导致所有 ID 无意义地变化；应尽可能使用 Docling 原始引用及稳定结构信息。

## 7. 尚未冻结的字段

| 字段或功能 | 当前状态 | 下一步 |
|---|---|---|
| Docling JSON 根路径 | 本轮发现根节点无 `document` 包装层 | 按真实结构核对 |
| body.children 阅读顺序 | 本轮检查为空 | 重新确认阅读顺序来源 |
| provenance 多页记录格式 | 已知基本形式 | 编写解析测试 |
| list_item 控制字符清洗 | 未确定 | 检查原文及页面 |
| list marker 独立绘制 | 需要扩展 | 修改 Okular |
| DisplayBlock ID 稳定性 | 设计中 | 编写重复运行测试 |
| 中文句子切分字段 | 设计中 | 确定对齐结果格式 |
| 排版测量字段 | 设计中 | QTextDocument 实测 |
| tables / key_value_items / form_items | 尚未确定 | 检查是否出现在目标教材内容中 |

**开发约束：** L1 字段必须能在真实输入 JSON 中找到；L2 字段由转换器明确计算或生成；L3 字段必须符合 Okular parser 的实际要求。不得把假设字段路径写成已验证事实。
