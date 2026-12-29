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
        qInfo() << "Source:" << block.sourceText;
        qInfo() << "Translation:" << block.translatedText;
        qInfo() << "BBox:" << block.bbox;
    }

    return 0;
}
