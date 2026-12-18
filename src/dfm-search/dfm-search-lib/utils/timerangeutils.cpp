// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "timerangeutils.h"

#include <dfm-search/timerangefilter.h>
#include <QFileInfo>
#include <lucene++/NumericRangeQuery.h>
#include <lucene++/BooleanQuery.h>

DFM_SEARCH_BEGIN_NS

namespace TimeRangeUtils {

qint64 toEpochSecs(const QDateTime &dt)
{
    if (!dt.isValid()) {
        return 0;
    }
    return dt.toSecsSinceEpoch();
}

Lucene::QueryPtr buildNumericRangeQuery(
        const wchar_t *fieldName,
        qint64 startEpoch,
        qint64 endEpoch,
        bool includeLower,
        bool includeUpper)
{
    // Use INT64_MIN and INT64_MAX for unbounded ranges
    int64_t minVal = (startEpoch == 0) ? INT64_MIN : startEpoch;
    int64_t maxVal = (endEpoch == 0) ? INT64_MAX : endEpoch;

    // Use the default precisionStep (4)
    return Lucene::NumericRangeQuery::newLongRange(
            Lucene::String(fieldName),
            minVal,
            maxVal,
            includeLower,
            includeUpper);
}

bool requiresAccessTimePostFilter(TimeField field)
{
    return field == TimeField::AccessTime || field == TimeField::Both;
}

bool hasAccessTimePostFilter(const QList<TimeRangeFilter> &filters)
{
    for (const TimeRangeFilter &filter : filters) {
        if (filter.isValid() && requiresAccessTimePostFilter(filter.timeField())) {
            return true;
        }
    }
    return false;
}

Lucene::QueryPtr buildTimeRangeFilterQuery(
        const TimeRangeFilter &filter,
        const wchar_t *birthTimeField,
        const wchar_t *modifyTimeField)
{
    if (!filter.isValid()) {
        return nullptr;
    }

    const TimeField field = filter.timeField();
    if (requiresAccessTimePostFilter(field)) {
        return nullptr;
    }

    auto [start, end] = filter.resolveTimeRange();
    qint64 startEpoch = toEpochSecs(start);
    qint64 endEpoch = toEpochSecs(end);

    if (field == TimeField::BirthOrModify) {
        // Build BooleanQuery with SHOULD for both index-expressible time fields
        Lucene::BooleanQueryPtr timeBoolQuery = Lucene::newLucene<Lucene::BooleanQuery>();

        Lucene::QueryPtr birthQuery = buildNumericRangeQuery(
                birthTimeField, startEpoch, endEpoch,
                filter.includeLower(), filter.includeUpper());
        if (birthQuery) {
            timeBoolQuery->add(birthQuery, Lucene::BooleanClause::SHOULD);
        }

        Lucene::QueryPtr modifyQuery = buildNumericRangeQuery(
                modifyTimeField, startEpoch, endEpoch,
                filter.includeLower(), filter.includeUpper());
        if (modifyQuery) {
            timeBoolQuery->add(modifyQuery, Lucene::BooleanClause::SHOULD);
        }

        // Need at least one clause for a valid BooleanQuery
        return (birthQuery || modifyQuery) ? timeBoolQuery : nullptr;
    }

    // Single field query (Unspecified preserves the legacy ModifyTime fallback)
    const wchar_t *fieldName = (field == TimeField::BirthTime)
            ? birthTimeField
            : modifyTimeField;

    return buildNumericRangeQuery(
            fieldName, startEpoch, endEpoch,
            filter.includeLower(), filter.includeUpper());
}

Lucene::QueryPtr buildTimeRangeFiltersQuery(
        const QList<TimeRangeFilter> &filters,
        const wchar_t *birthTimeField,
        const wchar_t *modifyTimeField)
{
    QList<Lucene::QueryPtr> queries;
    for (const TimeRangeFilter &filter : filters) {
        Lucene::QueryPtr query = buildTimeRangeFilterQuery(
                filter, birthTimeField, modifyTimeField);
        if (query) {
            queries.append(query);
        }
    }

    if (queries.isEmpty()) {
        return nullptr;
    }
    if (queries.size() == 1) {
        return queries.first();
    }

    Lucene::BooleanQueryPtr combinedQuery = Lucene::newLucene<Lucene::BooleanQuery>();
    for (const Lucene::QueryPtr &query : queries) {
        combinedQuery->add(query, Lucene::BooleanClause::MUST);
    }
    return combinedQuery;
}

namespace {

bool timeInRange(const QDateTime &fileTime,
                 const QDateTime &start,
                 const QDateTime &end,
                 bool includeLower,
                 bool includeUpper)
{
    if (!fileTime.isValid()) {
        return false;
    }
    if (start.isValid()) {
        if (includeLower) {
            if (fileTime < start) {
                return false;
            }
        } else if (fileTime <= start) {
            return false;
        }
    }
    if (end.isValid()) {
        if (includeUpper) {
            if (fileTime > end) {
                return false;
            }
        } else if (fileTime >= end) {
            return false;
        }
    }
    return true;
}

QDateTime fromEpochSecs(qint64 secs)
{
    return secs > 0 ? QDateTime::fromSecsSinceEpoch(secs) : QDateTime();
}

}   // namespace

bool matchesTimeRangeFilter(
        const TimeRangeFilter &filter,
        const std::function<QDateTime()> &birthTime,
        const std::function<QDateTime()> &modifyTime,
        const std::function<QDateTime()> &accessTime)
{
    if (!filter.isValid()) {
        return true;
    }

    auto [start, end] = filter.resolveTimeRange();
    auto inRange = [&](const QDateTime &fileTime) {
        return timeInRange(fileTime, start, end, filter.includeLower(), filter.includeUpper());
    };

    switch (filter.timeField()) {
    case TimeField::AccessTime:
        return inRange(accessTime());
    case TimeField::BirthTime:
        return inRange(birthTime());
    case TimeField::ModifyTime:
    case TimeField::Unspecified:
        return inRange(modifyTime());
    case TimeField::BirthOrModify:
        return inRange(birthTime()) || inRange(modifyTime());
    case TimeField::Both:
        if (inRange(birthTime()) || inRange(modifyTime())) {
            return true;
        }
        return inRange(accessTime());
    }
    Q_UNREACHABLE();
}

bool matchesTimeRangeFilters(
        const QList<TimeRangeFilter> &filters,
        const std::function<QDateTime()> &birthTime,
        const std::function<QDateTime()> &modifyTime,
        const std::function<QDateTime()> &accessTime)
{
    for (const TimeRangeFilter &filter : filters) {
        if (!matchesTimeRangeFilter(filter, birthTime, modifyTime, accessTime)) {
            return false;
        }
    }
    return true;
}

bool matchesPostTimeRangeFilters(
        const QList<TimeRangeFilter> &filters,
        qint64 birthTimeSecs,
        qint64 modifyTimeSecs,
        const QString &filePath)
{
    if (!hasAccessTimePostFilter(filters)) {
        return true;
    }

    QDateTime accessTime;
    bool accessTimeLoaded = false;
    auto accessTimeGetter = [&]() -> QDateTime {
        if (!accessTimeLoaded) {
            accessTime = QFileInfo(filePath).lastRead();
            accessTimeLoaded = true;
        }
        return accessTime;
    };

    for (const TimeRangeFilter &filter : filters) {
        if (!filter.isValid() || !requiresAccessTimePostFilter(filter.timeField())) {
            continue;
        }
        const bool matched = matchesTimeRangeFilter(
                filter,
                [&]() { return fromEpochSecs(birthTimeSecs); },
                [&]() { return fromEpochSecs(modifyTimeSecs); },
                accessTimeGetter);
        if (!matched) {
            return false;
        }
    }
    return true;
}

}   // namespace TimeRangeUtils

DFM_SEARCH_END_NS
