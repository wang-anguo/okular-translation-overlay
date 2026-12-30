#include "translationdocument.h"

#include <QCoreApplication>
#include <QDebug>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    if (argc < 2) {
        qCritical() << "Usage: translationdocument_test <json-file>";
        return 1;
    }

    TranslationDocument document;
    QString error;

    if (!document.loadFromJson(QString::fromLocal8Bit(argv[1]), &error)) {
        qCritical() << "JSON load failed:" << error;
        return 2;
    }

    qInfo() << "Block count:" << document.blockCount();
    qInfo() << "Cover pages:" << document.coverPages();
    qInfo() << "Contents pages:" << document.contentsPages();

    const int bookPage = 25;

    qInfo() << "Book page:" << bookPage;
    qInfo() << "PDF physical page:"
            << document.bookPageToPdfPage(bookPage);
    qInfo() << "Okular page index:"
            << document.bookPageToOkularPage(bookPage);

    const auto blocks = document.blocksForBookPage(bookPage);

    qInfo() << "Blocks on book page" << bookPage
            << ":" << blocks.size();

    for (const auto &block : blocks) {
        qInfo() << "ID:" << block.id;
        qInfo() << "Type:" << block.type;
        qInfo() << "Source:" << block.sourceText;
        qInfo() << "Translation:" << block.translatedText;
        qInfo() << "BBox:" << block.bbox;

    }
    // 测试三种文本样式
    const QStringList styleTypes = {
        QStringLiteral("body"),
        QStringLiteral("header1"),
        QStringLiteral("header2"),
        QStringLiteral("unknown")
    };

    for (const QString &type : styleTypes) {
        const TranslationStyle style =
            document.styleForType(type);

        qInfo() << "Style:" << type
                << "fontSize:" << style.fontSize
                << "autoFontSize:" << style.autoFontSize
                << "color:" << style.color.name()
                << "opacity:" << style.opacity
                << "bold:" << style.bold;
    }

    // 测试加载失败时是否保留原有数据
    const int originalBlockCount = document.blockCount();
    const int originalCoverPages = document.coverPages();
    const int originalContentsPages = document.contentsPages();

    const TranslationStyle originalBodyStyle =
        document.styleForType(QStringLiteral("body"));

    QString invalidError;

    const bool invalidLoadResult =
        document.loadFromJson(
            QStringLiteral("/tmp/translation-invalid.json"),
            &invalidError
        );

    qInfo() << "Invalid load result:" << invalidLoadResult;
    qInfo() << "Invalid load error:" << invalidError;

    qInfo() << "Block count preserved:"
            << (document.blockCount() == originalBlockCount);

    qInfo() << "Cover pages preserved:"
            << (document.coverPages() == originalCoverPages);

    qInfo() << "Contents pages preserved:"
            << (document.contentsPages() == originalContentsPages);

    const TranslationStyle currentBodyStyle =
        document.styleForType(QStringLiteral("body"));

    qInfo() << "Body style preserved:"
            << (currentBodyStyle.fontSize == originalBodyStyle.fontSize &&
                currentBodyStyle.color == originalBodyStyle.color &&
                currentBodyStyle.opacity == originalBodyStyle.opacity &&
                currentBodyStyle.bold == originalBodyStyle.bold &&
                currentBodyStyle.autoFontSize == originalBodyStyle.autoFontSize);

    return 0;
}
