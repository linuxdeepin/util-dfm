// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <stubext.h>

#include <dfm-search/contentsearchapi.h>
#include <dfm-search/dsearch_global.h>
#include <dfm-search/field_names.h>
#include <dfm-search/ocrtextsearchapi.h>
#include <dfm-search/searchengine.h>
#include <dfm-search/searcherror.h>
#include <dfm-search/textsearchapi.h>

#include "test_file_utils.h"

#include <lucene++/Document.h>
#include <lucene++/FSDirectory.h>
#include <lucene++/Field.h>
#include <lucene++/IndexWriter.h>
#include <lucene++/LuceneHeaders.h>
#include <lucene++/NGramAnalyzer.h>

using namespace DFMSEARCH;
using namespace Lucene;
using namespace dfmsearchtest;

namespace {

struct TestDocument
{
    QString path;
    QString filename;
    QString content;
    QString ancestorPath;
    QString hidden = "N";
    qint64 modifyTime = 1710000000;
    qint64 birthTime = 1700000000;
    qint64 fileSize = 1024;
};

DocumentPtr buildDocument(const TestDocument &docData)
{
    DocumentPtr doc = newLucene<Document>();
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kPath, docData.path.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kFilename, docData.filename.toStdWString(),
                              Field::STORE_YES, Field::INDEX_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kContents, docData.content.toStdWString(),
                              Field::STORE_YES, Field::INDEX_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kAncestorPaths, docData.ancestorPath.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kIsHidden, docData.hidden.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kModifyTime, QString::number(docData.modifyTime).toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kBirthTime, QString::number(docData.birthTime).toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::Content::kFileSize, QString::number(docData.fileSize).toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    return doc;
}

DocumentPtr buildOcrDocument(const TestDocument &docData)
{
    DocumentPtr doc = newLucene<Document>();
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kPath, docData.path.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kFilename, docData.filename.toStdWString(),
                              Field::STORE_YES, Field::INDEX_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kOcrContents, docData.content.toStdWString(),
                              Field::STORE_YES, Field::INDEX_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kAncestorPaths, docData.ancestorPath.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kIsHidden, docData.hidden.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kModifyTime, QString::number(docData.modifyTime).toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kBirthTime, QString::number(docData.birthTime).toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kFileSize, QString::number(docData.fileSize).toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::OcrText::kCheckSum,
                              QStringLiteral("checksum-%1").arg(docData.filename).toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    return doc;
}

void createContentIndex(const QString &indexDir, const QList<TestDocument> &documents)
{
    QDir().mkpath(indexDir);

    IndexWriterPtr writer = newLucene<IndexWriter>(
            FSDirectory::open(indexDir.toStdWString()),
            newLucene<NGramAnalyzer>(1, 2),
            true,
            IndexWriter::MaxFieldLengthLIMITED);

    for (const TestDocument &doc : documents) {
        writer->addDocument(buildDocument(doc));
    }

    writer->close();
}

void createOcrIndex(const QString &indexDir, const QList<TestDocument> &documents)
{
    QDir().mkpath(indexDir);

    IndexWriterPtr writer = newLucene<IndexWriter>(
            FSDirectory::open(indexDir.toStdWString()),
            newLucene<NGramAnalyzer>(1, 2),
            true,
            IndexWriter::MaxFieldLengthLIMITED);

    for (const TestDocument &doc : documents) {
        writer->addDocument(buildOcrDocument(doc));
    }

    writer->close();
}

SearchOptions createBaseOptions(const QString &searchPath, const QString &indexDir)
{
    (void) indexDir;
    SearchOptions options;
    options.setSearchMethod(SearchMethod::Indexed);
    options.setSearchPath(searchPath);
    options.setSyncSearchTimeout(5);
    return options;
}

QStringList resultPaths(const SearchResultExpected &expected)
{
    QStringList paths;
    const SearchResultList results = expected.value();
    for (const SearchResult &result : results) {
        paths.append(result.path());
    }
    return paths;
}

}   // namespace

class tst_ContentSearchEngine : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void search_simpleContent_usesTemporaryIndex();
    void search_booleanAnd_matchesContentOnly();
    void search_booleanOr_matchesAnyContent();
    void search_booleanOr_matchesAnyOfThreeContents();
    void search_filenameAndContentMixed_requiresBoth();
    void search_mixedAnd_excludesPureFilenameOnlyMatches();
    void search_simpleOcr_usesTemporaryIndex();
    void search_ocrBooleanAnd_matchesOcrContentOnly();
    void search_ocrBooleanOr_matchesAnyOcrContent();
    void search_ocrFilenameAndContentMixed_requiresBoth();
    void search_ocrMixedAnd_excludesPureFilenameOnlyMatches();
    void search_contentAccessTimeFilter_postFiltersCandidates();
    void search_ocrAccessTimeFilter_postFiltersCandidates();
    void search_contentCurrentFolder_filtersNestedEntries();
    void search_contentCurrentFolder_appliesMaxResultsAfterFiltering();
    void search_ocrCurrentFolder_filtersNestedEntries();
    void search_contentFilterOnlyWithoutKeyword_isRejected();
    void search_ocrFilterOnlyWithoutKeyword_isRejected();
};

void tst_ContentSearchEngine::search_simpleContent_usesTemporaryIndex()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/alpha-report.txt", "alpha-report.txt", "alpha budget summary", rootDir },
                                     { rootDir + "/meeting-notes.txt", "meeting-notes.txt", "meeting notes and timeline", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(createBaseOptions(rootDir, indexDir));

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("budget"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/alpha-report.txt" });
}

void tst_ContentSearchEngine::search_booleanAnd_matchesContentOnly()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/roadmap.txt", "roadmap.txt", "alpha budget roadmap", rootDir },
                                     { rootDir + "/budget-only.txt", "budget-only.txt", "budget only", rootDir },
                                     { rootDir + "/alpha-only.txt", "alpha-only.txt", "alpha only", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(createBaseOptions(rootDir, indexDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget" }, SearchQuery::BooleanOperator::AND));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/roadmap.txt" });
}

void tst_ContentSearchEngine::search_booleanOr_matchesAnyContent()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/alpha.txt", "alpha.txt", "alpha planning", rootDir },
                                     { rootDir + "/budget.txt", "budget.txt", "budget tracking", rootDir },
                                     { rootDir + "/other.txt", "other.txt", "travel notes", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(createBaseOptions(rootDir, indexDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget" }, SearchQuery::BooleanOperator::OR));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/alpha.txt"));
    QVERIFY(paths.contains(rootDir + "/budget.txt"));
}

void tst_ContentSearchEngine::search_booleanOr_matchesAnyOfThreeContents()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/alpha.txt", "alpha.txt", "alpha planning", rootDir },
                                     { rootDir + "/budget.txt", "budget.txt", "budget tracking", rootDir },
                                     { rootDir + "/travel.txt", "travel.txt", "travel itinerary", rootDir },
                                     { rootDir + "/other.txt", "other.txt", "miscellaneous notes", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(createBaseOptions(rootDir, indexDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget", "travel" }, SearchQuery::BooleanOperator::OR));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 3);
    QVERIFY(paths.contains(rootDir + "/alpha.txt"));
    QVERIFY(paths.contains(rootDir + "/budget.txt"));
    QVERIFY(paths.contains(rootDir + "/travel.txt"));
    QVERIFY(!paths.contains(rootDir + "/other.txt"));
}

void tst_ContentSearchEngine::search_filenameAndContentMixed_requiresBoth()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/budget-alpha.txt", "budget-alpha.txt", "alpha roadmap", rootDir },
                                     { rootDir + "/budget-gamma.txt", "budget-gamma.txt", "gamma roadmap", rootDir },
                                     { rootDir + "/alpha-only.txt", "alpha-only.txt", "alpha roadmap", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    ContentOptionsAPI contentOptions(options);
    contentOptions.setFilenameKeyword("budget");

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("alpha"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/budget-alpha.txt" });
}

void tst_ContentSearchEngine::search_mixedAnd_excludesPureFilenameOnlyMatches()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/alpha-budget.txt", "alpha-budget.txt", "general notes", rootDir },
                                     { rootDir + "/alpha-plan.txt", "alpha-plan.txt", "budget implementation details", rootDir },
                                     { rootDir + "/budget-plan.txt", "budget-plan.txt", "alpha implementation details", rootDir },
                                     { rootDir + "/alpha-budget-content.txt", "alpha-budget-content.txt", "alpha budget implementation", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    ContentOptionsAPI contentOptions(options);
    contentOptions.setFilenameContentMixedAndSearchEnabled(true);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget" }, SearchQuery::BooleanOperator::AND));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 3);
    QVERIFY(!paths.contains(rootDir + "/alpha-budget.txt"));
    QVERIFY(paths.contains(rootDir + "/alpha-plan.txt"));
    QVERIFY(paths.contains(rootDir + "/budget-plan.txt"));
    QVERIFY(paths.contains(rootDir + "/alpha-budget-content.txt"));
}

void tst_ContentSearchEngine::search_simpleOcr_usesTemporaryIndex()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(rootDir));

    createOcrIndex(indexDir, {
                                 { rootDir + "/scan-a.png", "scan-a.png", "invoice amount recognized", rootDir },
                                 { rootDir + "/scan-b.png", "scan-b.png", "meeting room whiteboard", rootDir },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(createBaseOptions(rootDir, indexDir));

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("invoice"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/scan-a.png" });
}

void tst_ContentSearchEngine::search_ocrBooleanAnd_matchesOcrContentOnly()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(rootDir));

    createOcrIndex(indexDir, {
                                 { rootDir + "/receipt.png", "receipt.png", "invoice amount total", rootDir },
                                 { rootDir + "/amount-only.png", "amount-only.png", "amount only", rootDir },
                                 { rootDir + "/invoice-only.png", "invoice-only.png", "invoice only", rootDir },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(createBaseOptions(rootDir, indexDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "invoice", "amount" }, SearchQuery::BooleanOperator::AND));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/receipt.png" });
}

void tst_ContentSearchEngine::search_ocrBooleanOr_matchesAnyOcrContent()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(rootDir));

    createOcrIndex(indexDir, {
                                 { rootDir + "/invoice.png", "invoice.png", "invoice recognized", rootDir },
                                 { rootDir + "/budget.png", "budget.png", "budget recognized", rootDir },
                                 { rootDir + "/other.png", "other.png", "travel receipt", rootDir },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(createBaseOptions(rootDir, indexDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "invoice", "budget" }, SearchQuery::BooleanOperator::OR));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/invoice.png"));
    QVERIFY(paths.contains(rootDir + "/budget.png"));
}

void tst_ContentSearchEngine::search_ocrFilenameAndContentMixed_requiresBoth()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(rootDir));

    createOcrIndex(indexDir, {
                                 { rootDir + "/budget-invoice.png", "budget-invoice.png", "invoice details", rootDir },
                                 { rootDir + "/budget-other.png", "budget-other.png", "other details", rootDir },
                                 { rootDir + "/invoice-only.png", "invoice-only.png", "invoice details", rootDir },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    OcrTextOptionsAPI ocrOptions(options);
    ocrOptions.setFilenameKeyword("budget");

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("invoice"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/budget-invoice.png" });
}

void tst_ContentSearchEngine::search_ocrMixedAnd_excludesPureFilenameOnlyMatches()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(rootDir));

    createOcrIndex(indexDir, {
                                 { rootDir + "/invoice-budget.png", "invoice-budget.png", "generic text", rootDir },
                                 { rootDir + "/invoice-note.png", "invoice-note.png", "budget recognized", rootDir },
                                 { rootDir + "/budget-note.png", "budget-note.png", "invoice recognized", rootDir },
                                 { rootDir + "/invoice-budget-content.png", "invoice-budget-content.png", "invoice budget recognized", rootDir },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    OcrTextOptionsAPI ocrOptions(options);
    ocrOptions.setFilenameOcrContentMixedAndSearchEnabled(true);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "invoice", "budget" }, SearchQuery::BooleanOperator::AND));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 3);
    QVERIFY(!paths.contains(rootDir + "/invoice-budget.png"));
    QVERIFY(paths.contains(rootDir + "/invoice-note.png"));
    QVERIFY(paths.contains(rootDir + "/budget-note.png"));
    QVERIFY(paths.contains(rootDir + "/invoice-budget-content.png"));
}

void tst_ContentSearchEngine::search_contentAccessTimeFilter_postFiltersCandidates()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    const QString recentFile = rootDir + "/recent.txt";
    const QString oldFile = rootDir + "/old.txt";
    QVERIFY(createFileWithSize(recentFile, 16));
    QVERIFY(createFileWithSize(oldFile, 16));

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime oldTime = now.addDays(-10);
    const QDateTime recentTime = now.addSecs(-600);
    QVERIFY(setFileTimes(recentFile, oldTime, recentTime));
    QVERIFY(setFileTimes(oldFile, recentTime, oldTime));

    createContentIndex(indexDir, {
                                     { recentFile, "recent.txt", "common invoice text", rootDir },
                                     { oldFile, "old.txt", "common invoice text", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    TimeRangeFilter timeFilter;
    timeFilter.setTimeField(TimeField::AccessTime)
            .setRange(now.addSecs(-3600), now.addSecs(3600));
    options.setTimeRangeFilter(timeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("common"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { recentFile });
}

void tst_ContentSearchEngine::search_ocrAccessTimeFilter_postFiltersCandidates()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(rootDir));

    const QString recentFile = rootDir + "/recent.png";
    const QString oldFile = rootDir + "/old.png";
    QVERIFY(createFileWithSize(recentFile, 16));
    QVERIFY(createFileWithSize(oldFile, 16));

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime oldTime = now.addDays(-10);
    const QDateTime recentTime = now.addSecs(-600);
    QVERIFY(setFileTimes(recentFile, oldTime, recentTime));
    QVERIFY(setFileTimes(oldFile, recentTime, oldTime));

    createOcrIndex(indexDir, {
                                 { recentFile, "recent.png", "common invoice text", rootDir },
                                 { oldFile, "old.png", "common invoice text", rootDir },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    TimeRangeFilter timeFilter;
    timeFilter.setTimeField(TimeField::AccessTime)
            .setRange(now.addSecs(-3600), now.addSecs(3600));
    options.setTimeRangeFilter(timeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("common"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { recentFile });
}

void tst_ContentSearchEngine::search_contentCurrentFolder_filtersNestedEntries()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString subDir = rootDir + "/sub";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(subDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/direct.txt", "direct.txt", "common invoice direct", rootDir },
                                     { subDir + "/nested.txt", "nested.txt", "common invoice nested", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("common"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/direct.txt" });
}

void tst_ContentSearchEngine::search_contentCurrentFolder_appliesMaxResultsAfterFiltering()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString subDir = rootDir + "/sub";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(subDir));

    // 深层文档命中次数更多且排在前面，确保先截断会优先命中它们
    createContentIndex(indexDir, {
                                     { subDir + "/deep-one.txt", "deep-one.txt", "common common common common", rootDir },
                                     { subDir + "/deep-two.txt", "deep-two.txt", "common common common common", rootDir },
                                     { rootDir + "/direct.txt", "direct.txt", "common invoice", rootDir },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    options.setMaxResults(1);
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("common"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/direct.txt" });
}

void tst_ContentSearchEngine::search_ocrCurrentFolder_filtersNestedEntries()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString subDir = rootDir + "/sub";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(subDir));

    createOcrIndex(indexDir, {
                                 { rootDir + "/direct.png", "direct.png", "common invoice direct", rootDir },
                                 { subDir + "/nested.png", "nested.png", "common invoice nested", rootDir },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    options.setMaxResults(1);
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("common"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/direct.png" });
}

void tst_ContentSearchEngine::search_contentFilterOnlyWithoutKeyword_isRejected()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/content-index";
    QVERIFY(QDir().mkpath(rootDir));

    createContentIndex(indexDir, {
                                     { rootDir + "/large.txt", "large.txt", "common invoice text", rootDir, "N",
                                       1710000000, 1700000000, 4096 },
                             });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::contentIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    SizeRangeFilter sizeFilter;
    sizeFilter.setMin(1024);
    options.setSizeRangeFilter(sizeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Content));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(!expected.hasValue());
    QCOMPARE(expected.error().code().value(), static_cast<int>(ContentSearchErrorCode::KeywordTooShort));
}

void tst_ContentSearchEngine::search_ocrFilterOnlyWithoutKeyword_isRejected()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/ocr-docs";
    const QString indexDir = tempDir.path() + "/ocr-index";
    QVERIFY(QDir().mkpath(rootDir));

    createOcrIndex(indexDir, {
                                 { rootDir + "/large.png", "large.png", "common invoice text", rootDir, "N",
                                   1710000000, 1700000000, 4096 },
                         });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::ocrTextIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir, indexDir);
    SizeRangeFilter sizeFilter;
    sizeFilter.setMin(1024);
    options.setSizeRangeFilter(sizeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::Ocr));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(!expected.hasValue());
    QCOMPARE(expected.error().code().value(), static_cast<int>(OcrTextSearchErrorCode::KeywordTooShort));
}

QObject *create_tst_ContentSearchEngine()
{
    return new tst_ContentSearchEngine();
}

#include "tst_content_search_engine.moc"
