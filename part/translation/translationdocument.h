#ifndef OKULAR_TRANSLATIONDOCUMENT_H
#define OKULAR_TRANSLATIONDOCUMENT_H

#include "translationblock.h"
#include "translationstyle.h"

#include <QMap>
#include <QString>
#include <QVector>

class TranslationDocument
{
public:
    // 从 JSON 文件加载翻译数据
    bool loadFromJson(
        const QString &filePath,
        QString *errorMessage = nullptr
    );

    // 清空当前翻译文档
    void clear();

    // 图书印刷页码 -> PDF 物理页码（从 1 开始）
    int bookPageToPdfPage(int bookPage) const;

    // 图书印刷页码 -> Okular 内部页码（从 0 开始）
    int bookPageToOkularPage(int bookPage) const;
    // Okular 内部页码（从 0 开始）-> 图书印刷页码（从 1 开始）
    int okularPageToBookPage(int okularPageIndex) const;

    // 根据 Okular 内部页码查询翻译文本块
    QVector<TranslationBlock> blocksForOkularPage(
        int okularPageIndex
    ) const;

    // 根据图书印刷页码查询翻译文本块
    QVector<TranslationBlock> blocksForBookPage(int bookPage) const;

    int coverPages() const;
    int contentsPages() const;
    int blockCount() const;
    // 根据类别查询样式
    TranslationStyle styleForType(const QString &type) const;
private:
    int m_coverPages = 0;
    int m_contentsPages = 0;

    QVector<TranslationBlock> m_blocks;
    QMap<QString, TranslationStyle> m_styles;
};

#endif
