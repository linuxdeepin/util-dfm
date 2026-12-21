// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SEARCHOPTIONSDATA_H
#define SEARCHOPTIONSDATA_H

#include <QList>
#include <QVariantHash>
#include <QStringList>

#include <dfm-search/dsearch_global.h>
#include <dfm-search/timerangefilter.h>
#include <dfm-search/sizerangefilter.h>

DFM_SEARCH_BEGIN_NS

/**
 * @brief The SearchOptionsData class provides the private implementation for SearchOptions
 *
 * This class implements the PIMPL pattern for SearchOptions, containing all the
 * actual data members and implementation details.
 */
class SearchOptionsData
{
public:
    /**
     * @brief Default constructor
     */
    SearchOptionsData();

    // Public data fields
    SearchMethod method;   ///< The search method to use
    SearchScope scope;   ///< The search scope (whole subtree or current folder only)
    bool caseSensitive;   ///< Whether search is case sensitive
    QString searchPath;   ///< The path to search in
    QStringList searchPathsList;   ///< Multiple search paths
    QStringList searchExcludedPaths;   ///< excluded search paths.
    bool includeHidden;   ///< Whether to include hidden files
    bool hiddenOnly;   ///< Whether to search hidden files only (exclude non-hidden)
    int maxResults;   ///< Maximum number of results to return
    QVariantHash customOptions;   ///< Custom search options
    bool resultFoundEnabled;   ///< Whether to enable result found notifications
    bool detailedResultsEnabled;   ///< Whether to include detailed information in search results
    int syncSearchTimeoutSecs { 60 };
    int batchTimeMs { 1000 };   ///< Batch processing time interval in milliseconds
    QList<TimeRangeFilter> timeRangeFilters;   ///< Time range filters for search (combined with AND)
    SizeRangeFilter sizeRangeFilter;   ///< File size range filter for search
};

DFM_SEARCH_END_NS

#endif   // SEARCHOPTIONSDATA_H
