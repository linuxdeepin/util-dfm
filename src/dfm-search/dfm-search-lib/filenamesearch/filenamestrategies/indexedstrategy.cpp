// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include "indexedstrategy.h"

#include <unistd.h>
#include <sys/types.h>

#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QDebug>
#include <QElapsedTimer>

#include <dfm-search/field_names.h>
#include <dfm-search/timerangefilter.h>
#include <dfm-search/sizerangefilter.h>

#include "utils/cancellablecollector.h"
#include "utils/searchutility.h"
#include "utils/lucenequeryutils.h"
#include "utils/timerangeutils.h"

DFM_SEARCH_BEGIN_NS

//--------------------------------------------------------------------
// QueryBuilder 实现
//--------------------------------------------------------------------

QueryBuilder::QueryBuilder()
{
}

Lucene::QueryPtr QueryBuilder::buildTypeQuery(const QStringList &types) const
{
    if (types.isEmpty()) {
        return nullptr;
    }

    BooleanQueryPtr typeQuery = newLucene<BooleanQuery>();

    for (const QString &type : types) {
        QString cleanType = type.trimmed().toLower();
        if (!cleanType.isEmpty()) {
            QueryPtr termQuery = newLucene<TermQuery>(
                    newLucene<Term>(LuceneFieldNames::FileName::kFileType,
                                    StringUtils::toUnicode(cleanType.toStdString())));
            typeQuery->add(termQuery, BooleanClause::SHOULD);
        }
    }

    return typeQuery;
}

Lucene::QueryPtr QueryBuilder::buildExtQuery(const QStringList &extensions) const
{
    if (extensions.isEmpty()) {
        return nullptr;
    }

    BooleanQueryPtr extQuery = newLucene<BooleanQuery>();

    for (const QString &ext : extensions) {
        QString cleanExt = ext.trimmed().toLower();
        if (!cleanExt.isEmpty()) {
            QueryPtr termQuery = newLucene<TermQuery>(
                    newLucene<Term>(LuceneFieldNames::FileName::kFileExt,
                                    StringUtils::toUnicode(cleanExt.toStdString())));
            extQuery->add(termQuery, BooleanClause::SHOULD);
        }
    }

    return extQuery;
}

Lucene::QueryPtr QueryBuilder::buildPinyinQuery(const QStringList &pinyins, SearchQuery::BooleanOperator op) const
{
    if (pinyins.isEmpty()) {
        return nullptr;
    }

    BooleanQueryPtr pinyinQuery = newLucene<BooleanQuery>();

    for (const QString &pinyin : pinyins) {
        QString cleanPinyin = pinyin.trimmed();
        if (!cleanPinyin.isEmpty() && Global::isPinyinSequence(cleanPinyin)) {
            QueryPtr termQuery = LuceneQueryUtils::buildNGramSearchQuery(
                    QString::fromWCharArray(LuceneFieldNames::FileName::kPinyin), cleanPinyin);
            if (termQuery) {
                pinyinQuery->add(termQuery, op == SearchQuery::BooleanOperator::AND ? BooleanClause::MUST : BooleanClause::SHOULD);
            }
        }
    }

    return pinyinQuery;
}

Lucene::QueryPtr QueryBuilder::buildPinyinAcronymQuery(const QStringList &acronyms, SearchQuery::BooleanOperator op) const
{
    if (acronyms.isEmpty()) {
        return nullptr;
    }

    BooleanQueryPtr acronymQuery = newLucene<BooleanQuery>();

    for (const QString &acronym : acronyms) {
        QString cleanAcronym = acronym.trimmed();
        if (!cleanAcronym.isEmpty()) {
            QueryPtr termQuery = LuceneQueryUtils::buildNGramSearchQuery(
                    QString::fromWCharArray(LuceneFieldNames::FileName::kPinyinAcronym), cleanAcronym);
            if (termQuery) {
                acronymQuery->add(termQuery, op == SearchQuery::BooleanOperator::AND ? BooleanClause::MUST : BooleanClause::SHOULD);
            }
        }
    }

    return acronymQuery;
}

Lucene::QueryPtr QueryBuilder::buildSimpleQuery(const QString &keyword, bool caseSensitive) const
{
    return LuceneQueryUtils::buildNGramSearchQuery(
            QString::fromWCharArray(LuceneFieldNames::FileName::kFileName), keyword, caseSensitive);
}

Lucene::QueryPtr QueryBuilder::buildWildcardQuery(const QString &keyword, bool caseSensitive) const
{
    if (keyword.isEmpty()) {
        return nullptr;
    }

    // 对于通配符查询，使用 file_name_lower 字段（非分词）而非 file_name（分词）
    QString processedKeyword = caseSensitive ? keyword : keyword.toLower();

    // 直接构建WildcardQuery，不使用QueryParser避免分词干扰
    return newLucene<WildcardQuery>(
            newLucene<Term>(LuceneFieldNames::FileName::kFileNameLower,
                            StringUtils::toUnicode(processedKeyword.toStdString())));
}

//--------------------------------------------------------------------
// IndexManager 实现
//--------------------------------------------------------------------

IndexManager::IndexManager()
{
}

FSDirectoryPtr IndexManager::getIndexDirectory(const QString &indexPath) const
{
    if (m_cachedDirectory && m_cachedIndexPath == indexPath) {
        return m_cachedDirectory;
    }

    m_cachedIndexPath = indexPath;
    try {
        m_cachedDirectory = FSDirectory::open(StringUtils::toUnicode(indexPath.toStdString()));
        return m_cachedDirectory;
    } catch (const LuceneException &e) {
        qWarning() << "Failed to open index directory:" << QString::fromStdWString(e.getError());
        return nullptr;
    }
}

IndexReaderPtr IndexManager::getIndexReader(FSDirectoryPtr directory) const
{
    if (!directory) {
        return nullptr;
    }

    if (m_cachedReader && m_cachedDirectory == directory) {
        return m_cachedReader;
    }

    try {
        if (IndexReader::indexExists(directory)) {
            m_cachedReader = IndexReader::open(directory, true);
            return m_cachedReader;
        }
    } catch (const LuceneException &e) {
        qWarning() << "Failed to open index reader:" << QString::fromStdWString(e.getError());
    }

    return nullptr;
}

SearcherPtr IndexManager::getSearcher(IndexReaderPtr reader) const
{
    if (!reader) {
        return nullptr;
    }

    if (m_cachedSearcher && m_cachedReader == reader) {
        return m_cachedSearcher;
    }

    try {
        m_cachedSearcher = newLucene<IndexSearcher>(reader);
        return m_cachedSearcher;
    } catch (const LuceneException &e) {
        qWarning() << "Failed to create searcher:" << QString::fromStdWString(e.getError());
        return nullptr;
    }
}

//--------------------------------------------------------------------
// FileNameIndexedStrategy 实现
//--------------------------------------------------------------------

FileNameIndexedStrategy::FileNameIndexedStrategy(const SearchOptions &options, QObject *parent)
    : FileNameBaseStrategy(options, parent)
{
    m_queryBuilder = std::make_unique<QueryBuilder>();
    m_indexManager = std::make_unique<IndexManager>();
    initializeIndexing();
}

FileNameIndexedStrategy::~FileNameIndexedStrategy() = default;

void FileNameIndexedStrategy::initializeIndexing()
{
    m_indexDir = Global::fileNameIndexDirectory();
    if (!QFileInfo::exists(m_indexDir)) {
        qWarning() << "Index directory does not exist:" << m_indexDir;
    }
}

void FileNameIndexedStrategy::search(const SearchQuery &query)
{
    m_results.clear();

    if (!QFileInfo::exists(m_indexDir)) {
        emit errorOccurred(SearchError(SearchErrorCode::InternalError));
        emit searchFinished(m_results);
        return;
    }

    // 获取文件类型设置
    FileNameOptionsAPI optionsApi(const_cast<SearchOptions &>(m_options));

    // 执行搜索
    try {
        performIndexSearch(query, optionsApi);
    } catch (const LuceneException &e) {
        qWarning() << "Lucene search exception:" << QString::fromStdWString(e.getError());
        emit errorOccurred(SearchError(SearchErrorCode::InternalError));
    } catch (const std::exception &e) {
        qWarning() << "Standard exception:" << e.what();
        emit errorOccurred(SearchError(SearchErrorCode::InternalError));
    }

    emit searchFinished(m_results);
}

void FileNameIndexedStrategy::performIndexSearch(const SearchQuery &query, const FileNameOptionsAPI &api)
{
    bool caseSensitive = m_options.caseSensitive();

    QStringList fileTypes = api.fileTypes();
    QStringList fileExtensions = api.fileExtensions();
    bool pinyinEnabled = api.pinyinEnabled();
    bool pinyinAcronymEnabled = api.pinyinAcronymEnabled();
    const SearchEntryKind entryKind = api.entryKind();

    // 1. 确定搜索类型
    SearchType searchType = determineSearchType(query, pinyinEnabled, pinyinAcronymEnabled, fileTypes, fileExtensions);

    // 2. 构建查询
    IndexQuery indexQuery = buildIndexQuery(query, searchType, caseSensitive, pinyinEnabled, pinyinAcronymEnabled, fileTypes, fileExtensions, entryKind);

    // 3. 执行查询并处理结果
    executeIndexQuery(indexQuery);
}

FileNameIndexedStrategy::SearchType FileNameIndexedStrategy::determineSearchType(
        const SearchQuery &query,
        bool pinyinEnabled,
        bool pinyinAcronymEnabled,
        const QStringList &fileTypes,
        const QStringList &fileExtensions) const
{
    QString keyword = query.keyword();
    bool hasKeyword = !keyword.isEmpty();
    bool hasFileTypes = !fileTypes.isEmpty();
    bool hasFileExts = !fileExtensions.isEmpty();
    bool isBoolean = (query.type() == SearchQuery::Type::Boolean);

    // 检查是否需要组合搜索（关键词 + 文件类型/后缀）
    bool combinedWithTypes = (hasKeyword || isBoolean) && (hasFileTypes || hasFileExts);
    if (combinedWithTypes) {
        return SearchType::Combined;
    }

    // 无关键词时，文件类型和后缀组合搜索
    if (!hasKeyword && (hasFileTypes || hasFileExts)) {
        return SearchType::Combined;
    }

    // 通配符查询类型（显式指定）
    if (query.type() == SearchQuery::Type::Wildcard) {
        return SearchType::Wildcard;
    }

    // 布尔查询
    if (isBoolean) {
        return SearchType::Boolean;
    }

    if ((pinyinEnabled || pinyinAcronymEnabled) && !isBoolean) {
        // 如果同时启用了拼音和拼音首字母
        if (pinyinEnabled && pinyinAcronymEnabled) {
            // 检查关键词是否为有效拼音序列
            if (hasKeyword && Global::isPinyinSequence(keyword)) {
                return SearchType::Pinyin;
            } else if (hasKeyword && Global::isPinyinAcronymSequence(keyword)) {
                // 不是有效拼音序列，但是有效的拼音首字母，fallback到拼音首字母搜索
                return SearchType::PinyinAcronym;
            } else {
                // 既不是拼音也不是有效的拼音首字母，使用简单搜索
                return SearchType::Simple;
            }
        }
        // 只启用拼音搜索
        else if (pinyinEnabled) {
            return SearchType::Pinyin;
        }
        // 只启用拼音首字母搜索
        else if (pinyinAcronymEnabled) {
            return SearchType::PinyinAcronym;
        }
    }

    // 默认简单搜索
    return SearchType::Simple;
}

FileNameIndexedStrategy::IndexQuery FileNameIndexedStrategy::buildIndexQuery(
        const SearchQuery &query,
        SearchType searchType,
        bool caseSensitive,
        bool pinyinEnabled,
        bool pinyinAcronymEnabled,
        const QStringList &fileTypes,
        const QStringList &fileExtensions,
        SearchEntryKind entryKind)
{
    IndexQuery result;
    result.type = searchType;
    result.caseSensitive = caseSensitive;
    result.fileTypes = fileTypes;
    result.fileExtensions = fileExtensions;
    result.usePinyin = pinyinEnabled;   // 设置拼音搜索标志
    result.usePinyinAcronym = pinyinAcronymEnabled;   // 设置拼音首字母搜索标志
    result.entryKind = entryKind;

    switch (searchType) {
    case SearchType::Simple:
        result.terms.append(query.keyword());
        break;
    case SearchType::Wildcard:
        result.terms.append(query.keyword());
        break;
    case SearchType::Boolean:
        result.terms = SearchUtility::extractBooleanKeywords(query);
        result.booleanOp = query.type() == SearchQuery::Type::Boolean ? query.booleanOperator() : SearchQuery::BooleanOperator::AND;
        break;
    case SearchType::Pinyin:
        result.terms.append(query.keyword());
        break;
    case SearchType::PinyinAcronym:
        result.terms.append(query.keyword());
        break;
    case SearchType::Combined:
        // 只有当有关键词时才设置 terms
        if (query.type() == SearchQuery::Type::Boolean) {
            result.terms = SearchUtility::extractBooleanKeywords(query);
            result.booleanOp = query.booleanOperator();
        } else if (!query.keyword().isEmpty()) {
            result.terms = QStringList { query.keyword() };
        }
        result.combineWithFileType = !fileTypes.isEmpty();
        result.combineWithFileExt = !fileExtensions.isEmpty();
        break;
    }

    return result;
}

void FileNameIndexedStrategy::executeIndexQuery(const IndexQuery &query)
{
    // 获取索引目录
    FSDirectoryPtr directory = m_indexManager->getIndexDirectory(m_indexDir);
    if (!directory) {
        emit errorOccurred(SearchError(SearchErrorCode::InternalError));
        return;
    }

    if (!IndexReader::indexExists(directory)) {
        qWarning() << "Index does not exist:" << m_indexDir;
        emit errorOccurred(SearchError(FileNameSearchErrorCode::FileNameIndexNotFound));
        return;
    }

    // 获取索引读取器
    IndexReaderPtr reader = m_indexManager->getIndexReader(directory);
    if (!reader || reader->numDocs() == 0) {
        qWarning() << "Index is empty";
        emit errorOccurred(SearchError(SearchErrorCode::InternalError));
        return;
    }

    // 获取搜索器
    SearcherPtr searcher = m_indexManager->getSearcher(reader);
    if (!searcher) {
        emit errorOccurred(SearchError(SearchErrorCode::InternalError));
        return;
    }

    // 构建查询
    QueryPtr luceneQuery;
    try {
        luceneQuery = buildLuceneQuery(query);
        if (!luceneQuery) {
            emit errorOccurred(SearchError(SearchErrorCode::InvalidQuery));
            return;
        }
    } catch (const LuceneException &e) {
        qWarning() << "Error building query:" << QString::fromStdWString(e.getError());
        emit errorOccurred(SearchError(SearchErrorCode::InvalidQuery));
        return;
    }
    // Measure the time taken to execute the search
    QElapsedTimer searchTimer;
    searchTimer.start();

    // 执行搜索
    const bool needsTimePostFilter = TimeRangeUtils::hasAccessTimePostFilter(m_options.timeRangeFilters());
    const bool needsScopePostFilter = m_options.searchScope() == SearchScope::CurrentFolder;
    const QStringList scopeSearchPaths = needsScopePostFilter ? m_options.searchPaths() : QStringList();
    const int32_t resultLimit = m_options.maxResults() > 0 ? m_options.maxResults() : 0;
    int32_t maxResults = resultLimit > 0 ? resultLimit : reader->numDocs();
    if (needsTimePostFilter || needsScopePostFilter) {
        // Filtering must happen before the maxResults cut, so collect all candidates.
        maxResults = reader->numDocs();
    }

    // 使用自定义 CancellableCollector 实现可中断搜索
    Collection<ScoreDocPtr> scoreDocs;
    try {
        // 创建可取消的收集器
        boost::shared_ptr<CancellableCollector> collector = newLucene<CancellableCollector>(m_cancelledRef, maxResults);

        // 执行搜索，使用自定义收集器
        searcher->search(luceneQuery, collector);

        // 获取收集到的文档
        scoreDocs = collector->getScoreDocs();

        qInfo() << "Filename search execution time:" << searchTimer.elapsed() << "ms"
                << "Total hits:" << collector->getTotalHits()
                << "Collected:" << scoreDocs.size();
    } catch (const SearchCancelledException &e) {
        qInfo() << "Filename search cancelled during execution";
        return;
    }

    // Measure the time taken to process search results
    QElapsedTimer resultTimer;
    resultTimer.start();
    auto docsSize = scoreDocs.size();
    m_results.reserve(resultLimit > 0 ? std::min<int32_t>(docsSize, resultLimit) : docsSize);

    auto parseTimestampField = [](const Lucene::DocumentPtr &d, const wchar_t *field) {
        const QString value = QString::fromStdWString(d->get(field));
        bool ok = false;
        const qint64 timestamp = value.toLongLong(&ok);
        return (ok && timestamp > 0) ? timestamp : 0;
    };

    // 实时处理搜索结果
    int resultCount = 0;
    for (int i = 0; i < docsSize; i++) {
        if (m_cancelledRef && m_cancelledRef->load()) {
            qInfo() << "Filename search cancelled";
            break;
        }
        if (resultLimit > 0 && resultCount >= resultLimit) {
            break;
        }

        try {
            ScoreDocPtr scoreDoc = scoreDocs[i];
            DocumentPtr doc = searcher->doc(scoreDoc->doc);
            QString path = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kFullPath));

            // Path filtering, excluded paths, hidden file — handled at query layer

            if (needsScopePostFilter
                && !SearchUtility::isDirectChildOfSearchPath(path, scopeSearchPaths)) {
                continue;
            }

            if (needsTimePostFilter) {
                const qint64 birthTimeSecs = parseTimestampField(doc, LuceneFieldNames::FileName::kBirthTime);
                const qint64 modifyTimeSecs = parseTimestampField(doc, LuceneFieldNames::FileName::kModifyTime);
                if (!TimeRangeUtils::matchesPostTimeRangeFilters(
                            m_options.timeRangeFilters(), birthTimeSecs, modifyTimeSecs, path)) {
                    continue;
                }
            }

            // 处理搜索结果
            if (Q_UNLIKELY(m_options.detailedResultsEnabled())) {
                m_results.append(processDetailedSearchResult(path, doc));
            } else {
                SearchResult result(path);
                m_results.append(std::move(result));
            }

            ++resultCount;

            // 实时发送结果
            if (Q_UNLIKELY(m_options.resultFoundEnabled()))
                emit resultFound(m_results.last());

        } catch (const LuceneException &e) {
            qWarning() << "Error processing result:" << QString::fromStdWString(e.getError());
            continue;
        }
    }

    qInfo() << "Filename result processing time:" << resultTimer.elapsed() << "ms";
}

SearchResult FileNameIndexedStrategy::processDetailedSearchResult(
        const QString &path,
        const Lucene::DocumentPtr &doc)
{
    // 创建搜索结果
    SearchResult result(path);

    FileNameResultAPI api(result);

    // 文件类型
    QString type = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kFileType));
    api.setFileType(type);
    api.setIsDirectory(type == "dir");

    // 文件名和扩展名
    QString fileName = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kFileName));
    api.setFilename(fileName);

    QString fileExt = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kFileExt));
    api.setFileExtension(fileExt);

    // 文件大小
    QString size = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kFileSizeStr));
    api.setSize(size);

    // 文件大小（数值，字节）
    QString fileSizeStr = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kFileSize));
    if (!fileSizeStr.isEmpty()) {
        bool ok = false;
        qint64 fileSizeBytes = fileSizeStr.toLongLong(&ok);
        if (ok && fileSizeBytes >= 0) {
            api.setFileSizeBytes(fileSizeBytes);
        }
    }

    // 隐藏状态
    QString isHiddenStr = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kIsHidden)).toLower();
    api.setIsHidden(isHiddenStr == "y");

    // 修改时间
    QString modifyTimeStr = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kModifyTime));
    if (!modifyTimeStr.isEmpty()) {
        bool ok = false;
        qint64 modifyTimestamp = modifyTimeStr.toLongLong(&ok);
        if (ok && modifyTimestamp > 0) {
            api.setModifyTimestamp(modifyTimestamp);
        }
    }

    // 创建时间
    QString birthTimeStr = QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kBirthTime));
    if (!birthTimeStr.isEmpty()) {
        bool ok = false;
        qint64 birthTimestamp = birthTimeStr.toLongLong(&ok);
        if (ok && birthTimestamp > 0) {
            api.setBirthTimestamp(birthTimestamp);
        }
    }

    // 拼音与拼音首字母
    api.setPinyin(QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kPinyin)));
    api.setPinyinAcronym(QString::fromStdWString(doc->get(LuceneFieldNames::FileName::kPinyinAcronym)));

    return result;
}

Lucene::QueryPtr FileNameIndexedStrategy::buildLuceneQuery(const IndexQuery &query) const
{
    BooleanQueryPtr finalQuery = newLucene<BooleanQuery>();
    bool hasValidQuery = false;

    switch (query.type) {
    case SearchType::Simple:
        if (!query.terms.isEmpty()) {
            QueryPtr simpleQuery = m_queryBuilder->buildSimpleQuery(query.terms.first(), query.caseSensitive);
            if (simpleQuery) {
                finalQuery->add(simpleQuery, BooleanClause::MUST);
                hasValidQuery = true;
            }
        }
        break;
    case SearchType::Wildcard:
        if (!query.terms.isEmpty()) {
            QueryPtr wildcardQuery = m_queryBuilder->buildWildcardQuery(query.terms.first(), query.caseSensitive);
            if (wildcardQuery) {
                finalQuery->add(wildcardQuery, BooleanClause::MUST);
                hasValidQuery = true;
            }
        }
        break;
    case SearchType::Boolean:
        if (!query.terms.isEmpty()) {
            BooleanQueryPtr booleanQuery = buildBooleanTermsQuery(query);
            if (booleanQuery) {
                finalQuery->add(booleanQuery, BooleanClause::MUST);
                hasValidQuery = true;
            }
        }
        break;
    case SearchType::Pinyin:
        if (!query.terms.isEmpty()) {
            BooleanQueryPtr combinedQuery = newLucene<BooleanQuery>();

            // 添加拼音查询
            if (Global::isPinyinSequence(query.terms.first())) {
                QueryPtr pinyinQuery = m_queryBuilder->buildPinyinQuery(query.terms);
                if (pinyinQuery) {
                    combinedQuery->add(pinyinQuery, BooleanClause::SHOULD);
                    hasValidQuery = true;
                }
            }

            // 添加普通关键词查询
            QueryPtr simpleQuery = m_queryBuilder->buildSimpleQuery(query.terms.first(), query.caseSensitive);
            if (simpleQuery) {
                combinedQuery->add(simpleQuery, BooleanClause::SHOULD);
                hasValidQuery = true;
            }

            if (hasValidQuery) {
                finalQuery->add(combinedQuery, BooleanClause::MUST);
            }
        }
        break;
    case SearchType::PinyinAcronym:
        if (!query.terms.isEmpty()) {
            BooleanQueryPtr combinedQuery = newLucene<BooleanQuery>();

            // 添加拼音首字母查询
            if (Global::isPinyinAcronymSequence(query.terms.first())) {
                QueryPtr pinyinAcronymQuery = m_queryBuilder->buildPinyinAcronymQuery(query.terms);
                if (pinyinAcronymQuery) {
                    combinedQuery->add(pinyinAcronymQuery, BooleanClause::SHOULD);
                    hasValidQuery = true;
                }
            }

            // 添加普通关键词查询
            QueryPtr simpleQuery = m_queryBuilder->buildSimpleQuery(query.terms.first(), query.caseSensitive);
            if (simpleQuery) {
                combinedQuery->add(simpleQuery, BooleanClause::SHOULD);
                hasValidQuery = true;
            }

            if (hasValidQuery) {
                finalQuery->add(combinedQuery, BooleanClause::MUST);
            }
        }
        break;
    case SearchType::Combined:
        if (!query.terms.isEmpty()) {
            BooleanQueryPtr combinedQuery = buildBooleanTermsQuery(query);
            if (combinedQuery) {
                finalQuery->add(combinedQuery, BooleanClause::MUST);
                hasValidQuery = true;
            }
        }

        // 构建文件类型查询
        if (query.combineWithFileType && !query.fileTypes.isEmpty()) {
            QueryPtr typeQuery = m_queryBuilder->buildTypeQuery(query.fileTypes);
            if (typeQuery) {
                finalQuery->add(typeQuery, BooleanClause::MUST);
                hasValidQuery = true;
            }
        }

        // 构建文件后缀查询
        if (query.combineWithFileExt && !query.fileExtensions.isEmpty()) {
            QueryPtr extQuery = m_queryBuilder->buildExtQuery(query.fileExtensions);
            if (extQuery) {
                finalQuery->add(extQuery, BooleanClause::MUST);
                hasValidQuery = true;
            }
        }
        break;
    }

    // Entry kind + extension-filter directory policy:
    // - DirectoriesOnly requires kFileType=dir.
    // - FilesOnly always excludes directories.
    // - An extension filter excludes directories by default unless the caller
    //   explicitly requested the "dir" file type (or DirectoriesOnly).
    const bool hasFileExtFilter = query.combineWithFileExt && !query.fileExtensions.isEmpty();
    const bool directoryRequestedByType = SearchUtility::containsDirectoryFileType(query.fileTypes);
    const bool excludeDirectories = query.entryKind == SearchEntryKind::FilesOnly
            || (query.entryKind == SearchEntryKind::Any && hasFileExtFilter && !directoryRequestedByType);

    auto buildDirectoryTypeQuery = []() -> QueryPtr {
        return newLucene<TermQuery>(
                newLucene<Term>(LuceneFieldNames::FileName::kFileType,
                                StringUtils::toUnicode("dir")));
    };

    if (query.entryKind == SearchEntryKind::DirectoriesOnly) {
        finalQuery->add(buildDirectoryTypeQuery(), BooleanClause::MUST);
        hasValidQuery = true;
    }

    if (excludeDirectories) {
        if (!hasValidQuery) {
            finalQuery->add(newLucene<MatchAllDocsQuery>(), BooleanClause::MUST);
            hasValidQuery = true;
        }
        finalQuery->add(buildDirectoryTypeQuery(), BooleanClause::MUST_NOT);
    }

    // hiddenOnly 本身就是有效主查询条件，不依赖其他 keyword/type/ext。
    // 让 "下载的隐藏文件" 这类无关键字的语义搜索能直接走 kIsHidden 倒排索引，
    // 同时让后续 pathPrefixQuery / excludedPaths / hidden filter 能正确叠加。
    // 必须在 pathPrefixQuery 等依赖 hasValidQuery 的块之前注入。
    if (m_options.hiddenOnly()) {
        QueryPtr hiddenOnlyQuery = Lucene::newLucene<Lucene::TermQuery>(
                Lucene::newLucene<Lucene::Term>(
                        LuceneFieldNames::FileName::kIsHidden,
                        L"Y"));
        finalQuery->add(hiddenOnlyQuery, Lucene::BooleanClause::MUST);
        hasValidQuery = true;
    }

    // Add time range filter queries (combined with AND).
    // AccessTime/Both are evaluated against live stat access time in the post-filter stage.
    if (m_options.hasTimeRangeFilter()) {
        const QList<TimeRangeFilter> filters = m_options.timeRangeFilters();
        QueryPtr timeQuery = TimeRangeUtils::buildTimeRangeFiltersQuery(
                filters,
                LuceneFieldNames::FileName::kBirthTime,
                LuceneFieldNames::FileName::kModifyTime);

        if (timeQuery) {
            finalQuery->add(timeQuery, BooleanClause::MUST);
            hasValidQuery = true;
        } else if (!hasValidQuery && TimeRangeUtils::hasAccessTimePostFilter(filters)) {
            // Only access-time-dependent conditions: keep the search in indexed mode
            // by taking all index docs as candidates, then post-filter by stat.
            finalQuery->add(newLucene<MatchAllDocsQuery>(), BooleanClause::MUST);
            hasValidQuery = true;
        }
    }

    // Add file size range filter query
    if (m_options.hasSizeRangeFilter()) {
        SizeRangeFilter sizeFilter = m_options.sizeRangeFilter();

        QueryPtr sizeQuery = TimeRangeUtils::buildNumericRangeQuery(
                LuceneFieldNames::FileName::kFileSize,
                sizeFilter.minSize(), sizeFilter.maxSize(),
                sizeFilter.includeLower(), sizeFilter.includeUpper());

        if (sizeQuery) {
            finalQuery->add(sizeQuery, BooleanClause::MUST);
            hasValidQuery = true;
        }
    }

    // Add path prefix query optimization
    QStringList searchPathsList = m_options.searchPaths();
    if (hasValidQuery) {
        QueryPtr pathPrefixQuery = LuceneQueryUtils::buildMultiPathPrefixQuery(
                searchPathsList,
                QString::fromWCharArray(LuceneFieldNames::FileName::kAncestorPaths));
        if (pathPrefixQuery) {
            finalQuery->add(pathPrefixQuery, BooleanClause::MUST);
            qInfo() << "Using multi-path prefix query for optimization:" << searchPathsList;
        }
    }

    // Add excluded paths filter (pushed down to query layer)
    if (hasValidQuery) {
        const QStringList &excludedPaths = m_options.searchExcludedPaths();
        if (!excludedPaths.isEmpty()) {
            QueryPtr excludedQuery = LuceneQueryUtils::buildMultiPathPrefixQuery(
                    excludedPaths,
                    QString::fromWCharArray(LuceneFieldNames::FileName::kAncestorPaths));
            if (excludedQuery) {
                finalQuery->add(excludedQuery, BooleanClause::MUST_NOT);
            }
        }
    }

    // Filter hidden files at query level to avoid losing results due to maxResults limit
    if (hasValidQuery && Q_LIKELY(!m_options.includeHidden())) {
        QueryPtr hiddenQuery = Lucene::newLucene<Lucene::TermQuery>(
                Lucene::newLucene<Lucene::Term>(
                        LuceneFieldNames::FileName::kIsHidden,
                        L"Y"));
        finalQuery->add(hiddenQuery, Lucene::BooleanClause::MUST_NOT);
    }

    return hasValidQuery ? finalQuery : nullptr;
}

BooleanQueryPtr FileNameIndexedStrategy::buildBooleanTermsQuery(const IndexQuery &query) const
{
    // 创建布尔查询
    BooleanQueryPtr booleanQuery = newLucene<BooleanQuery>();
    bool hasValidQuery = false;

    // 对每个搜索词创建子查询
    for (const QString &term : query.terms) {
        BooleanQueryPtr termQuery = newLucene<BooleanQuery>();
        bool termHasQuery = false;

        // 添加普通关键词查询
        QueryPtr keywordQuery = m_queryBuilder->buildSimpleQuery(term, query.caseSensitive);
        if (keywordQuery) {
            termQuery->add(keywordQuery, BooleanClause::SHOULD);
            termHasQuery = true;
        }

        // 添加拼音查询
        if (query.usePinyin && Global::isPinyinSequence(term)) {
            QueryPtr pinyinQuery = m_queryBuilder->buildPinyinQuery(QStringList { term });
            if (pinyinQuery) {
                termQuery->add(pinyinQuery, BooleanClause::SHOULD);
                termHasQuery = true;
            }
        }

        // 添加拼音首字母查询
        if (query.usePinyinAcronym && Global::isPinyinAcronymSequence(term)) {
            QueryPtr pinyinAcronymQuery = m_queryBuilder->buildPinyinAcronymQuery(QStringList { term });
            if (pinyinAcronymQuery) {
                termQuery->add(pinyinAcronymQuery, BooleanClause::SHOULD);
                termHasQuery = true;
            }
        }

        // 将当前词的查询添加到最终查询中，维持原始bool逻辑
        if (termHasQuery) {
            booleanQuery->add(termQuery, query.booleanOp == SearchQuery::BooleanOperator::AND ? BooleanClause::MUST : BooleanClause::SHOULD);
            hasValidQuery = true;
        }
    }

    return hasValidQuery ? booleanQuery : nullptr;
}

void FileNameIndexedStrategy::cancel()
{
    if (m_cancelledRef)
        m_cancelledRef->store(true);
}

DFM_SEARCH_END_NS
