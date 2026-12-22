// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <stubext.h>

#include <dfm-search/dsearch_global.h>
#include <dfm-search/field_names.h>
#include <dfm-search/filenamesearchapi.h>
#include <dfm-search/searchengine.h>
#include <dfm-search/searcherror.h>
#include <dfm-search/timerangefilter.h>
#include <dfm-search/sizerangefilter.h>
#include <dfm-search-lib/utils/searchutility.h>

#include "test_file_utils.h"

#include <lucene++/Document.h>
#include <lucene++/FSDirectory.h>
#include <lucene++/Field.h>
#include <lucene++/IndexWriter.h>
#include <lucene++/LuceneHeaders.h>
#include <lucene++/NGramAnalyzer.h>
#include <lucene++/NumericField.h>

using namespace DFMSEARCH;
using namespace Lucene;
using namespace dfmsearchtest;

namespace {

struct TestDocument
{
    QString path;
    QString filename;
    QString fileType;
    QString fileExt;
    QString pinyin;
    QString pinyinAcronym;
    QString hidden = "N";
    qint64 modifyTime = 1710000000;
    qint64 birthTime = 1700000000;
    qint64 fileSize = 1024;
    QString fileSizeStr = "1 KB";
};

QStringList ancestorPathsForDocument(const QString &path)
{
    QStringList ancestors;
    QFileInfo info(path);
    QDir dir = info.dir();

    while (dir.exists()) {
        const QString current = QDir::cleanPath(dir.absolutePath());
        ancestors.append(current);
        if (!dir.cdUp()) {
            break;
        }
    }

    ancestors.removeDuplicates();
    return ancestors;
}

DocumentPtr buildDocument(const TestDocument &docData)
{
    DocumentPtr doc = newLucene<Document>();

    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kFullPath, docData.path.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kFileName, docData.filename.toStdWString(),
                              Field::STORE_YES, Field::INDEX_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kFileNameLower, docData.filename.toLower().toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kFileType, docData.fileType.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kFileExt, docData.fileExt.toLower().toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kPinyin, docData.pinyin.toStdWString(),
                              Field::STORE_YES, Field::INDEX_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kPinyinAcronym, docData.pinyinAcronym.toStdWString(),
                              Field::STORE_YES, Field::INDEX_ANALYZED));
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kIsHidden, docData.hidden.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    NumericFieldPtr modifyTimeField = newLucene<NumericField>(LuceneFieldNames::FileName::kModifyTime,
                                                              Field::STORE_YES, true);
    modifyTimeField->setLongValue(docData.modifyTime);
    doc->add(modifyTimeField);

    NumericFieldPtr birthTimeField = newLucene<NumericField>(LuceneFieldNames::FileName::kBirthTime,
                                                             Field::STORE_YES, true);
    birthTimeField->setLongValue(docData.birthTime);
    doc->add(birthTimeField);

    NumericFieldPtr fileSizeField = newLucene<NumericField>(LuceneFieldNames::FileName::kFileSize,
                                                            Field::STORE_YES, true);
    fileSizeField->setLongValue(docData.fileSize);
    doc->add(fileSizeField);
    doc->add(newLucene<Field>(LuceneFieldNames::FileName::kFileSizeStr, docData.fileSizeStr.toStdWString(),
                              Field::STORE_YES, Field::INDEX_NOT_ANALYZED));

    for (const QString &ancestor : ancestorPathsForDocument(docData.path)) {
        doc->add(newLucene<Field>(LuceneFieldNames::FileName::kAncestorPaths, ancestor.toStdWString(),
                                  Field::STORE_YES, Field::INDEX_NOT_ANALYZED));
    }

    return doc;
}

void createFileNameIndex(const QString &indexDir, const QList<TestDocument> &documents)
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

SearchOptions createBaseOptions(const QString &searchPath)
{
    SearchOptions options;
    options.setSearchMethod(SearchMethod::Indexed);
    options.setSearchPath(searchPath);
    options.setSyncSearchTimeout(5);
    return options;
}

SearchOptions createRealtimeOptions(const QString &searchPath)
{
    SearchOptions options = createBaseOptions(searchPath);
    options.setSearchMethod(SearchMethod::Realtime);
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

SearchQuery createWildcardQuery(const QString &pattern)
{
    SearchQuery query(pattern, SearchQuery::Type::Wildcard);
    return query;
}

}   // namespace

class tst_FileNameSearchEngine : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void search_simpleKeyword_matchesIndexedFilename();
    void search_booleanAnd_requiresAllTerms();
    void search_booleanOr_matchesAnyTerm();
    void search_booleanOr_matchesAnyOfThreeTerms();
    void search_wildcard_matchesByPattern();
    void search_fileTypeFilterOnly_returnsAllMatchingTypes();
    void search_extensionFilterOnly_returnsAllMatchingSuffixes();
    void search_extensionFilter_withDirType_keepsMatchingDirectory();
    void search_entryKindFilter_restrictsFilesAndDirectories();
    void search_sizeFilterOnly_returnsMatchingFiles();
    void search_keywordAndTypeFilter_requiresBoth();
    void search_keywordAndExtensionFilter_requiresBoth();
    void search_hiddenFiles_excludedByDefault_andIncludedWhenEnabled();
    void search_excludedPath_filtersSubtreeAtQueryLayer();
    void search_sizeAndTimeFilters_applyOnIndexedFields();
    void search_multipleTimeFilters_requireBoth();
    void search_indexed_accessTimeFilter_postFiltersCandidates();
    void search_indexed_bothIncludesAccessTime_butBirthOrModifyDoesNot();
    void search_indexed_accessTimeFilter_appliesMaxResultsAfterFiltering();
    void search_indexed_currentFolder_filtersNestedEntries();
    void search_indexed_currentFolder_multiSearchPaths();
    void search_indexed_currentFolder_appliesMaxResultsAfterFiltering();
    void search_pinyinAndAcronym_queriesMatchIndexedFields();
    void search_detailedResults_populatesExtendedAttributes();
    void search_emptyKeywordWithoutFilters_returnsValidationError();
    void search_invalidFileType_returnsValidationError();
    void realtime_simpleKeyword_matchesFilesystemEntries();
    void realtime_booleanAndOr_andWildcard_queriesWork();
    void realtime_extensionFilters_areApplied();
    void realtime_extensionFilter_withDirType_returnsMatchingDirectory();
    void realtime_entryKindFilter_restrictsFilesAndDirectories();
    void realtime_extensionFilters_caseInsensitive();
    void realtime_fileTypeFilters_areApplied();
    void realtime_fileTypeDir_returnsDirectories();
    void realtime_fileTypeOther_matchesOnlyUnknownCategories();
    void realtime_fileTypeOther_combinedWithConcreteType();
    void realtime_multiSearchPaths_areAllTraversed();
    void realtime_currentFolder_filtersNestedEntries();
    void realtime_currentFolder_multiSearchPaths();
    void realtime_timeFilterBirthOrModify_matchesBirthOrModifyTime();
    void realtime_accessTimeFilter_andBothIncludeAccessTime();
    void realtime_multipleTimeFilters_requireBoth();
    void realtime_hiddenAndExcludedPath_filtersWork();
    void realtime_sizeAndTimeFilters_applyWithoutIndex();
    void realtime_detailedResults_populateAttributes();
    void realtime_pinyinOption_doesNotProducePinyinMatches();
    void realtime_symlinkDirName_matchesInResults();
    void realtime_symlinkDir_notRecursedInto();
    void realtime_circularSymlinkDir_deduplicated();
    void parity_indexedAndRealtime_returnSameResults();
};

void tst_FileNameSearchEngine::search_simpleKeyword_matchesIndexedFilename()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/alpha-report.txt", "alpha-report.txt", "doc", "txt" },
                                      { rootDir + "/meeting-notes.txt", "meeting-notes.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createBaseOptions(rootDir));

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("report"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/alpha-report.txt" });
}

void tst_FileNameSearchEngine::search_booleanAnd_requiresAllTerms()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/alpha-budget.txt", "alpha-budget.txt", "doc", "txt" },
                                      { rootDir + "/alpha-only.txt", "alpha-only.txt", "doc", "txt" },
                                      { rootDir + "/budget-only.txt", "budget-only.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createBaseOptions(rootDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget" }, SearchQuery::BooleanOperator::AND));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/alpha-budget.txt" });
}

void tst_FileNameSearchEngine::search_booleanOr_matchesAnyTerm()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/alpha.txt", "alpha.txt", "doc", "txt" },
                                      { rootDir + "/budget.xlsx", "budget.xlsx", "doc", "xlsx" },
                                      { rootDir + "/travel.jpg", "travel.jpg", "pic", "jpg" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createBaseOptions(rootDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget" }, SearchQuery::BooleanOperator::OR));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/alpha.txt"));
    QVERIFY(paths.contains(rootDir + "/budget.xlsx"));
}

void tst_FileNameSearchEngine::search_booleanOr_matchesAnyOfThreeTerms()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/alpha.txt", "alpha.txt", "doc", "txt" },
                                      { rootDir + "/budget.xlsx", "budget.xlsx", "doc", "xlsx" },
                                      { rootDir + "/travel.jpg", "travel.jpg", "pic", "jpg" },
                                      { rootDir + "/summary.pdf", "summary.pdf", "doc", "pdf" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createBaseOptions(rootDir));

    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget", "travel" }, SearchQuery::BooleanOperator::OR));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 3);
    QVERIFY(paths.contains(rootDir + "/alpha.txt"));
    QVERIFY(paths.contains(rootDir + "/budget.xlsx"));
    QVERIFY(paths.contains(rootDir + "/travel.jpg"));
    QVERIFY(!paths.contains(rootDir + "/summary.pdf"));
}

void tst_FileNameSearchEngine::search_wildcard_matchesByPattern()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/Budget-2026.txt", "Budget-2026.txt", "doc", "txt" },
                                      { rootDir + "/Budget-2025.txt", "Budget-2025.txt", "doc", "txt" },
                                      { rootDir + "/Notes-2026.txt", "Notes-2026.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    options.setCaseSensitive(false);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(createWildcardQuery("budget-202?.txt"));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/Budget-2026.txt"));
    QVERIFY(paths.contains(rootDir + "/Budget-2025.txt"));
}

void tst_FileNameSearchEngine::search_fileTypeFilterOnly_returnsAllMatchingTypes()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/report.txt", "report.txt", "doc", "txt" },
                                      { rootDir + "/slides.pptx", "slides.pptx", "doc", "pptx" },
                                      { rootDir + "/holiday.jpg", "holiday.jpg", "pic", "jpg" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileTypes({ "doc" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/report.txt"));
    QVERIFY(paths.contains(rootDir + "/slides.pptx"));
}

void tst_FileNameSearchEngine::search_extensionFilterOnly_returnsAllMatchingSuffixes()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/one.txt", "one.txt", "doc", "txt" },
                                      { rootDir + "/two.TXT", "two.TXT", "doc", "txt" },
                                      { rootDir + "/three.md", "three.md", "doc", "md" },
                                      // 目录名后缀恰好也是 txt，必须被扩展名过滤排除
                                      { rootDir + "/folder.txt", "folder.txt", "dir", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileExtensions({ "txt" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/one.txt"));
    QVERIFY(paths.contains(rootDir + "/two.TXT"));
    QVERIFY(!paths.contains(rootDir + "/folder.txt"));
}

void tst_FileNameSearchEngine::search_extensionFilter_withDirType_keepsMatchingDirectory()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/folder.pdf", "folder.pdf", "dir", "pdf" },
                                      { rootDir + "/real.pdf", "real.pdf", "doc", "pdf" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileExtensions({ "pdf" });
    api.setFileTypes({ "dir" });   // 显式请求目录时，扩展名过滤仍可匹配目录

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/folder.pdf" });
}

void tst_FileNameSearchEngine::search_entryKindFilter_restrictsFilesAndDirectories()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/shared-file.txt", "shared-file.txt", "doc", "txt" },
                                      { rootDir + "/shared-folder", "shared-folder", "dir", "" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    SearchOptions fileOptions = createBaseOptions(rootDir);
    FileNameOptionsAPI fileApi(fileOptions);
    fileApi.setEntryKind(SearchEntryKind::FilesOnly);
    engine->setSearchOptions(fileOptions);

    SearchResultExpected fileExpected = engine->searchSync(SearchQuery::createSimpleQuery("shared"));
    QVERIFY(fileExpected.hasValue());
    QCOMPARE(resultPaths(fileExpected), QStringList { rootDir + "/shared-file.txt" });

    SearchOptions dirOptions = createBaseOptions(rootDir);
    FileNameOptionsAPI dirApi(dirOptions);
    dirApi.setEntryKind(SearchEntryKind::DirectoriesOnly);
    engine->setSearchOptions(dirOptions);

    SearchResultExpected dirExpected = engine->searchSync(SearchQuery::createSimpleQuery("shared"));
    QVERIFY(dirExpected.hasValue());
    QCOMPARE(resultPaths(dirExpected), QStringList { rootDir + "/shared-folder" });
}

void tst_FileNameSearchEngine::search_sizeFilterOnly_returnsMatchingFiles()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/large.txt", "large.txt", "doc", "txt", "", "", "N", 1710000000, 1700000000, 4096, "4 KB" },
                                      { rootDir + "/small.txt", "small.txt", "doc", "txt", "", "", "N", 1710000000, 1700000000, 128, "128 B" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    SizeRangeFilter sizeFilter;
    sizeFilter.setMin(1024);
    options.setSizeRangeFilter(sizeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/large.txt" });
}

void tst_FileNameSearchEngine::search_keywordAndTypeFilter_requiresBoth()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/budget.txt", "budget.txt", "doc", "txt" },
                                      { rootDir + "/budget.jpg", "budget.jpg", "pic", "jpg" },
                                      { rootDir + "/notes.txt", "notes.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileTypes({ "doc" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("budget"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/budget.txt" });
}

void tst_FileNameSearchEngine::search_keywordAndExtensionFilter_requiresBoth()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/budget.txt", "budget.txt", "doc", "txt" },
                                      { rootDir + "/budget.md", "budget.md", "doc", "md" },
                                      { rootDir + "/summary.txt", "summary.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileExtensions({ "txt" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("budget"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/budget.txt" });
}

void tst_FileNameSearchEngine::search_hiddenFiles_excludedByDefault_andIncludedWhenEnabled()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/visible-plan.txt", "visible-plan.txt", "doc", "txt", "", "", "N" },
                                      { rootDir + "/.hidden-plan.txt", ".hidden-plan.txt", "doc", "txt", "", "", "Y" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    SearchOptions defaultOptions = createBaseOptions(rootDir);
    engine->setSearchOptions(defaultOptions);
    const SearchResultExpected defaultExpected = engine->searchSync(SearchQuery::createSimpleQuery("plan"));
    QVERIFY(defaultExpected.hasValue());
    QCOMPARE(resultPaths(defaultExpected), QStringList { rootDir + "/visible-plan.txt" });

    SearchOptions includeHiddenOptions = createBaseOptions(rootDir);
    includeHiddenOptions.setIncludeHidden(true);
    engine->setSearchOptions(includeHiddenOptions);
    const SearchResultExpected includeHiddenExpected = engine->searchSync(SearchQuery::createSimpleQuery("plan"));
    QVERIFY(includeHiddenExpected.hasValue());
    QCOMPARE(resultPaths(includeHiddenExpected).size(), 2);
}

void tst_FileNameSearchEngine::search_excludedPath_filtersSubtreeAtQueryLayer()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString includedDir = rootDir + "/included";
    const QString excludedDir = rootDir + "/excluded";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(includedDir));
    QVERIFY(QDir().mkpath(excludedDir));

    createFileNameIndex(indexDir, {
                                      { includedDir + "/budget.txt", "budget.txt", "doc", "txt" },
                                      { excludedDir + "/budget.txt", "budget.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    options.setSearchExcludedPaths({ excludedDir });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("budget"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { includedDir + "/budget.txt" });
}

void tst_FileNameSearchEngine::search_sizeAndTimeFilters_applyOnIndexedFields()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/recent-large.txt", "recent-large.txt", "doc", "txt", "", "", "N", 1712000000, 1700000000, 4096, "4 KB" },
                                      { rootDir + "/recent-small.txt", "recent-small.txt", "doc", "txt", "", "", "N", 1712000000, 1700000000, 128, "128 B" },
                                      { rootDir + "/old-large.txt", "old-large.txt", "doc", "txt", "", "", "N", 1701000000, 1690000000, 4096, "4 KB" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    SizeRangeFilter sizeFilter;
    sizeFilter.setMin(1024);
    options.setSizeRangeFilter(sizeFilter);

    TimeRangeFilter timeFilter;
    timeFilter.setTimeField(TimeField::ModifyTime)
            .setRange(QDateTime::fromSecsSinceEpoch(1711500000),
                      QDateTime::fromSecsSinceEpoch(1712500000));
    options.setTimeRangeFilter(timeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("recent"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/recent-large.txt" });
}

void tst_FileNameSearchEngine::search_multipleTimeFilters_requireBoth()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    // 字段顺序：path, filename, fileType, fileExt, pinyin, acronym, hidden,
    // modifyTime, birthTime, fileSize, fileSizeStr
    createFileNameIndex(indexDir, {
                                      { rootDir + "/both.txt", "both.txt", "doc", "txt", "", "", "N", 1722000000, 1712000000, 1024, "1 KB" },
                                      { rootDir + "/birth-only.txt", "birth-only.txt", "doc", "txt", "", "", "N", 1700000000, 1712000000, 1024, "1 KB" },
                                      { rootDir + "/modify-only.txt", "modify-only.txt", "doc", "txt", "", "", "N", 1722000000, 1700000000, 1024, "1 KB" },
                                      { rootDir + "/neither.txt", "neither.txt", "doc", "txt", "", "", "N", 1650000000, 1600000000, 1024, "1 KB" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    TimeRangeFilter birthFilter;
    birthFilter.setTimeField(TimeField::BirthTime)
            .setRange(QDateTime::fromSecsSinceEpoch(1711500000),
                      QDateTime::fromSecsSinceEpoch(1712500000));
    TimeRangeFilter modifyFilter;
    modifyFilter.setTimeField(TimeField::ModifyTime)
            .setRange(QDateTime::fromSecsSinceEpoch(1721500000),
                      QDateTime::fromSecsSinceEpoch(1722500000));
    options.setTimeRangeFilters({ birthFilter, modifyFilter });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(".txt"));
    QVERIFY(expected.hasValue());

    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/both.txt" });
}

void tst_FileNameSearchEngine::search_indexed_accessTimeFilter_postFiltersCandidates()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    const QString recentAccess = rootDir + "/recent-access.txt";
    const QString oldAccess = rootDir + "/old-access.txt";
    QVERIFY(createFileWithSize(recentAccess, 16));
    QVERIFY(createFileWithSize(oldAccess, 16));

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime oldTime = now.addDays(-10);
    const QDateTime recentTime = now.addSecs(-600);
    // 修改时间与访问时间刻意错开，证明按访问时间过滤而不是按修改时间过滤
    QVERIFY(setFileTimes(recentAccess, oldTime, recentTime));
    QVERIFY(setFileTimes(oldAccess, recentTime, oldTime));

    createFileNameIndex(indexDir, {
                                      { recentAccess, "recent-access.txt", "doc", "txt", "", "", "N", 1650000000, 1600000000, 16, "16 B" },
                                      { oldAccess, "old-access.txt", "doc", "txt", "", "", "N", 1650000000, 1600000000, 16, "16 B" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    TimeRangeFilter timeFilter;
    timeFilter.setTimeField(TimeField::AccessTime)
            .setRange(now.addSecs(-3600), now.addSecs(3600));
    options.setTimeRangeFilter(timeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    // 仅访问时间条件、无关键词：应走 MatchAllDocsQuery 候选集 + 实时 stat 二次筛选
    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(""));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { recentAccess });
}

void tst_FileNameSearchEngine::search_indexed_bothIncludesAccessTime_butBirthOrModifyDoesNot()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    const QString birthOnly = rootDir + "/birth-only.txt";
    const QString accessOnly = rootDir + "/access-only.txt";
    const QString neither = rootDir + "/neither.txt";
    QVERIFY(createFileWithSize(birthOnly, 16));
    QVERIFY(createFileWithSize(accessOnly, 16));
    QVERIFY(createFileWithSize(neither, 16));

    const QDateTime now = QDateTime::currentDateTime();
    const qint64 nowSecs = now.toSecsSinceEpoch();
    const qint64 recentSecs = nowSecs - 600;
    const qint64 oldSecs = nowSecs - 10 * 86400;
    const QDateTime recentTime = QDateTime::fromSecsSinceEpoch(recentSecs);
    const QDateTime oldTime = QDateTime::fromSecsSinceEpoch(oldSecs);

    // 实际 stat 访问时间：只有 accessOnly 近期访问过
    QVERIFY(setFileTimes(birthOnly, oldTime, oldTime));
    QVERIFY(setFileTimes(accessOnly, oldTime, recentTime));
    QVERIFY(setFileTimes(neither, oldTime, oldTime));

    // 索引内创建/修改时间：birthOnly 的 birth 近期，accessOnly/neither 均过期
    createFileNameIndex(indexDir, {
                                      { birthOnly, "birth-only.txt", "doc", "txt", "", "", "N",
                                        oldSecs, recentSecs, 16, "16 B" },
                                      { accessOnly, "access-only.txt", "doc", "txt", "", "", "N",
                                        oldSecs, oldSecs, 16, "16 B" },
                                      { neither, "neither.txt", "doc", "txt", "", "", "N",
                                        oldSecs, oldSecs, 16, "16 B" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    auto runWithField = [&rootDir, &now](TimeField field) -> QStringList {
        SearchOptions options = createBaseOptions(rootDir);
        TimeRangeFilter timeFilter;
        timeFilter.setTimeField(field)
                .setRange(now.addSecs(-3600), now.addSecs(3600));
        options.setTimeRangeFilter(timeFilter);

        std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
        engine->setSearchOptions(options);

        const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(""));
        if (!expected.hasValue()) {
            return {};
        }
        QStringList paths = resultPaths(expected);
        std::sort(paths.begin(), paths.end());
        return paths;
    };

    const QStringList bothPaths = runWithField(TimeField::Both);
    QCOMPARE(bothPaths.size(), 2);
    QVERIFY(bothPaths.contains(accessOnly));
    QVERIFY(bothPaths.contains(birthOnly));
    QVERIFY(!bothPaths.contains(neither));

    const QStringList birthOrModifyPaths = runWithField(TimeField::BirthOrModify);
    QCOMPARE(birthOrModifyPaths, QStringList { birthOnly });

    const QStringList accessPaths = runWithField(TimeField::AccessTime);
    QCOMPARE(accessPaths, QStringList { accessOnly });
}

void tst_FileNameSearchEngine::search_indexed_accessTimeFilter_appliesMaxResultsAfterFiltering()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    const QString oldOne = rootDir + "/old-one.txt";
    const QString oldTwo = rootDir + "/old-two.txt";
    const QString recentOne = rootDir + "/recent-one.txt";
    QVERIFY(createFileWithSize(oldOne, 16));
    QVERIFY(createFileWithSize(oldTwo, 16));
    QVERIFY(createFileWithSize(recentOne, 16));

    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime oldTime = now.addDays(-10);
    const QDateTime recentTime = now.addSecs(-600);
    QVERIFY(setFileTimes(oldOne, oldTime, oldTime));
    QVERIFY(setFileTimes(oldTwo, oldTime, oldTime));
    QVERIFY(setFileTimes(recentOne, oldTime, recentTime));

    // 把不命中访问时间的文档放在前面，验证先过滤再按 maxResults 截断
    createFileNameIndex(indexDir, {
                                      { oldOne, "old-one.txt", "doc", "txt", "", "", "N", 1650000000, 1600000000, 16, "16 B" },
                                      { oldTwo, "old-two.txt", "doc", "txt", "", "", "N", 1650000000, 1600000000, 16, "16 B" },
                                      { recentOne, "recent-one.txt", "doc", "txt", "", "", "N", 1650000000, 1600000000, 16, "16 B" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    options.setMaxResults(1);
    TimeRangeFilter timeFilter;
    timeFilter.setTimeField(TimeField::AccessTime)
            .setRange(now.addSecs(-3600), now.addSecs(3600));
    options.setTimeRangeFilter(timeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(""));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { recentOne });
}

void tst_FileNameSearchEngine::search_pinyinAndAcronym_queriesMatchIndexedFields()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/项目计划.docx", "项目计划.docx", "doc", "docx", "xiangmujihua", "xmjh" },
                                      { rootDir + "/项目总结.docx", "项目总结.docx", "doc", "docx", "xiangmuzongjie", "xmzj" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    SearchOptions pinyinOptions = createBaseOptions(rootDir);
    FileNameOptionsAPI pinyinApi(pinyinOptions);
    pinyinApi.setPinyinEnabled(true);
    engine->setSearchOptions(pinyinOptions);

    const SearchResultExpected pinyinExpected = engine->searchSync(SearchQuery::createSimpleQuery("xiangmujihua"));
    QVERIFY(pinyinExpected.hasValue());
    QCOMPARE(resultPaths(pinyinExpected), QStringList { rootDir + "/项目计划.docx" });

    SearchOptions acronymOptions = createBaseOptions(rootDir);
    FileNameOptionsAPI acronymApi(acronymOptions);
    acronymApi.setPinyinAcronymEnabled(true);
    engine->setSearchOptions(acronymOptions);

    const SearchResultExpected acronymExpected = engine->searchSync(SearchQuery::createSimpleQuery("xmjh"));
    QVERIFY(acronymExpected.hasValue());
    QCOMPARE(resultPaths(acronymExpected), QStringList { rootDir + "/项目计划.docx" });
}

void tst_FileNameSearchEngine::search_detailedResults_populatesExtendedAttributes()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    const qint64 modifyTime = 1712345678;
    const qint64 birthTime = 1701234567;
    createFileNameIndex(indexDir, {
                                      { rootDir + "/archive.zip", "archive.zip", "archive", "zip", "", "", "N", modifyTime, birthTime, 2048, "2 KB" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    options.setDetailedResultsEnabled(true);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("archive"));
    QVERIFY(expected.hasValue());
    QCOMPARE(expected.value().size(), 1);

    SearchResult result = expected.value().first();
    FileNameResultAPI api(result);
    QCOMPARE(result.path(), rootDir + "/archive.zip");
    QCOMPARE(api.filename(), QString("archive.zip"));
    QCOMPARE(api.fileExtension(), QString("zip"));
    QCOMPARE(api.fileType(), QString("archive"));
    QCOMPARE(api.fileSizeBytes(), qint64(2048));
    QCOMPARE(api.size(), QString("2 KB"));
    QCOMPARE(api.modifyTimestamp(), modifyTime);
    QCOMPARE(api.birthTimestamp(), birthTime);
    QCOMPARE(api.isDirectory(), false);
    QCOMPARE(api.isHidden(), false);
}

void tst_FileNameSearchEngine::search_emptyKeywordWithoutFilters_returnsValidationError()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createBaseOptions(rootDir));

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(!expected.hasValue());
    QCOMPARE(expected.error().code().value(), static_cast<int>(FileNameSearchErrorCode::KeywordIsEmpty));
}

void tst_FileNameSearchEngine::search_invalidFileType_returnsValidationError()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    SearchOptions options = createBaseOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileTypes({ "invalid-type" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("report"));
    QVERIFY(!expected.hasValue());
    QCOMPARE(expected.error().code().value(), static_cast<int>(FileNameSearchErrorCode::InvalidFileTypes));
}

void tst_FileNameSearchEngine::realtime_simpleKeyword_matchesFilesystemEntries()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(createFileWithSize(rootDir + "/alpha-report.txt", 32));
    QVERIFY(createFileWithSize(rootDir + "/meeting-notes.txt", 32));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createRealtimeOptions(rootDir));

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("report"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/alpha-report.txt" });
}

void tst_FileNameSearchEngine::realtime_booleanAndOr_andWildcard_queriesWork()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(createFileWithSize(rootDir + "/alpha-budget.txt", 16));
    QVERIFY(createFileWithSize(rootDir + "/alpha-only.txt", 16));
    QVERIFY(createFileWithSize(rootDir + "/budget-only.txt", 16));
    QVERIFY(createFileWithSize(rootDir + "/Budget-2026.txt", 16));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    SearchOptions boolOptions = createRealtimeOptions(rootDir);
    engine->setSearchOptions(boolOptions);

    const SearchResultExpected andExpected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget" }, SearchQuery::BooleanOperator::AND));
    QVERIFY(andExpected.hasValue());
    QCOMPARE(resultPaths(andExpected), QStringList { rootDir + "/alpha-budget.txt" });

    const SearchResultExpected orExpected = engine->searchSync(
            SearchQuery::createBooleanQuery({ "alpha", "budget" }, SearchQuery::BooleanOperator::OR));
    QVERIFY(orExpected.hasValue());
    QCOMPARE(orExpected.value().size(), 4);

    SearchOptions wildcardOptions = createRealtimeOptions(rootDir);
    wildcardOptions.setCaseSensitive(false);
    engine->setSearchOptions(wildcardOptions);

    const SearchResultExpected wildcardExpected = engine->searchSync(createWildcardQuery("budget-202?.txt"));
    QVERIFY(wildcardExpected.hasValue());
    QCOMPARE(resultPaths(wildcardExpected), QStringList { rootDir + "/Budget-2026.txt" });
}

void tst_FileNameSearchEngine::realtime_extensionFilters_areApplied()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(createFileWithSize(rootDir + "/report.txt", 10));
    QVERIFY(createFileWithSize(rootDir + "/slides.pptx", 10));
    QVERIFY(createFileWithSize(rootDir + "/holiday.jpg", 10));
    // 目录后缀同样为 txt，不应被仅扩展名的过滤命中
    QVERIFY(QDir().mkpath(rootDir + "/folder.txt"));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    SearchOptions extOptions = createRealtimeOptions(rootDir);
    FileNameOptionsAPI extApi(extOptions);
    extApi.setFileExtensions({ "txt", "pptx" });
    engine->setSearchOptions(extOptions);

    const SearchResultExpected extExpected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(extExpected.hasValue());
    const QStringList extPaths = resultPaths(extExpected);
    QCOMPARE(extPaths.size(), 2);
    QVERIFY(!extPaths.contains(rootDir + "/folder.txt"));
}

void tst_FileNameSearchEngine::realtime_extensionFilter_withDirType_returnsMatchingDirectory()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString folder = rootDir + "/folder.pdf";
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(createFileWithSize(rootDir + "/real.pdf", 10));

    SearchOptions options = createRealtimeOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileExtensions({ "pdf" });
    api.setFileTypes({ "dir" });   // 显式请求目录

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { folder });
}

void tst_FileNameSearchEngine::realtime_entryKindFilter_restrictsFilesAndDirectories()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString file = rootDir + "/shared-file.txt";
    const QString folder = rootDir + "/shared-folder";
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(createFileWithSize(file, 10));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    SearchOptions fileOptions = createRealtimeOptions(rootDir);
    FileNameOptionsAPI fileApi(fileOptions);
    fileApi.setEntryKind(SearchEntryKind::FilesOnly);
    engine->setSearchOptions(fileOptions);

    SearchResultExpected fileExpected = engine->searchSync(SearchQuery::createSimpleQuery("shared"));
    QVERIFY(fileExpected.hasValue());
    QCOMPARE(resultPaths(fileExpected), QStringList { file });

    SearchOptions dirOptions = createRealtimeOptions(rootDir);
    FileNameOptionsAPI dirApi(dirOptions);
    dirApi.setEntryKind(SearchEntryKind::DirectoriesOnly);
    engine->setSearchOptions(dirOptions);

    SearchResultExpected dirExpected = engine->searchSync(SearchQuery::createSimpleQuery("shared"));
    QVERIFY(dirExpected.hasValue());
    QCOMPARE(resultPaths(dirExpected), QStringList { folder });
}

void tst_FileNameSearchEngine::realtime_hiddenAndExcludedPath_filtersWork()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString includedDir = rootDir + "/included";
    const QString excludedDir = rootDir + "/excluded";
    const QString siblingDir = rootDir + "/excluded-sibling";
    QVERIFY(QDir().mkpath(includedDir));
    QVERIFY(QDir().mkpath(excludedDir));
    QVERIFY(QDir().mkpath(siblingDir));
    QVERIFY(createFileWithSize(includedDir + "/visible-plan.txt", 8));
    QVERIFY(createFileWithSize(rootDir + "/.hidden-plan.txt", 8));
    QVERIFY(createFileWithSize(excludedDir + "/visible-plan.txt", 8));
    QVERIFY(createFileWithSize(siblingDir + "/visible-plan.txt", 8));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    SearchOptions defaultOptions = createRealtimeOptions(rootDir);
    defaultOptions.setSearchExcludedPaths({ excludedDir });
    engine->setSearchOptions(defaultOptions);

    const SearchResultExpected defaultExpected = engine->searchSync(SearchQuery::createSimpleQuery("plan"));
    QVERIFY(defaultExpected.hasValue());
    const QStringList defaultPaths = resultPaths(defaultExpected);
    QCOMPARE(defaultPaths.size(), 2);
    QVERIFY(defaultPaths.contains(includedDir + "/visible-plan.txt"));
    QVERIFY(defaultPaths.contains(siblingDir + "/visible-plan.txt"));

    SearchOptions includeHiddenOptions = createRealtimeOptions(rootDir);
    includeHiddenOptions.setIncludeHidden(true);
    includeHiddenOptions.setSearchExcludedPaths({ excludedDir });
    engine->setSearchOptions(includeHiddenOptions);

    const SearchResultExpected includeHiddenExpected = engine->searchSync(SearchQuery::createSimpleQuery("plan"));
    QVERIFY(includeHiddenExpected.hasValue());
    const QStringList paths = resultPaths(includeHiddenExpected);
    QCOMPARE(paths.size(), 3);
    QVERIFY(paths.contains(includedDir + "/visible-plan.txt"));
    QVERIFY(paths.contains(siblingDir + "/visible-plan.txt"));
    QVERIFY(paths.contains(rootDir + "/.hidden-plan.txt"));
}

void tst_FileNameSearchEngine::realtime_sizeAndTimeFilters_applyWithoutIndex()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    const QString recentLarge = rootDir + "/recent-large.txt";
    const QString recentSmall = rootDir + "/recent-small.txt";
    const QString oldLarge = rootDir + "/old-large.txt";
    QVERIFY(createFileWithSize(recentLarge, 4096));
    QVERIFY(createFileWithSize(recentSmall, 128));
    QVERIFY(createFileWithSize(oldLarge, 4096));

    const QDateTime recentTime = QDateTime::fromSecsSinceEpoch(1712000000);
    const QDateTime oldTime = QDateTime::fromSecsSinceEpoch(1701000000);
    QFile recentLargeFile(recentLarge);
    QFile recentSmallFile(recentSmall);
    QFile oldLargeFile(oldLarge);
    QVERIFY(recentLargeFile.open(QIODevice::ReadWrite));
    QVERIFY(recentSmallFile.open(QIODevice::ReadWrite));
    QVERIFY(oldLargeFile.open(QIODevice::ReadWrite));
    QVERIFY(recentLargeFile.setFileTime(recentTime, QFileDevice::FileModificationTime));
    QVERIFY(recentSmallFile.setFileTime(recentTime, QFileDevice::FileModificationTime));
    QVERIFY(oldLargeFile.setFileTime(oldTime, QFileDevice::FileModificationTime));
    recentLargeFile.close();
    recentSmallFile.close();
    oldLargeFile.close();

    SearchOptions options = createRealtimeOptions(rootDir);
    SizeRangeFilter sizeFilter;
    sizeFilter.setMin(1024);
    options.setSizeRangeFilter(sizeFilter);

    TimeRangeFilter timeFilter;
    timeFilter.setTimeField(TimeField::ModifyTime)
            .setRange(QDateTime::fromSecsSinceEpoch(1711500000),
                      QDateTime::fromSecsSinceEpoch(1712500000));
    options.setTimeRangeFilter(timeFilter);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("recent"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { recentLarge });
}

void tst_FileNameSearchEngine::realtime_detailedResults_populateAttributes()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    const QString archivePath = rootDir + "/archive.zip";
    QVERIFY(createFileWithSize(archivePath, 2048));

    SearchOptions options = createRealtimeOptions(rootDir);
    options.setDetailedResultsEnabled(true);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("archive"));
    QVERIFY(expected.hasValue());
    QCOMPARE(expected.value().size(), 1);

    SearchResult result = expected.value().first();
    FileNameResultAPI api(result);
    QCOMPARE(result.path(), archivePath);
    QCOMPARE(api.filename(), QString("archive.zip"));
    QCOMPARE(api.fileExtension(), QString("zip"));
    QCOMPARE(api.fileType(), QString("zip"));
    QCOMPARE(api.fileSizeBytes(), qint64(2048));
    QCOMPARE(api.isDirectory(), false);
    QCOMPARE(api.isHidden(), false);
    QVERIFY(api.modifyTimestamp() > 0);
}

void tst_FileNameSearchEngine::realtime_pinyinOption_doesNotProducePinyinMatches()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(createFileWithSize(rootDir + "/项目计划.docx", 32));

    SearchOptions options = createRealtimeOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setPinyinEnabled(true);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("xiangmujihua"));
    QVERIFY(expected.hasValue());
    QCOMPARE(expected.value().size(), 0);
}

void tst_FileNameSearchEngine::realtime_symlinkDirName_matchesInResults()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    // 创建一个真实目录和一个指向它的符号链接目录
    const QString realDir = rootDir + "/real-target";
    QVERIFY(QDir().mkpath(realDir));
    QVERIFY(createFileWithSize(realDir + "/inside.txt", 16));

    // 创建指向真实目录的符号链接
    const QString symlinkDir = rootDir + "/target 快捷方式";
    QVERIFY(QFile::link(realDir, symlinkDir));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createRealtimeOptions(rootDir));

    // 搜索关键词应匹配符号链接目录名称
    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("快捷方式"));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 1);
    QCOMPARE(paths.first(), symlinkDir);
}

void tst_FileNameSearchEngine::realtime_symlinkDir_notRecursedInto()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    // 真实目录放在搜索根目录之外，确保只有通过 symlink 才能到达
    const QString realDir = tempDir.path() + "/outside-target";
    QVERIFY(QDir().mkpath(realDir));

    // 创建指向真实目录的符号链接（链接位于搜索根目录内）
    const QString symlinkDir = rootDir + "/symlink";
    QVERIFY(QFile::link(realDir, symlinkDir));

    // 在真实目录内创建一个文件，该文件名不会出现在搜索路径其他位置
    QVERIFY(createFileWithSize(realDir + "/unique-inside-file.txt", 16));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createRealtimeOptions(rootDir));

    // 搜索真实目录内部的文件，应该找不到（因为不会递归进入 symlink）
    const SearchResultExpected expected = engine->searchSync(
            SearchQuery::createSimpleQuery("unique-inside-file"));
    QVERIFY(expected.hasValue());
    QCOMPARE(expected.value().size(), 0);
}

void tst_FileNameSearchEngine::realtime_circularSymlinkDir_deduplicated()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    // 创建一个指向自身祖先目录的循环符号链接
    const QString symlinkDir = rootDir + "/loop-link";
    QVERIFY(QFile::link(rootDir, symlinkDir));

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(createRealtimeOptions(rootDir));

    // 搜索应该正常完成，不会因循环链接而死循环
    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("loop-link"));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 1);
    QCOMPARE(paths.first(), symlinkDir);
}

void tst_FileNameSearchEngine::realtime_extensionFilters_caseInsensitive()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(createFileWithSize(rootDir + "/report.txt", 10));
    QVERIFY(createFileWithSize(rootDir + "/notes.TXT", 10));
    QVERIFY(createFileWithSize(rootDir + "/holiday.jpg", 10));

    SearchOptions options = createRealtimeOptions(rootDir);
    FileNameOptionsAPI api(options);
    // 大写扩展名应与 indexed 侧 toLower() 语义对齐，同样能命中小写后缀文件
    api.setFileExtensions({ "TXT" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/report.txt"));
    QVERIFY(paths.contains(rootDir + "/notes.TXT"));
}

void tst_FileNameSearchEngine::realtime_fileTypeFilters_areApplied()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(createFileWithSize(rootDir + "/report.txt", 10));
    QVERIFY(createFileWithSize(rootDir + "/slides.pptx", 10));
    QVERIFY(createFileWithSize(rootDir + "/holiday.jpg", 10));

    stub_ext::StubExt stub;
    // 测试环境无 DConfig，桩掉分类后缀查询；doc→txt/pptx，pic→jpg
    stub.set_lamda(DFMSEARCH::Global::fileTypeExtensions,
                   [](const QString &fileType) -> QSet<QString> {
                       if (fileType == QLatin1String("doc")) {
                           return { "txt", "pptx" };
                       }
                       if (fileType == QLatin1String("pic")) {
                           return { "jpg" };
                       }
                       return {};
                   });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));

    // 空关键字 + fileTypes-only：不能返回全部文件（回归：之前静默忽略 fileTypes）
    SearchOptions typeOnlyOptions = createRealtimeOptions(rootDir);
    FileNameOptionsAPI typeOnlyApi(typeOnlyOptions);
    typeOnlyApi.setFileTypes({ "doc" });
    engine->setSearchOptions(typeOnlyOptions);

    const SearchResultExpected typeOnlyExpected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(typeOnlyExpected.hasValue());
    const QStringList typeOnlyPaths = resultPaths(typeOnlyExpected);
    QCOMPARE(typeOnlyPaths.size(), 2);
    QVERIFY(typeOnlyPaths.contains(rootDir + "/report.txt"));
    QVERIFY(typeOnlyPaths.contains(rootDir + "/slides.pptx"));

    // 关键词 + fileTypes 组合
    SearchOptions combinedOptions = createRealtimeOptions(rootDir);
    FileNameOptionsAPI combinedApi(combinedOptions);
    combinedApi.setFileTypes({ "pic" });
    engine->setSearchOptions(combinedOptions);

    const SearchResultExpected combinedExpected = engine->searchSync(SearchQuery::createSimpleQuery("holiday"));
    QVERIFY(combinedExpected.hasValue());
    QCOMPARE(resultPaths(combinedExpected), QStringList { rootDir + "/holiday.jpg" });

    // 关键词命中但类型不匹配 → 无结果
    const SearchResultExpected mismatchedExpected = engine->searchSync(SearchQuery::createSimpleQuery("report"));
    QVERIFY(mismatchedExpected.hasValue());
    QCOMPARE(mismatchedExpected.value().size(), 0);
}

void tst_FileNameSearchEngine::realtime_fileTypeDir_returnsDirectories()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString subDir = rootDir + "/subfolder";
    QVERIFY(QDir().mkpath(subDir));
    QVERIFY(createFileWithSize(rootDir + "/file.txt", 10));

    SearchOptions options = createRealtimeOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileTypes({ "dir" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { subDir });
}

void tst_FileNameSearchEngine::realtime_fileTypeOther_matchesOnlyUnknownCategories()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(QDir().mkpath(rootDir + "/subdir"));

    // 已知分类后缀（doc→txt、pic→jpg）、未知分类后缀、无后缀
    QVERIFY(createFileWithSize(rootDir + "/doc-file.txt", 10));
    QVERIFY(createFileWithSize(rootDir + "/pic-file.jpg", 10));
    QVERIFY(createFileWithSize(rootDir + "/unknown-file.xyz", 10));
    QVERIFY(createFileWithSize(rootDir + "/no-suffix-Makefile", 10));

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileTypeExtensions,
                   [](const QString &fileType) -> QSet<QString> {
                       if (fileType == QLatin1String("doc")) {
                           return { "txt" };
                       }
                       if (fileType == QLatin1String("pic")) {
                           return { "jpg" };
                       }
                       return {};
                   });

    // other 语义与索引侧一致：非目录且不属于任何已知分类（other 的补集基准是
    // 全部 6 个已知分类的并集，而非仅已请求分类），单独使用正常工作
    SearchOptions options = createRealtimeOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileTypes({ "other" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/unknown-file.xyz"));
    QVERIFY(paths.contains(rootDir + "/no-suffix-Makefile"));
    QVERIFY(!paths.contains(rootDir + "/doc-file.txt"));
    QVERIFY(!paths.contains(rootDir + "/pic-file.jpg"));
    QVERIFY(!paths.contains(rootDir + "/subdir"));
}

void tst_FileNameSearchEngine::realtime_fileTypeOther_combinedWithConcreteType()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));
    QVERIFY(createFileWithSize(rootDir + "/doc-file.txt", 10));
    QVERIFY(createFileWithSize(rootDir + "/pic-file.jpg", 10));
    QVERIFY(createFileWithSize(rootDir + "/unknown-file.xyz", 10));

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileTypeExtensions,
                   [](const QString &fileType) -> QSet<QString> {
                       if (fileType == QLatin1String("doc")) {
                           return { "txt" };
                       }
                       if (fileType == QLatin1String("pic")) {
                           return { "jpg" };
                       }
                       return {};
                   });

    // other+doc 组合：jpg 属于 pic（未请求但属于已知分类），既不是 doc 也不是 other
    SearchOptions options = createRealtimeOptions(rootDir);
    FileNameOptionsAPI api(options);
    api.setFileTypes({ "doc", "other" });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(QString()));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/doc-file.txt"));
    QVERIFY(paths.contains(rootDir + "/unknown-file.xyz"));
    QVERIFY(!paths.contains(rootDir + "/pic-file.jpg"));
}

void tst_FileNameSearchEngine::realtime_multiSearchPaths_areAllTraversed()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString dirOne = tempDir.path() + "/one";
    const QString dirTwo = tempDir.path() + "/two";
    const QString dirThree = tempDir.path() + "/three";
    QVERIFY(QDir().mkpath(dirOne));
    QVERIFY(QDir().mkpath(dirTwo));
    QVERIFY(QDir().mkpath(dirThree));
    QVERIFY(createFileWithSize(dirOne + "/alpha.txt", 10));
    QVERIFY(createFileWithSize(dirTwo + "/beta.txt", 10));
    QVERIFY(createFileWithSize(dirThree + "/gamma.txt", 10));

    SearchOptions options = createRealtimeOptions(dirOne);
    options.setSearchPaths({ dirOne, dirTwo });   // 多路径：全部遍历，而非只搜第一个

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(".txt"));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(dirOne + "/alpha.txt"));
    QVERIFY(paths.contains(dirTwo + "/beta.txt"));
}

void tst_FileNameSearchEngine::realtime_timeFilterBirthOrModify_matchesBirthOrModifyTime()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    // QFile::setFileTime(FileBirthTime) 对已存在文件通常失败（内核限制：birth time
    // 仅创建时可写），birth 恒等于创建时刻。夹具利用这一点：
    // 范围取包含"现在"的区间 [now-1h, now+1h]，则所有文件 birth 都在范围内：
    // - modify-in-range.txt：modify=创建时刻（默认，在范围内）
    // - modify-out-of-range.txt：modify 推到 4h 前（范围外）
    // BirthOrModify 语义（birth OR modify）下两个文件都应命中——birth 分支救回后者；
    // 而 ModifyTime-only 语义下只有前者命中，以此证明 BirthOrModify 的并集行为。
    const QString modifyInRange = rootDir + "/modify-in-range.txt";
    const QString modifyOutOfRange = rootDir + "/modify-out-of-range.txt";
    QVERIFY(createFileWithSize(modifyInRange, 8));
    QVERIFY(createFileWithSize(modifyOutOfRange, 8));

    auto setModifyTime = [](const QString &path, const QDateTime &modify) {
        QFile file(path);
        if (!file.open(QIODevice::ReadWrite)) {
            return false;
        }
        const bool ok = file.setFileTime(modify, QFileDevice::FileModificationTime);
        file.close();
        return ok;
    };

    QVERIFY(setModifyTime(modifyOutOfRange, QDateTime::currentDateTime().addSecs(-4 * 3600)));

    auto runWithTimeField = [&rootDir](TimeField field) -> QStringList {
        SearchOptions options = createRealtimeOptions(rootDir);
        TimeRangeFilter timeFilter;
        timeFilter.setTimeField(field)
                .setRange(QDateTime::currentDateTime().addSecs(-3600),
                          QDateTime::currentDateTime().addSecs(3600));
        options.setTimeRangeFilter(timeFilter);

        std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
        engine->setSearchOptions(options);

        const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(".txt"));
        QStringList paths;
        if (expected.hasValue()) {
            paths = resultPaths(expected);
        }
        std::sort(paths.begin(), paths.end());
        return paths;
    };

    // BirthOrModify：birth（≈now，范围内）使 modify 范围外的文件也命中
    const QStringList bothPaths = runWithTimeField(TimeField::BirthOrModify);
    QCOMPARE(bothPaths.size(), 2);
    QVERIFY(bothPaths.contains(modifyInRange));
    QVERIFY(bothPaths.contains(modifyOutOfRange));

    // 对照：ModifyTime-only 下 modify 范围外的文件不命中
    const QStringList modifyOnlyPaths = runWithTimeField(TimeField::ModifyTime);
    QCOMPARE(modifyOnlyPaths, QStringList { modifyInRange });
}

void tst_FileNameSearchEngine::realtime_accessTimeFilter_andBothIncludeAccessTime()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    const QString targetFile = rootDir + "/future-access.txt";
    QVERIFY(createFileWithSize(targetFile, 8));

    // 选择未来的访问时间作为范围：文件 birth=现在、modify=过去，均不在范围内，
    // 只有 stat 访问时间会命中，以此验证 AccessTime 与 Both 的访问时间分支。
    const QDateTime now = QDateTime::currentDateTime();
    const QDateTime futureAccess = now.addSecs(3600);
    const QDateTime oldModify = now.addDays(-10);
    QVERIFY(setFileTimes(targetFile, oldModify, futureAccess));

    auto runWithField = [&rootDir, &now](TimeField field) -> QStringList {
        SearchOptions options = createRealtimeOptions(rootDir);
        TimeRangeFilter timeFilter;
        timeFilter.setTimeField(field)
                .setRange(now.addSecs(1800), now.addSecs(5400));
        options.setTimeRangeFilter(timeFilter);

        std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
        engine->setSearchOptions(options);

        const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(".txt"));
        return expected.hasValue() ? resultPaths(expected) : QStringList();
    };

    QCOMPARE(runWithField(TimeField::AccessTime), QStringList { targetFile });
    QCOMPARE(runWithField(TimeField::Both), QStringList { targetFile });
    QVERIFY(runWithField(TimeField::ModifyTime).isEmpty());
    QVERIFY(runWithField(TimeField::BirthOrModify).isEmpty());
}

void tst_FileNameSearchEngine::realtime_multipleTimeFilters_requireBoth()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    QVERIFY(QDir().mkpath(rootDir));

    const QString currentFile = rootDir + "/current.txt";
    const QString oldModifyFile = rootDir + "/old-modify.txt";
    QVERIFY(createFileWithSize(currentFile, 16));
    QVERIFY(createFileWithSize(oldModifyFile, 16));

    QFile file(oldModifyFile);
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(QDateTime::currentDateTime().addSecs(-4 * 3600),
                             QFileDevice::FileModificationTime));
    file.close();

    const QDateTime now = QDateTime::currentDateTime();
    TimeRangeFilter birthFilter;
    birthFilter.setTimeField(TimeField::BirthTime)
            .setRange(now.addSecs(-3600), now.addSecs(3600));
    TimeRangeFilter modifyFilter;
    modifyFilter.setTimeField(TimeField::ModifyTime)
            .setRange(now.addSecs(-3600), now.addSecs(3600));

    SearchOptions options = createRealtimeOptions(rootDir);
    options.setTimeRangeFilters({ birthFilter, modifyFilter });

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery(".txt"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { currentFile });
}

void tst_FileNameSearchEngine::search_indexed_currentFolder_filtersNestedEntries()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString subDir = rootDir + "/sub";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(subDir));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/direct-hit.txt", "direct-hit.txt", "doc", "txt" },
                                      { subDir + "/nested-hit.txt", "nested-hit.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("hit"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/direct-hit.txt" });
}

void tst_FileNameSearchEngine::search_indexed_currentFolder_multiSearchPaths()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootOne = tempDir.path() + "/one";
    const QString subOne = rootOne + "/sub";
    const QString rootTwo = tempDir.path() + "/two";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(subOne));
    QVERIFY(QDir().mkpath(rootTwo));

    createFileNameIndex(indexDir, {
                                      { rootOne + "/direct.txt", "direct.txt", "doc", "txt" },
                                      { subOne + "/nested.txt", "nested.txt", "doc", "txt" },
                                      { rootTwo + "/other.txt", "other.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootOne);
    options.setSearchPaths({ rootOne + "/", rootTwo });
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("txt"));
    QVERIFY(expected.hasValue());

    QStringList paths = resultPaths(expected);
    std::sort(paths.begin(), paths.end());
    QStringList expectedPaths { rootOne + "/direct.txt", rootTwo + "/other.txt" };
    std::sort(expectedPaths.begin(), expectedPaths.end());
    QCOMPARE(paths, expectedPaths);
}

void tst_FileNameSearchEngine::search_indexed_currentFolder_appliesMaxResultsAfterFiltering()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString subDir = rootDir + "/sub";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(subDir));

    // 深层命中放在前面且匹配次数更多，确保先截断会优先命中它们
    createFileNameIndex(indexDir, {
                                      { subDir + "/deep-txt-txt-txt.txt", "deep-txt-txt-txt.txt", "doc", "txt" },
                                      { subDir + "/deep-two-txt-txt.txt", "deep-two-txt-txt.txt", "doc", "txt" },
                                      { rootDir + "/direct.txt", "direct.txt", "doc", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    SearchOptions options = createBaseOptions(rootDir);
    options.setMaxResults(1);
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("txt"));
    QVERIFY(expected.hasValue());
    QCOMPARE(resultPaths(expected), QStringList { rootDir + "/direct.txt" });
}

void tst_FileNameSearchEngine::realtime_currentFolder_filtersNestedEntries()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString subDir = rootDir + "/sub";
    const QString reportFolder = rootDir + "/report-folder";
    QVERIFY(QDir().mkpath(subDir));
    QVERIFY(QDir().mkpath(reportFolder));
    QVERIFY(createFileWithSize(rootDir + "/direct-report.txt", 8));
    QVERIFY(createFileWithSize(subDir + "/nested-report.txt", 8));
    QVERIFY(createFileWithSize(reportFolder + "/report-nested.txt", 8));

    SearchOptions options = createRealtimeOptions(rootDir);
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("report"));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(rootDir + "/direct-report.txt"));
    QVERIFY(paths.contains(reportFolder));
    QVERIFY(!paths.contains(subDir + "/nested-report.txt"));
    QVERIFY(!paths.contains(reportFolder + "/report-nested.txt"));
}

void tst_FileNameSearchEngine::realtime_currentFolder_multiSearchPaths()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString dirOne = tempDir.path() + "/one";
    const QString subDir = dirOne + "/sub";
    const QString dirTwo = tempDir.path() + "/two";
    QVERIFY(QDir().mkpath(subDir));
    QVERIFY(QDir().mkpath(dirTwo));
    QVERIFY(createFileWithSize(dirOne + "/a.txt", 10));
    QVERIFY(createFileWithSize(subDir + "/nested-a.txt", 10));
    QVERIFY(createFileWithSize(dirTwo + "/b.txt", 10));

    SearchOptions options = createRealtimeOptions(dirOne);
    options.setSearchPaths({ dirOne, dirTwo });
    options.setSearchScope(SearchScope::CurrentFolder);

    std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
    engine->setSearchOptions(options);

    const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("txt"));
    QVERIFY(expected.hasValue());

    const QStringList paths = resultPaths(expected);
    QCOMPARE(paths.size(), 2);
    QVERIFY(paths.contains(dirOne + "/a.txt"));
    QVERIFY(paths.contains(dirTwo + "/b.txt"));
    QVERIFY(!paths.contains(subDir + "/nested-a.txt"));
}

void tst_FileNameSearchEngine::parity_indexedAndRealtime_returnSameResults()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString rootDir = tempDir.path() + "/docs";
    const QString indexDir = tempDir.path() + "/filename-index";
    QVERIFY(QDir().mkpath(rootDir));

    QVERIFY(createFileWithSize(rootDir + "/report.txt", 512));
    QVERIFY(createFileWithSize(rootDir + "/notes.md", 8));
    QVERIFY(createFileWithSize(rootDir + "/budget.txt", 64));
    // 目录名带 txt 后缀，扩展名过滤下两种实现都应排除
    QVERIFY(QDir().mkpath(rootDir + "/folder.txt"));

    createFileNameIndex(indexDir, {
                                      { rootDir + "/report.txt", "report.txt", "doc", "txt" },
                                      { rootDir + "/notes.md", "notes.md", "doc", "md" },
                                      { rootDir + "/budget.txt", "budget.txt", "doc", "txt" },
                                      { rootDir + "/folder.txt", "folder.txt", "dir", "txt" },
                              });

    stub_ext::StubExt stub;
    stub.set_lamda(DFMSEARCH::Global::fileNameIndexDirectory, [&indexDir]() {
        return indexDir;
    });

    // 同一组 options（时间过滤 + ext 过滤 + 关键词），indexed 与 realtime 结果应一致
    auto runWithMethod = [&rootDir](SearchMethod method) -> QStringList {
        SearchOptions options = createRealtimeOptions(rootDir);
        options.setSearchMethod(method);
        options.setMaxResults(100);

        TimeRangeFilter timeFilter;
        timeFilter.setTimeField(TimeField::ModifyTime)
                .setRange(QDateTime::fromSecsSinceEpoch(1709000000),
                          QDateTime::currentDateTime().addSecs(3600));
        options.setTimeRangeFilter(timeFilter);

        FileNameOptionsAPI api(options);
        api.setFileExtensions({ "txt" });

        std::unique_ptr<SearchEngine> engine(SearchEngine::create(SearchType::FileName));
        engine->setSearchOptions(options);

        const SearchResultExpected expected = engine->searchSync(SearchQuery::createSimpleQuery("txt"));
        QStringList paths;
        if (expected.hasValue()) {
            paths = resultPaths(expected);
        }
        std::sort(paths.begin(), paths.end());
        return paths;
    };

    const QStringList indexedPaths = runWithMethod(SearchMethod::Indexed);
    const QStringList realtimePaths = runWithMethod(SearchMethod::Realtime);

    QCOMPARE(indexedPaths, realtimePaths);
    QCOMPARE(indexedPaths.size(), 2);   // report.txt + budget.txt（notes.md 被 ext 过滤）
}

QObject *create_tst_FileNameSearchEngine()
{
    return new tst_FileNameSearchEngine();
}

#include "tst_filename_search_engine.moc"
