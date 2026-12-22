// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "recentsearchstrategy.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QDir>
#include <QDateTime>
#include <QDebug>
#include <algorithm>

DFM_SEARCH_BEGIN_NS

namespace {
constexpr auto kDBusService = "org.deepin.Filemanager.Daemon";
constexpr auto kDBusPath = "/org/deepin/Filemanager/Daemon/RecentManager";
constexpr auto kDBusInterface = "org.deepin.Filemanager.Daemon.RecentManager";
constexpr auto kDBusMethod = "GetItemsInfo";
}   // namespace

RecentSearchStrategy::RecentSearchStrategy(const SearchOptions &options, QObject *parent)
    : BaseSearchStrategy(options, parent)
{
}

// ── DBus 获取 + JSON 解析 ──────────────────────────────────────────

QList<RecentItem> RecentSearchStrategy::fetchRecentItems()
{
    QList<RecentItem> items;

    QDBusInterface iface(QString::fromLatin1(kDBusService), QString::fromLatin1(kDBusPath),
                         QString::fromLatin1(kDBusInterface),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        qWarning() << "RecentManager DBus interface is invalid:"
                   << iface.lastError().message();
        return items;
    }

    QDBusPendingReply<QVariantList> reply = iface.call(QString::fromLatin1(kDBusMethod));
    if (!reply.isValid()) {
        qWarning() << "RecentManager GetItemsInfo failed:" << reply.error().message();
        return items;
    }
    const QVariantList &topLevelList = reply.value();

    for (const auto &v : topLevelList) {
        QDBusArgument dbusArg = v.value<QDBusArgument>();

        QVariantMap map;
        dbusArg >> map;   // 直接将QDBusArgument解包为QVariantMap
        if (!map.isEmpty()) {
            RecentItem item;
            item.href = map.value("Href").toString();
            item.path = map.value("Path").toString();
            item.modified = static_cast<qint64>(map.value("modified").toLongLong());
            if (!item.path.isEmpty() && item.modified > 0) {
                items.append(std::move(item));
            }
        }
    }

    return items;
}

// ── 过滤管道 ───────────────────────────────────────────────────────
//
// 三个 filterBy* 纯函数：输入 items + 约束 → 输出子集。
// 行为与 FileNameRealTimeStrategy 中的对应过滤逻辑保持一致，
// 确保语义搜索在不同数据源下产生可预期的匹配结果。

QList<RecentItem> RecentSearchStrategy::filterByKeyword(const QList<RecentItem> &items,
                                                        const QString &keyword) const
{
    if (keyword.isEmpty()) {
        return items;
    }

    const bool caseSensitive = m_options.caseSensitive();
    const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;

    QList<RecentItem> out;
    for (const RecentItem &item : items) {
        const QString fileName = QFileInfo(item.path).fileName();
        if (fileName.contains(keyword, cs)) {
            out.append(item);
        }
    }
    return out;
}

QList<RecentItem> RecentSearchStrategy::filterByExtensions(const QList<RecentItem> &items,
                                                           const QStringList &extensions,
                                                           bool allowDirectories) const
{
    if (extensions.isEmpty()) {
        return items;
    }

    QList<RecentItem> out;
    for (const RecentItem &item : items) {
        const QFileInfo info(item.path);
        if (info.isDir() && !allowDirectories) {
            continue;
        }
        const QString suffix = info.suffix().toLower();
        if (extensions.contains(suffix)) {
            out.append(item);
        }
    }
    return out;
}

QList<RecentItem> RecentSearchStrategy::filterByEntryKind(const QList<RecentItem> &items,
                                                          SearchEntryKind kind) const
{
    if (kind == SearchEntryKind::Any) {
        return items;
    }

    QList<RecentItem> out;
    for (const RecentItem &item : items) {
        const bool isDir = QFileInfo(item.path).isDir();
        const bool keep = (kind == SearchEntryKind::FilesOnly) ? !isDir : isDir;
        if (keep) {
            out.append(item);
        }
    }
    return out;
}

QList<RecentItem> RecentSearchStrategy::filterByTimeRange(const QList<RecentItem> &items) const
{
    const QList<TimeRangeFilter> filters = m_options.timeRangeFilters();

    // RecentItem 只有最近访问时间（modified），没有创建时间；
    // 因此所有时间条件统一基于该时间戳，filter.timeField() 在此被忽略。
    QList<RecentItem> out;
    for (const RecentItem &item : items) {
        const QDateTime fileTime = QDateTime::fromSecsSinceEpoch(item.modified);

        // 多个时间条件取 AND
        bool match = true;
        for (const TimeRangeFilter &filter : filters) {
            auto [start, end] = filter.resolveTimeRange();

            if (start.isValid()) {
                match = filter.includeLower() ? (fileTime >= start) : (fileTime > start);
            }
            if (match && end.isValid()) {
                match = filter.includeUpper() ? (fileTime <= end) : (fileTime < end);
            }
            if (!match) {
                break;
            }
        }
        if (match) {
            out.append(item);
        }
    }
    return out;
}

QList<RecentItem> RecentSearchStrategy::filterByExcludedPaths(const QList<RecentItem> &items) const
{
    QStringList excludedPaths = m_options.searchExcludedPaths();
    if (excludedPaths.isEmpty())
        return items;

    // 标准化路径：去除末尾斜杠、解析 "."/".."，确保路径边界匹配可靠。
    for (auto &p : excludedPaths)
        p = QDir::cleanPath(p);

    QList<RecentItem> out;
    for (const RecentItem &item : std::as_const(items)) {
        const bool excluded = std::any_of(excludedPaths.cbegin(), excludedPaths.cend(),
                                          [&item](const QString &excludedPath) {
                                              // 路径边界匹配：仅排除 excludedPath 自身或其子路径，
                                              // 避免 /home/uos/Downloads 误匹配 /home/uos/Downloads_backup。
                                              return item.path == excludedPath
                                                  || item.path.startsWith(excludedPath + QLatin1Char('/'));
                                          });
        if (!excluded) {
            out.append(item);
        }
    }
    return out;
}

// ── 结果构建 ───────────────────────────────────────────────────────

SearchResult RecentSearchStrategy::toSearchResult(const RecentItem &item) const
{
    SearchResult result(item.path);
    QFileInfo fi(item.path);

    if (m_options.detailedResultsEnabled()) {
        FileNameResultAPI api(result);
        api.setIsDirectory(fi.isDir());
        if (!fi.isDir()) {
            api.setFileType(fi.suffix().isEmpty() ? QStringLiteral("unknown") : fi.suffix().toLower());
            api.setFileExtension(fi.suffix().toLower());
            api.setSize(QString::number(fi.size()));
            api.setFileSizeBytes(fi.size());
        } else {
            api.setFileType(QStringLiteral("dir"));
        }
        api.setFilename(fi.fileName());
        api.setIsHidden(fi.isHidden());
        api.setModifyTimestamp(item.modified);   // 最近使用时间，非文件系统 mtime
    }

    return result;
}

// ── 主搜索流程 ─────────────────────────────────────────────────────

void RecentSearchStrategy::search(const SearchQuery &query)
{
    m_results.clear();

    QElapsedTimer timer;
    timer.start();

    // Step 1: 从 DBus 拉取全部最近使用记录
    QList<RecentItem> items = fetchRecentItems();

    if (m_cancelledRef && m_cancelledRef->load()) {
        emit searchFinished(m_results);
        return;
    }

    // Step 2: 黑名单路径过滤（尽早排除黑名单目录下的条目，减少后续过滤工作量）
    items = filterByExcludedPaths(items);

    // Step 3: 关键词过滤（仅 Simple 类型有 keyword；Boolean/Wildcard 暂不支持）
    QString keyword;
    if (query.type() == SearchQuery::Type::Simple) {
        keyword = query.keyword();
    } else if (query.type() == SearchQuery::Type::Boolean && !query.subQueries().isEmpty()) {
        // 布尔查询取第一个子查询作为关键词（最近记录量小，不做全文布尔）
        keyword = query.subQueries().first().keyword();
    }
    items = filterByKeyword(items, keyword);

    // Step 4: 扩展名 + 条目类型过滤
    FileNameOptionsAPI optApi(const_cast<SearchOptions &>(m_options));
    const QStringList exts = optApi.fileExtensions();
    const SearchEntryKind entryKind = optApi.entryKind();
    items = filterByExtensions(items, exts, entryKind == SearchEntryKind::DirectoriesOnly);
    items = filterByEntryKind(items, entryKind);

    // Step 5: 时间范围过滤（基于 modified 时间戳）
    if (m_options.hasTimeRangeFilter()) {
        items = filterByTimeRange(items);
    }

    // Step 6: 构建 SearchResult 并发射
    const bool resultFoundEnabled = m_options.resultFoundEnabled();
    const int maxResults = m_options.maxResults() > 0 ? m_options.maxResults() : INT_MAX;

    int count = 0;
    for (const RecentItem &item : std::as_const(items)) {
        if ((m_cancelledRef && m_cancelledRef->load()) || count >= maxResults) {
            break;
        }

        SearchResult result = toSearchResult(item);
        m_results.append(result);
        if (resultFoundEnabled) {
            emit resultFound(result);
        }
        ++count;
    }

    qInfo() << "Recent search completed in" << timer.elapsed() << "ms with" << count << "results";
    emit searchFinished(m_results);
}

void RecentSearchStrategy::cancel()
{
    if (m_cancelledRef)
        m_cancelledRef->store(true);
}

DFM_SEARCH_END_NS
