#include "translationdocument.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <cmath>

namespace
{

bool readNonNegativeInteger(
    const QJsonObject &object,
    const QString &key,
    int &result
)
{
    const QJsonValue value = object.value(key);

    if (!value.isDouble()) {
        return false;
    }

    const double number = value.toDouble();

    if (!std::isfinite(number) ||
        number < 0 ||
        number > 2147483647.0 ||
        std::floor(number) != number) {
        return false;
    }

    result = static_cast<int>(number);
    return true;
}

bool readPositiveInteger(
    const QJsonObject &object,
    const QString &key,
    int &result
)
{
    if (!readNonNegativeInteger(object, key, result)) {
        return false;
    }

    return result > 0;
}

void setError(QString *errorMessage, const QString &message)
{
    if (errorMessage) {
        *errorMessage = message;
    }
}

} // namespace

void TranslationDocument::clear()
{
    m_coverPages = 0;
    m_contentsPages = 0;
    m_blocks.clear();
}

bool TranslationDocument::loadFromJson(
    const QString &filePath,
    QString *errorMessage
)
{
    QFile file(filePath);

    if (!file.open(QIODevice::ReadOnly)) {
        setError(
            errorMessage,
            QStringLiteral("Cannot open JSON file: %1")
                .arg(file.errorString())
        );
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument json =
        QJsonDocument::fromJson(file.readAll(), &parseError);

    if (parseError.error != QJsonParseError::NoError ||
        !json.isObject()) {
        setError(
            errorMessage,
            QStringLiteral("Invalid JSON: %1")
                .arg(parseError.errorString())
        );
        return false;
    }

    const QJsonObject root = json.object();

    // 读取页码映射配置
    const QJsonValue mappingValue =
        root.value(QStringLiteral("page_mapping"));

    if (!mappingValue.isObject()) {
        setError(
            errorMessage,
            QStringLiteral("Missing or invalid page_mapping object")
        );
        return false;
    }

    const QJsonObject mapping = mappingValue.toObject();

    int coverPages = 0;
    int contentsPages = 0;

    if (!readNonNegativeInteger(
            mapping,
            QStringLiteral("cover_pages"),
            coverPages)) {
        setError(
            errorMessage,
            QStringLiteral("Invalid page_mapping.cover_pages")
        );
        return false;
    }

    if (!readNonNegativeInteger(
            mapping,
            QStringLiteral("contents_pages"),
            contentsPages)) {
        setError(
            errorMessage,
            QStringLiteral("Invalid page_mapping.contents_pages")
        );
        return false;
    }

    // 读取翻译文本块
    const QJsonValue translationsValue =
        root.value(QStringLiteral("translations"));

    if (!translationsValue.isArray()) {
        setError(
            errorMessage,
            QStringLiteral("Missing or invalid translations array")
        );
        return false;
    }

    const QJsonArray translations =
        translationsValue.toArray();

    QVector<TranslationBlock> blocks;
    blocks.reserve(translations.size());

    for (qsizetype i = 0; i < translations.size(); ++i) {
        if (!translations.at(i).isObject()) {
            setError(
                errorMessage,
                QStringLiteral("translations[%1] is not an object").arg(i)
            );
            return false;
        }

        const QJsonObject object =
            translations.at(i).toObject();

        TranslationBlock block;

        block.id = object.value(QStringLiteral("id")).toString();

        if (block.id.isEmpty()) {
            setError(
                errorMessage,
                QStringLiteral("translations[%1]: missing id").arg(i)
            );
            return false;
        }

        if (!readPositiveInteger(
                object,
                QStringLiteral("page"),
                block.bookPage)) {
            setError(
                errorMessage,
                QStringLiteral("translations[%1]: invalid page").arg(i)
            );
            return false;
        }

        const QJsonValue bboxValue =
            object.value(QStringLiteral("bbox"));

        if (!bboxValue.isArray()) {
            setError(
                errorMessage,
                QStringLiteral("translations[%1]: bbox must be an array").arg(i)
            );
            return false;
        }

        const QJsonArray bbox = bboxValue.toArray();

        if (bbox.size() != 4) {
            setError(
                errorMessage,
                QStringLiteral("translations[%1]: bbox must contain 4 numbers").arg(i)
            );
            return false;
        }

        double coordinates[4];

        for (qsizetype j = 0; j < 4; ++j) {
            if (!bbox.at(j).isDouble()) {
                setError(
                    errorMessage,
                    QStringLiteral("translations[%1]: bbox contains a non-number").arg(i)
                );
                return false;
            }

            coordinates[j] = bbox.at(j).toDouble();

            if (!std::isfinite(coordinates[j]) ||
                coordinates[j] < 0.0 ||
                coordinates[j] > 1.0) {
                setError(
                    errorMessage,
                    QStringLiteral("translations[%1]: bbox coordinate out of range").arg(i)
                );
                return false;
            }
        }

        const double left = coordinates[0];
        const double top = coordinates[1];
        const double right = coordinates[2];
        const double bottom = coordinates[3];

        if (right <= left || bottom <= top) {
            setError(
                errorMessage,
                QStringLiteral("translations[%1]: invalid bbox geometry").arg(i)
            );
            return false;
        }

        // QRectF 使用 x, y, width, height
        block.bbox = QRectF(
            left,
            top,
            right - left,
            bottom - top
        );

        block.sourceText =
            object.value(QStringLiteral("source")).toString();

        block.translatedText =
            object.value(QStringLiteral("translation")).toString();

        blocks.append(block);
    }

    // 所有数据校验成功后，再更新当前对象
    m_coverPages = coverPages;
    m_contentsPages = contentsPages;
    m_blocks = std::move(blocks);

    if (errorMessage) {
        errorMessage->clear();
    }

    return true;
}

int TranslationDocument::bookPageToPdfPage(int bookPage) const
{
    if (bookPage < 1) {
        return -1;
    }

    const qint64 pdfPage =
        static_cast<qint64>(bookPage) +
        m_coverPages +
        m_contentsPages;

    if (pdfPage > 2147483647) {
        return -1;
    }

    return static_cast<int>(pdfPage);
}

int TranslationDocument::bookPageToOkularPage(int bookPage) const
{
    const int pdfPage = bookPageToPdfPage(bookPage);

    if (pdfPage < 1) {
        return -1;
    }

    return pdfPage - 1;
}
int TranslationDocument::okularPageToBookPage(int okularPageIndex) const
{
    if (okularPageIndex < 0) {
        return -1;
    }

    const qint64 bookPage =
        static_cast<qint64>(okularPageIndex) + 1
        - m_coverPages
        - m_contentsPages;

    if (bookPage < 1 || bookPage > 2147483647) {
        return -1;
    }

    return static_cast<int>(bookPage);
}


QVector<TranslationBlock>
TranslationDocument::blocksForBookPage(int bookPage) const
{
    QVector<TranslationBlock> result;

    for (const TranslationBlock &block : m_blocks) {
        if (block.bookPage == bookPage) {
            result.append(block);
        }
    }

    return result;
}

QVector<TranslationBlock>
TranslationDocument::blocksForOkularPage(int okularPageIndex) const
{
    const int bookPage = okularPageToBookPage(okularPageIndex);

    if (bookPage < 1) {
        return {};
    }

    return blocksForBookPage(bookPage);
}

int TranslationDocument::coverPages() const
{
    return m_coverPages;
}

int TranslationDocument::contentsPages() const
{
    return m_contentsPages;
}

int TranslationDocument::blockCount() const
{
    return m_blocks.size();
}
