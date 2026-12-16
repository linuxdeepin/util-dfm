// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "realtimestrategy.h"

#include <QDirIterator>
#include <QDateTime>
#include <QFileInfo>
#include <QStack>
#include <QElapsedTimer>
#include <QDebug>
#include <QRegularExpression>

#include <dfm-search/timerangefilter.h>
#include <dfm-search/sizerangefilter.h>

#include "utils/searchutility.h"

DFM_SEARCH_BEGIN_NS

namespace {

// 路径边界感知的排除判断：排除 /a/b 时只跳过 /a/b 及其子项，
// 不能误伤 /a/b2 这类同前缀目录。
bool isPathExcluded(const QString &path, const QStringList &excludedPaths)
{
    for (const QString &excludedPath : excludedPaths) {
        if (excludedPath.isEmpty())
            continue;

        QString normalized = excludedPath;
        if (normalized.endsWith(QLatin1Char('/')) && normalized.size() > 1)
            normalized.chop(1);

        if (normalized == QLatin1String("/"))
            return path.startsWith(QLatin1Char('/'));

        if (path == normalized || path.startsWith(normalized + QLatin1Char('/')))
            return true;
    }
    return false;
}

// 时间戳是否落在 [start, end] 范围内，边界含排语义由 filter 决定。
// 无效边界不参与检查（开放侧）。
bool timeInRange(const QDateTime &fileTime, const QDateTime &start, const QDateTime &end,
                 const TimeRangeFilter &filter)
{
    if (start.isValid()) {
        if (filter.includeLower()) {
            if (fileTime < start) {
                return false;
            }
        } else if (fileTime <= start) {
            return false;
        }
    }
    if (end.isValid()) {
        if (filter.includeUpper()) {
            if (fileTime > end) {
                return false;
            }
        } else if (fileTime >= end) {
            return false;
        }
    }
    return true;
}

// 把 fileTypes 分类展开成后缀集合并集，供遍历时现场判定文件归属。
// 与 indexed 侧 kFileType 查询语义对齐：目录 → dir；
// 后缀命中任一已知分类表（app/archive/audio/doc/pic/video）→ 该分类；
// 非目录且不属于任何已知分类（含无后缀）→ other；未知分类字符串永不匹配
// （对应 indexed 查空集）。
struct FileTypeMatcher
{
    explicit FileTypeMatcher(const QStringList &fileTypes)
    {
        for (const QString &type : fileTypes) {
            const QString cleanType = type.trimmed().toLower();
            if (cleanType == QLatin1String("dir")) {
                matchDirs = true;
            } else if (cleanType == QLatin1String("other")) {
                matchOther = true;
            } else {
                matchExtSets.append(Global::fileTypeExtensions(cleanType));
            }
        }

        if (matchOther) {
            // other 的补集基准是全部 6 个已知分类后缀的并集（与索引器写入
            // kFileType="other" 的判定一致），单独使用即返回所有非已知分类文件
            for (const QString &knownType : kKnownSuffixTypes) {
                allKnownExts.unite(Global::fileTypeExtensions(knownType));
            }
        }
    }

    bool matches(const QFileInfo &info) const
    {
        if (info.isDir()) {
            return matchDirs;
        }

        const QString suffix = info.suffix().toLower();
        for (const auto &set : matchExtSets) {
            if (set.contains(suffix)) {
                return true;
            }
        }

        // other：不属于任何已知分类（含无后缀文件）
        if (matchOther) {
            return !allKnownExts.contains(suffix);
        }
        return false;
    }

    static const QStringList kKnownSuffixTypes;

    bool matchDirs { false };
    bool matchOther { false };
    QList<QSet<QString>> matchExtSets;
    QSet<QString> allKnownExts;
};

const QStringList FileTypeMatcher::kKnownSuffixTypes { "app", "archive", "audio", "doc", "pic", "video" };

}   // namespace

FileNameRealTimeStrategy::FileNameRealTimeStrategy(const SearchOptions &options, QObject *parent)
    : FileNameBaseStrategy(options, parent)
{
}

FileNameRealTimeStrategy::~FileNameRealTimeStrategy() = default;

void FileNameRealTimeStrategy::search(const SearchQuery &query)
{
    m_results.clear();

    // 从搜索选项获取参数
    const QStringList searchPaths = m_options.searchPaths();
    const QStringList excludedPaths = m_options.searchExcludedPaths();
    const bool caseSensitive = m_options.caseSensitive();
    const bool includeHidden = m_options.includeHidden();
    const int maxResults = m_options.maxResults() > 0 ? m_options.maxResults() : INT_MAX;

    // 获取文件类型过滤
    FileNameOptionsAPI optionsApi(const_cast<SearchOptions &>(m_options));
    const QStringList fileExts = optionsApi.fileExtensions();
    const QStringList fileTypes = optionsApi.fileTypes();
    const bool detailedResults = m_options.detailedResultsEnabled();
    const bool resultFoundEnabled = m_options.resultFoundEnabled();

    // fileTypes 分类判定器（对齐 indexed 侧 kFileType 查询）
    const bool hasFileTypes = !fileTypes.isEmpty();
    FileTypeMatcher fileTypeMatcher(fileTypes);

    // fileExtensions 大小写归一化，对齐 indexed 侧 toLower() 语义
    QStringList normalizedExts;
    normalizedExts.reserve(fileExts.size());
    for (const QString &ext : fileExts) {
        normalizedExts.append(ext.trimmed().toLower());
    }

    // 检查搜索路径
    for (const QString &searchPath : searchPaths) {
        QFileInfo pathInfo(searchPath);
        if (!pathInfo.exists() || !pathInfo.isDir()) {
            emit errorOccurred(SearchError(SearchErrorCode::PathNotFound));
            emit searchFinished(m_results);
            return;
        }
    }

    // 性能计时
    QElapsedTimer searchTimer;
    searchTimer.start();

    // 设置基础过滤器
    QDir::Filters dirFilters = QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot;
    if (includeHidden) {
        dirFilters |= QDir::Hidden;
    }

    // 使用非递归的方式进行遍历（多路径：每个搜索根各自入栈）
    QStack<QString> directoryStack;
    for (const QString &searchPath : searchPaths) {
        directoryStack.push(searchPath);
    }

    int count = 0;
    QSet<QString> visitedDirs;   // 防止符号链接循环

    while (!directoryStack.isEmpty() && count < maxResults && !(m_cancelledRef && m_cancelledRef->load())) {
        // 取出一个目录进行处理
        QString currentDir = directoryStack.pop();

        // 避免符号链接循环
        QString canonicalPath = QFileInfo(currentDir).canonicalFilePath();
        if (visitedDirs.contains(canonicalPath)) {
            continue;
        }
        visitedDirs.insert(canonicalPath);

        // 检查是否在排除路径中
        if (isPathExcluded(currentDir, excludedPaths)) {
            continue;
        }

        // 获取当前目录的内容
        QDir dir(currentDir);
        QFileInfoList entries;
        try {
            entries = dir.entryInfoList(dirFilters, QDir::Name);
        } catch (const std::exception &e) {
            qWarning() << "Permission Denied: " << dir.absolutePath();
            continue;
        }

        // 如果无法读取目录，可能是因为权限问题
        if (entries.isEmpty() && !dir.exists()) {
            qWarning() << "Permission Denied: " << dir.absolutePath();
            continue;
        }

        // 处理当前目录中的每个条目
        for (const QFileInfo &info : std::as_const(entries)) {
            if ((m_cancelledRef && m_cancelledRef->load()) || count >= maxResults) {
                break;
            }

            // 将子目录添加到栈中以便后续处理
            // 符号链接目录不递归进入（防止循环），但其名称仍参与匹配
            if (info.isDir() && !info.isSymLink()) {
                directoryStack.push(info.filePath());
            }

            // 检查文件名是否匹配查询
            QString fileName = info.fileName();
            bool matches = false;

            // 如果只有过滤条件（时间/大小/类型/后缀）没有关键词，直接匹配
            bool hasKeyword = !query.keyword().isEmpty() || query.type() == SearchQuery::Type::Boolean;
            if (!hasKeyword && (m_options.hasTimeRangeFilter() || m_options.hasSizeRangeFilter()
                                || !normalizedExts.isEmpty() || hasFileTypes)) {
                matches = true;
            }
            // 简单查询模式
            else if (query.type() == SearchQuery::Type::Simple) {
                matches = fileName.contains(query.keyword(),
                                            caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
            }
            // 通配符查询模式
            else if (query.type() == SearchQuery::Type::Wildcard) {
                matches = matchWildcard(fileName, query.keyword(), caseSensitive);
            }
            // 布尔查询模式
            else if (query.type() == SearchQuery::Type::Boolean) {
                matches = matchBoolean(fileName, query, caseSensitive, false);
            }

            // 如果文件 suffix 过滤器不为空，检查文件 suffix 是否匹配
            if (matches && !normalizedExts.isEmpty()) {
                const QString &suffix = info.suffix().toLower();
                if (!normalizedExts.contains(suffix)) {
                    matches = false;
                }
            }

            // 文件类型（分类）过滤，对齐 indexed 侧 kFileType 查询
            if (matches && hasFileTypes) {
                matches = fileTypeMatcher.matches(info);
            }

            // 时间范围过滤：多个条件取 AND，单个条件内 TimeField::Both 仍是 OR
            if (matches && m_options.hasTimeRangeFilter()) {
                const QList<TimeRangeFilter> filters = m_options.timeRangeFilters();
                for (const TimeRangeFilter &filter : filters) {
                    auto [start, end] = filter.resolveTimeRange();
                    bool filterMatches = false;

                    if (filter.timeField() == TimeField::Both) {
                        // Both：birth 或 modify 任一命中即算匹配（对齐 indexed 侧 SHOULD 语义）
                        filterMatches = timeInRange(info.lastModified(), start, end, filter)
                                || timeInRange(info.birthTime(), start, end, filter);
                    } else {
                        QDateTime fileTime = (filter.timeField() == TimeField::BirthTime)
                                ? info.birthTime()
                                : info.lastModified();
                        filterMatches = timeInRange(fileTime, start, end, filter);
                    }

                    if (!filterMatches) {
                        matches = false;
                        break;
                    }
                }
            }

            // 文件大小范围过滤
            if (matches && m_options.hasSizeRangeFilter()) {
                SizeRangeFilter sizeFilter = m_options.sizeRangeFilter();
                qint64 fileSize = info.size();

                bool sizeMatch = true;
                if (sizeFilter.minSize() > 0) {
                    if (sizeFilter.includeLower()) {
                        sizeMatch = sizeMatch && (fileSize >= sizeFilter.minSize());
                    } else {
                        sizeMatch = sizeMatch && (fileSize > sizeFilter.minSize());
                    }
                }
                if (sizeFilter.maxSize() > 0) {
                    if (sizeFilter.includeUpper()) {
                        sizeMatch = sizeMatch && (fileSize <= sizeFilter.maxSize());
                    } else {
                        sizeMatch = sizeMatch && (fileSize < sizeFilter.maxSize());
                    }
                }
                matches = sizeMatch;
            }

            if (matches && m_options.hiddenOnly() && !info.isHidden()) {
                matches = false;
            }

            if (matches) {
                // 创建搜索结果
                SearchResult result(info.filePath());

                if (detailedResults) {
                    FileNameResultAPI api(result);
                    api.setIsDirectory(info.isDir());

                    if (!info.isDir()) {
                        api.setFileType(info.suffix().isEmpty() ? "unknown" : info.suffix().toLower());
                        api.setFileExtension(info.suffix().toLower());
                        api.setSize(QString::number(info.size()));
                        api.setFileSizeBytes(info.size());
                    } else {
                        api.setFileType("dir");
                    }

                    api.setFilename(info.fileName());
                    api.setIsHidden(info.isHidden());

                    // 设置修改时间戳
                    api.setModifyTimestamp(info.lastModified().toSecsSinceEpoch());

                    // 设置创建时间戳
                    QDateTime birthTime = info.birthTime();
                    if (birthTime.isValid()) {
                        api.setBirthTimestamp(birthTime.toSecsSinceEpoch());
                    }
                }

                // 实时发送结果
                if (resultFoundEnabled) {
                    emit resultFound(result);
                }

                // 添加到结果集合
                m_results.append(result);
                count++;
            }
        }
    }

    qInfo() << "Real-time filename search completed in" << searchTimer.elapsed() << "ms with" << count << "results";
    emit searchFinished(m_results);
}

bool FileNameRealTimeStrategy::matchPinyin(const QString &fileName, const QString &keyword)
{
    // 实时搜索不支持拼音匹配
    Q_UNUSED(fileName);
    Q_UNUSED(keyword);
    return false;
}

bool FileNameRealTimeStrategy::matchBoolean(const QString &fileName, const SearchQuery &query,
                                            bool caseSensitive, bool pinyinEnabled)
{
    Q_UNUSED(pinyinEnabled);   // 实时搜索不支持拼音匹配

    // 获取布尔操作符类型
    auto op = query.booleanOperator();

    // 获取子查询列表
    const auto &subQueries = query.subQueries();

    // 如果没有子查询，使用简单匹配
    if (subQueries.isEmpty()) {
        return fileName.contains(query.keyword(),
                                 caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
    }

    // 根据布尔操作符处理
    switch (op) {
    case SearchQuery::BooleanOperator::AND: {
        // 所有子查询都必须匹配
        for (const auto &subQuery : subQueries) {
            bool subMatch = matchBoolean(fileName, subQuery, caseSensitive, false);
            if (!subMatch) {
                return false;
            }
        }
        return true;
    }

    case SearchQuery::BooleanOperator::OR: {
        // 任一子查询匹配即可
        for (const auto &subQuery : subQueries) {
            bool subMatch = matchBoolean(fileName, subQuery, caseSensitive, false);
            if (subMatch) {
                return true;
            }
        }
        return false;
    }
    }

    return false;
}

bool FileNameRealTimeStrategy::matchWildcard(const QString &fileName, const QString &pattern, bool caseSensitive)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    // 利用Qt内置的通配符匹配功能
    QRegularExpression regex = QRegularExpression::fromWildcard(
            pattern,
            caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
    return regex.match(fileName).hasMatch();
#else
    QRegExp regex = QRegExp(pattern, caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive, QRegExp::Wildcard);
    return regex.exactMatch(fileName);
#endif
}

void FileNameRealTimeStrategy::cancel()
{
    if (m_cancelledRef)
        m_cancelledRef->store(true);
}

DFM_SEARCH_END_NS
