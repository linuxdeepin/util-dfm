// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <dfm-search/searchoptions.h>

#include <QDir>

#include "searchoptionsdata.h"

DFM_SEARCH_BEGIN_NS

SearchOptionsData::SearchOptionsData()
    : method(SearchMethod::Indexed),
      scope(SearchScope::Recursive),
      caseSensitive(false),
      searchPath(QDir::homePath()),
      includeHidden(false),
      hiddenOnly(false),
      maxResults(-1),
      resultFoundEnabled(false),
      detailedResultsEnabled(false)
{
}

/////////////

SearchOptions::SearchOptions()
    : d(std::make_unique<SearchOptionsData>())
{
}

SearchOptions::SearchOptions(const SearchOptions &other)
    : d(std::make_unique<SearchOptionsData>(*other.d))
{
}

SearchOptions::SearchOptions(SearchOptions &&other) noexcept
    : d(std::move(other.d))
{
}

SearchOptions::~SearchOptions() = default;

SearchOptions &SearchOptions::operator=(const SearchOptions &other)
{
    if (this != &other) {
        d = std::make_unique<SearchOptionsData>(*other.d);
    }
    return *this;
}

SearchOptions &SearchOptions::operator=(SearchOptions &&other) noexcept
{
    if (this != &other) {
        d = std::move(other.d);
    }
    return *this;
}

SearchMethod SearchOptions::method() const
{
    return d->method;
}

void SearchOptions::setSearchMethod(SearchMethod method)
{
    d->method = method;
}

SearchScope SearchOptions::searchScope() const
{
    return d->scope;
}

void SearchOptions::setSearchScope(SearchScope scope)
{
    d->scope = scope;
}

bool SearchOptions::caseSensitive() const
{
    return d->caseSensitive;
}

void SearchOptions::setCaseSensitive(bool sensitive)
{
    d->caseSensitive = sensitive;
}

QString SearchOptions::searchPath() const
{
    if (!d->searchPathsList.isEmpty()) {
        return d->searchPathsList.first();
    }
    return d->searchPath;
}

void SearchOptions::setSearchPath(const QString &path)
{
    d->searchPath = path;
    d->searchPathsList.clear();
}

QStringList SearchOptions::searchPaths() const
{
    if (!d->searchPathsList.isEmpty()) {
        return d->searchPathsList;
    }
    if (!d->searchPath.isEmpty()) {
        return QStringList { d->searchPath };
    }
    return {};
}

void SearchOptions::setSearchPaths(const QStringList &paths)
{
    d->searchPathsList = paths;
    if (!paths.isEmpty()) {
        d->searchPath = paths.first();
    }
}

QStringList SearchOptions::searchExcludedPaths() const
{
    return d->searchExcludedPaths;
}

void SearchOptions::setSearchExcludedPaths(const QStringList &excludedPaths)
{
    d->searchExcludedPaths = excludedPaths;
}

void SearchOptions::setIncludeHidden(bool include)
{
    d->includeHidden = include;
}

bool SearchOptions::includeHidden() const
{
    return d->includeHidden;
}

void SearchOptions::setHiddenOnly(bool hiddenOnly)
{
    d->hiddenOnly = hiddenOnly;
}

bool SearchOptions::hiddenOnly() const
{
    return d->hiddenOnly;
}

int SearchOptions::maxResults() const
{
    return d->maxResults;
}

void SearchOptions::setMaxResults(int count)
{
    d->maxResults = count;
}

void SearchOptions::setCustomOption(const QString &key, const QVariant &value)
{
    d->customOptions[key] = value;
}

QVariant SearchOptions::customOption(const QString &key) const
{
    return d->customOptions.value(key);
}

bool SearchOptions::hasCustomOption(const QString &key) const
{
    return d->customOptions.contains(key);
}

void SearchOptions::setResultFoundEnabled(bool enable)
{
    d->resultFoundEnabled = enable;
}

bool SearchOptions::resultFoundEnabled() const
{
    return d->resultFoundEnabled;
}

void SearchOptions::setDetailedResultsEnabled(bool enable)
{
    d->detailedResultsEnabled = enable;
}

bool SearchOptions::detailedResultsEnabled() const
{
    return d->detailedResultsEnabled;
}

void SearchOptions::setSyncSearchTimeout(int seconds)
{
    d->syncSearchTimeoutSecs = seconds;
}

int SearchOptions::syncSearchTimeout() const
{
    return d->syncSearchTimeoutSecs;
}

void SearchOptions::setBatchTime(int milliseconds)
{
    // 限制批处理时间范围在 50ms 到 5000ms 之间
    if (milliseconds < 50) {
        milliseconds = 50;
    } else if (milliseconds > 5000) {
        milliseconds = 5000;
    }
    d->batchTimeMs = milliseconds;
}

int SearchOptions::batchTime() const
{
    return d->batchTimeMs;
}

void SearchOptions::setTimeRangeFilter(const TimeRangeFilter &filter)
{
    d->timeRangeFilters.clear();
    if (filter.isValid()) {
        d->timeRangeFilters.append(filter);
    }
}

TimeRangeFilter SearchOptions::timeRangeFilter() const
{
    if (!d->timeRangeFilters.isEmpty()) {
        return d->timeRangeFilters.first();
    }
    return TimeRangeFilter();
}

void SearchOptions::setTimeRangeFilters(const QList<TimeRangeFilter> &filters)
{
    d->timeRangeFilters.clear();
    for (const TimeRangeFilter &filter : filters) {
        if (filter.isValid()) {
            d->timeRangeFilters.append(filter);
        }
    }
}

void SearchOptions::addTimeRangeFilter(const TimeRangeFilter &filter)
{
    if (filter.isValid()) {
        d->timeRangeFilters.append(filter);
    }
}

QList<TimeRangeFilter> SearchOptions::timeRangeFilters() const
{
    return d->timeRangeFilters;
}

bool SearchOptions::hasTimeRangeFilter() const
{
    return !d->timeRangeFilters.isEmpty();
}

bool SearchOptions::hasTimeRangeFilters() const
{
    return hasTimeRangeFilter();
}

void SearchOptions::clearTimeRangeFilter()
{
    d->timeRangeFilters.clear();
}

void SearchOptions::clearTimeRangeFilters()
{
    clearTimeRangeFilter();
}

void SearchOptions::setSizeRangeFilter(const SizeRangeFilter &filter)
{
    d->sizeRangeFilter = filter;
}

SizeRangeFilter SearchOptions::sizeRangeFilter() const
{
    return d->sizeRangeFilter;
}

bool SearchOptions::hasSizeRangeFilter() const
{
    return d->sizeRangeFilter.isValid();
}

void SearchOptions::clearSizeRangeFilter()
{
    d->sizeRangeFilter.clear();
}

DFM_SEARCH_END_NS
