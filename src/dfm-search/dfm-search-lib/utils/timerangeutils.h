// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TIMERANGEUTILS_H
#define TIMERANGEUTILS_H

#include <QDateTime>
#include <QList>
#include <QString>
#include <functional>

#include <lucene++/LuceneHeaders.h>

#include <dfm-search/dsearch_global.h>

DFM_SEARCH_BEGIN_NS

class TimeRangeFilter;

/**
 * @brief TimeRangeUtils provides utility functions for time range operations
 */
namespace TimeRangeUtils {

/**
 * @brief Convert QDateTime to Unix timestamp in seconds
 * @param dt The datetime to convert
 * @return Unix timestamp in seconds (0 if invalid)
 */
qint64 toEpochSecs(const QDateTime &dt);

/**
 * @brief Build a Lucene NumericRangeQuery for time range filtering
 * @param fieldName The field name to query (e.g., L"birth_time", L"modify_time")
 * @param startEpoch The start timestamp (in seconds), use 0 for no lower bound
 * @param endEpoch The end timestamp (in seconds), use INT64_MAX for no upper bound
 * @param includeLower Whether to include the lower bound
 * @param includeUpper Whether to include the upper bound
 * @return A NumericRangeQuery pointer, or nullptr if range is invalid
 */
Lucene::QueryPtr buildNumericRangeQuery(
        const wchar_t *fieldName,
        qint64 startEpoch,
        qint64 endEpoch,
        bool includeLower,
        bool includeUpper);

/**
 * @brief Check whether a time field needs post-filtering with a live stat access time
 *
 * AccessTime has no index field, and Both includes AccessTime in its union, so
 * neither can be pushed down as a MUST Lucene clause.
 */
bool requiresAccessTimePostFilter(TimeField field);

/**
 * @brief Check whether any configured filter needs access-time post-filtering
 */
bool hasAccessTimePostFilter(const QList<TimeRangeFilter> &filters);

/**
 * @brief Build a Lucene query for index-expressible time range filters
 *
 * BirthTime and ModifyTime build a NumericRangeQuery for the corresponding
 * field. BirthOrModify builds a BooleanQuery with SHOULD clauses for both
 * fields. AccessTime and Both return nullptr because they depend on live stat
 * access time and must be evaluated in the post-filter stage.
 *
 * The returned query is designed to be added to an outer query with BooleanClause::MUST.
 *
 * @param filter The time range filter containing field selection and range
 * @param birthTimeField The Lucene field name for birth time
 * @param modifyTimeField The Lucene field name for modification time
 * @return A Lucene query, or nullptr if the filter is invalid or not index-expressible
 */
Lucene::QueryPtr buildTimeRangeFilterQuery(
        const TimeRangeFilter &filter,
        const wchar_t *birthTimeField,
        const wchar_t *modifyTimeField);

/**
 * @brief Build a Lucene query for multiple time range filters combined with AND
 *
 * Each valid filter is converted with buildTimeRangeFilterQuery(). The resulting
 * subqueries are combined with BooleanClause::MUST, so a document must satisfy
 * every filter. Invalid filters are ignored.
 *
 * @param filters The time range filters to combine
 * @param birthTimeField The Lucene field name for birth time
 * @param modifyTimeField The Lucene field name for modification time
 * @return A Lucene query (single query or BooleanQuery), or nullptr if no valid filter exists
 */
Lucene::QueryPtr buildTimeRangeFiltersQuery(
        const QList<TimeRangeFilter> &filters,
        const wchar_t *birthTimeField,
        const wchar_t *modifyTimeField);

/**
 * @brief Evaluate a single time range filter using lazy time getters
 *
 * Getter callbacks are only invoked for the fields required by filter.timeField().
 * For Both, creation/modification are checked before access time, so accessTime
 * is not requested unless needed. Invalid filters are treated as matching.
 */
bool matchesTimeRangeFilter(
        const TimeRangeFilter &filter,
        const std::function<QDateTime()> &birthTime,
        const std::function<QDateTime()> &modifyTime,
        const std::function<QDateTime()> &accessTime);

/**
 * @brief Evaluate multiple time range filters combined with logical AND
 */
bool matchesTimeRangeFilters(
        const QList<TimeRangeFilter> &filters,
        const std::function<QDateTime()> &birthTime,
        const std::function<QDateTime()> &modifyTime,
        const std::function<QDateTime()> &accessTime);

/**
 * @brief Evaluate post-filter time conditions for an indexed candidate
 *
 * Only filters requiring live access-time evaluation (AccessTime and Both) are
 * checked; index-expressible filters are assumed to have been applied by the
 * Lucene query. Creation/modification timestamps come from stored index fields
 * (consistent with existing indexed time filtering; index freshness is handled
 * by deepin-anything update tasks, not per-query stat refresh) and access time
 * is read from the filesystem with QFileInfo::lastRead().
 */
bool matchesPostTimeRangeFilters(
        const QList<TimeRangeFilter> &filters,
        qint64 birthTimeSecs,
        qint64 modifyTimeSecs,
        const QString &filePath);

}   // namespace TimeRangeUtils

DFM_SEARCH_END_NS

#endif   // TIMERANGEUTILS_H
