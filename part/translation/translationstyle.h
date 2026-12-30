#ifndef OKULAR_TRANSLATIONSTYLE_H
#define OKULAR_TRANSLATIONSTYLE_H

#include <QColor>
#include <QString>

struct TranslationStyle
{
    // 字号，单位 px
    int fontSize = 16;

    // true：根据 bbox 高度自动计算
    // false：使用 fontSize 固定字号
    bool autoFontSize = true;

    // 字体颜色
    QColor color = QColor(32, 32, 32);

    // 文字透明度，范围 0~255
    int opacity = 255;

    // 是否粗体
    bool bold = false;
};

#endif
