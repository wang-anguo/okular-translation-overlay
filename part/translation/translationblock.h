#ifndef OKULAR_TRANSLATIONBLOCK_H
#define OKULAR_TRANSLATIONBLOCK_H

#include <QRectF>
#include <QString>

struct TranslationBlock
{
    QString id;

    // 图书印刷页码，从 1 开始
    int bookPage = 0;

    // 归一化 bbox：left, top, right, bottom
    QRectF bbox;

    QString sourceText;
    QString translatedText;
};

#endif
