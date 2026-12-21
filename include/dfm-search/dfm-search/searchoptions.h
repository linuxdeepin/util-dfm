// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SEARCHOPTIONS_H
#define SEARCHOPTIONS_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <dfm-search/dsearch_global.h>
#include <dfm-search/timerangefilter.h>
#include <dfm-search/sizerangefilter.h>

DFM_SEARCH_BEGIN_NS

class SearchOptionsData;

class SearchOptions
{
public:
    /**
     * @brief Constructor
     */
    SearchOptions();

    /**
     * @brief Copy constructor
     */
    SearchOptions(const SearchOptions &other);

    /**
     * @brief Move constructor
     */
    SearchOptions(SearchOptions &&other) noexcept;

    /**
     * @brief Destructor
     */
    virtual ~SearchOptions();

    /**
     * @brief Assignment operator
     */
    SearchOptions &operator=(const SearchOptions &other);

    /**
     * @brief Move assignment operator
     */
    SearchOptions &operator=(SearchOptions &&other) noexcept;

    /**
     * @brief Get the search method
     */
    SearchMethod method() const;

    /**
     * @brief Set the search method
     * Indexed search is suitable for directories with established indexes,
     * it is fast but may not provide the latest results.
     * Real-time search directly scans the file system,
     * the results are the latest but may be slower.
     */
    void setSearchMethod(SearchMethod method);

    /**
     * @brief Get the search scope
     *
     * Returns SearchScope::Recursive by default, meaning the search path and
     * all of its subdirectories are searched.
     */
    SearchScope searchScope() const;

    /**
     * @brief Set the search scope
     *
     * SearchScope::CurrentFolder restricts results to direct children of
     * each search path. Subdirectory entries themselves may match, but their
     * contents are not searched.
     */
    void setSearchScope(SearchScope scope);

    /**
     * @brief Check if case sensitivity is enabled
     */
    bool caseSensitive() const;

    /**
     * @brief Set case sensitivity
     */
    void setCaseSensitive(bool sensitive);

    /**
     * @brief Get the starting search path
     *
     * Returns the first path from searchPaths(), or an empty string if no paths are set.
     * @return The primary search path
     */
    QString searchPath() const;

    /**
     * @brief Set the starting search path
     *
     * This replaces all search paths with a single path.
     * @param path The search path
     */
    void setSearchPath(const QString &path);

    /**
     * @brief Get all search paths
     *
     * When multiple paths are set, the search engine will search all of them
     * and combine results. Returns a list containing the single searchPath
     * if only one path was set via setSearchPath().
     *
     * @return List of search paths
     */
    QStringList searchPaths() const;

    /**
     * @brief Set multiple search paths
     *
     * When multiple paths are set, search engines that support multi-path
     * queries will build combined path prefix queries internally.
     *
     * @param paths List of search paths
     */
    void setSearchPaths(const QStringList &paths);

    /**
     * @brief Returns the current list of excluded search paths.
     *
     * @return A list of absolute directory paths that are excluded from searches.
     *         Returns an empty list if no exclusions are set.
     */
    QStringList searchExcludedPaths() const;

    /**
     * @brief Sets the list of excluded paths for search operations.
     *
     * When a path is in this list, it and its contents will be skipped during searches.
     * Paths should be absolute and normalized (use QDir::cleanPath for consistency).
     *
     * @param excludedPaths A list of directory paths to exclude from searches.
     *                      Empty list means no exclusions.
     */
    void setSearchExcludedPaths(const QStringList &excludedPaths);

    /**
     * @brief Set whether to include hidden files
     */
    void setIncludeHidden(bool include);

    /**
     * @brief Check if hidden files are included
     */
    bool includeHidden() const;

    /**
     * @brief Set whether to search hidden files only (exclude non-hidden files)
     */
    void setHiddenOnly(bool hiddenOnly);

    /**
     * @brief Check if the search is restricted to hidden files only
     */
    bool hiddenOnly() const;

    /**
     * @brief Get the maximum result count limit
     */
    int maxResults() const;

    /**
     * @brief Set the maximum result count limit
     */
    void setMaxResults(int count);

    /**
     * @brief Set a custom option
     */
    void setCustomOption(const QString &key, const QVariant &value);

    /**
     * @brief Get a custom option
     */
    QVariant customOption(const QString &key) const;

    /**
     * @brief Check if a specific custom option is set
     */
    bool hasCustomOption(const QString &key) const;

    /**
     * @brief Enables or disables detailed per-file search result notifications.
     *
     * When enabled, the signal @c resultFound will be emitted for each matching file,
     * providing more detailed search results. Note that this may cause significant
     * performance overhead, especially in index-based search modes where it is
     * NOT RECOMMENDED.
     *
     * @param enable Set @c true to enable per-file notifications, @c false to disable.
     */
    void setResultFoundEnabled(bool enable);

    /**
     * @brief Returns whether per-file result notifications are enabled.
     *
     * @return @c true if detailed per-file results are being emitted (with performance
     * overhead), @c false otherwise.
     */
    bool resultFoundEnabled() const;

    /**
     * @brief Enables or disables the addition of detailed information to search results.
     *
     * When enabled, search results will include additional metadata such as file size,
     * modification time, file type, etc. When disabled, only the basic path information
     * is included, which improves performance and reduces memory usage.
     *
     * This is separate from resultFoundEnabled() which controls whether result signals
     * are emitted during the search process.
     *
     * @param enable Set @c true to include detailed information in results, @c false for basic results only.
     */
    void setDetailedResultsEnabled(bool enable);

    /**
     * @brief Returns whether search results include detailed information.
     *
     * @return @c true if search results include detailed metadata, @c false if results
     * only contain basic path information.
     */
    bool detailedResultsEnabled() const;

    /**
     * @brief Sets the synchronization search timeout period in seconds.
     *
     * This timeout controls how long the system waits for search operations to
     * complete before aborting. Set to 0 to disable timeout (not recommended
     * for production environments).
     *
     * @param seconds Timeout duration in seconds (minimum 1, maximum 300)
     * @sa syncSearchTimeout()
     */
    void setSyncSearchTimeout(int seconds);

    /**
     * @brief Returns the current synchronization search timeout in seconds.
     *
     * @return Timeout duration in seconds (defualt is 60)
     * @sa setSyncSearchTimeout()
     */
    int syncSearchTimeout() const;

    /**
     * @brief Sets the batch processing time interval in milliseconds.
     *
     * This controls how frequently search results are batched and emitted during
     * asynchronous search operations. A larger interval reduces the frequency of
     * signal emissions but may make the UI feel less responsive. A smaller interval
     * provides more responsive updates but may impact performance with high result volumes.
     *
     * @param milliseconds Batch time interval in milliseconds (minimum 50, maximum 5000)
     * @sa batchTime()
     */
    void setBatchTime(int milliseconds);

    /**
     * @brief Returns the current batch processing time interval in milliseconds.
     *
     * @return Batch time interval in milliseconds (default is 1000)
     * @sa setBatchTime()
     */
    int batchTime() const;

    /**
     * @brief Sets the time range filter for search operations.
     *
     * The time range filter allows filtering search results based on file
     * creation time, modification time, or last access time. Both preset
     * ranges (like "Today", "Last 7 days") and custom datetime ranges are
     * supported.
     *
     * This replaces any previously configured time range filters with the
     * single given filter. To combine multiple time conditions (for example,
     * creation time AND modification time), use setTimeRangeFilters() or
     * addTimeRangeFilter().
     *
     * @param filter The TimeRangeFilter to apply
     * @sa timeRangeFilter(), hasTimeRangeFilter(), clearTimeRangeFilter(),
     *     setTimeRangeFilters(), addTimeRangeFilter()
     */
    void setTimeRangeFilter(const TimeRangeFilter &filter);

    /**
     * @brief Returns the current time range filter.
     *
     * If multiple filters are configured, returns the first one. Prefer
     * timeRangeFilters() when multiple conditions may be present.
     *
     * @return The current TimeRangeFilter
     * @sa setTimeRangeFilter(), timeRangeFilters()
     */
    TimeRangeFilter timeRangeFilter() const;

    /**
     * @brief Sets multiple time range filters for search operations.
     *
     * All valid filters are combined with logical AND: a file must satisfy
     * every filter to match. Within a single filter, TimeField::BirthOrModify
     * matches creation or modification time, while TimeField::Both matches
     * creation, modification, or access time (union/OR semantics). Invalid
     * filters are ignored.
     *
     * @param filters The TimeRangeFilters to apply
     * @sa timeRangeFilters(), addTimeRangeFilter(), clearTimeRangeFilters()
     */
    void setTimeRangeFilters(const QList<TimeRangeFilter> &filters);

    /**
     * @brief Appends a time range filter to the current filter list.
     *
     * The added filter is combined with existing filters using logical AND.
     * Invalid filters are ignored.
     *
     * @param filter The TimeRangeFilter to append
     * @sa setTimeRangeFilters(), timeRangeFilters()
     */
    void addTimeRangeFilter(const TimeRangeFilter &filter);

    /**
     * @brief Returns all configured time range filters.
     *
     * @return The list of valid TimeRangeFilter objects
     * @sa setTimeRangeFilters(), addTimeRangeFilter()
     */
    QList<TimeRangeFilter> timeRangeFilters() const;

    /**
     * @brief Checks if a time range filter is set.
     *
     * @return true if a valid time range filter is set, false otherwise
     * @sa setTimeRangeFilter(), clearTimeRangeFilter(), hasTimeRangeFilters()
     */
    bool hasTimeRangeFilter() const;

    /**
     * @brief Checks if a time range filter is set.
     *
     * Equivalent to hasTimeRangeFilter(); provided for API symmetry with
     * timeRangeFilters().
     *
     * @return true if at least one valid time range filter is set
     * @sa hasTimeRangeFilter(), timeRangeFilters()
     */
    bool hasTimeRangeFilters() const;

    /**
     * @brief Clears the time range filter.
     *
     * This clears all configured time range filters.
     *
     * @sa setTimeRangeFilter(), hasTimeRangeFilter(), clearTimeRangeFilters()
     */
    void clearTimeRangeFilter();

    /**
     * @brief Clears all configured time range filters.
     *
     * Equivalent to clearTimeRangeFilter(); provided for API symmetry with
     * setTimeRangeFilters().
     *
     * @sa clearTimeRangeFilter(), setTimeRangeFilters()
     */
    void clearTimeRangeFilters();

    /**
     * @brief Sets the file size range filter for search operations.
     *
     * The size range filter allows filtering search results based on file size in bytes.
     * Supports setting minimum and/or maximum file size boundaries.
     *
     * @param filter The SizeRangeFilter to apply
     * @sa sizeRangeFilter(), hasSizeRangeFilter(), clearSizeRangeFilter()
     */
    void setSizeRangeFilter(const SizeRangeFilter &filter);

    /**
     * @brief Returns the current file size range filter.
     *
     * @return The current SizeRangeFilter
     * @sa setSizeRangeFilter()
     */
    SizeRangeFilter sizeRangeFilter() const;

    /**
     * @brief Checks if a file size range filter is set.
     *
     * @return true if a valid size range filter is set, false otherwise
     * @sa setSizeRangeFilter(), clearSizeRangeFilter()
     */
    bool hasSizeRangeFilter() const;

    /**
     * @brief Clears the file size range filter.
     *
     * @sa setSizeRangeFilter(), hasSizeRangeFilter()
     */
    void clearSizeRangeFilter();

private:
    std::unique_ptr<SearchOptionsData> d;   // PIMPL
};

DFM_SEARCH_END_NS

Q_DECLARE_METATYPE(DFMSEARCH::SearchOptions);

#endif   // SEARCHOPTIONS_H
