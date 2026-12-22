// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DSEARCH_GLOBAL_H
#define DSEARCH_GLOBAL_H

#include <optional>
#include <memory>

#include <QObject>

#define DFMSEARCH dfmsearch
#define DFM_SEARCH_BEGIN_NS namespace DFMSEARCH {
#define DFM_SEARCH_END_NS }
#define DFM_SEARCH_USE_NS using namespace DFMSEARCH;

DFM_SEARCH_BEGIN_NS
Q_NAMESPACE

namespace Global {
inline constexpr int kMinContentSearchKeywordLength = 2;

/**
 * @brief Check if a string contains only pinyin characters
 * @param input The string to check
 * @return true if the string contains only pinyin, false otherwise
 */
bool isPinyinSequence(const QString &input);

/**
 * @brief Check if a string is a valid pinyin acronym sequence
 * @param input The string to check
 * @return true if the string is a valid pinyin acronym, false otherwise
 */
bool isPinyinAcronymSequence(const QString &input);

/**
 * Determines if the given absolute path represents a hidden file/directory
 * or is contained within a hidden directory.
 *
 * A path is considered hidden if any component (except root) starts with '.'
 * and is not the special "." (current) or ".." (parent) directory.
 *
 * @param absolutePath The absolute filesystem path to check (must be normalized)
 * @return true if the path is hidden or inside hidden directories, false otherwise
 */
bool isHiddenPathOrInHiddenDir(const QString &absolutePath);

/**
 * @brief Check if the given file extension is supported for full-text search.
 * This function checks if the specified file extension is included in the list of supported extensions
 * for performing full-text searches within the application.
 * @param suffix The file extension to check.
 * @return True if the extension is supported, false otherwise.
 */
bool isSupportedContentSearchExtension(const QString &suffix);

/**
 * @brief Get a list of default file extensions that are supported for full-text search.
 * This function returns a list of file extensions that the application can process for full-text search,
 * ensuring that users can search through various document types.
 * @return A QStringList containing the supported file extensions.
 */
QStringList defaultContentSearchExtensions();

/**
 * @brief Gets the list of default indexed directories with deduplicated parent/child paths.
 *
 * If the list contains both a parent directory (e.g. "/home") and its child ("/home/test"),
 * only the parent directory is kept. Paths are normalized using QDir::cleanPath.
 *
 * @return QStringList Deduplicated directory list (sorted alphabetically)
 */
QStringList defaultIndexedDirectory();

/**
 * @brief Get the list of blacklist paths from DConfig.
 * This function reads the blacklist_paths configuration from the anything DConfig
 * and returns it as-is without additional processing.
 * @return A QStringList containing the blacklist paths, or empty list if reading fails.
 */
QStringList defaultBlacklistPaths();

/**
 * @brief Check if the specified path is within the content index directory.
 * This function verifies whether a given file path is located within the designated content index directory,
 * which is important for ensuring that only relevant files are included in search operations.
 * @param path The file path to check.
 * @return True if the path is within the content index directory, false otherwise.
 */
bool isPathInContentIndexDirectory(const QString &path);

/**
 * @brief Check if the content index is available.
 * This function checks the status of the content index to determine if it is accessible and ready for search operations.
 * @return True if the content index is available, false otherwise.
 */
bool isContentIndexAvailable();

/**
 * @brief Get the content index directory path.
 * This function provides the path to the directory where the content index is stored,
 * which is essential for performing searches on indexed content.
 * @return The path to the content index directory.
 */
QString contentIndexDirectory();

/**
 * @brief Check if the specified path is within the OCR text index directory.
 * This function verifies whether a given file path is located within the designated OCR text index directory,
 * which is important for ensuring that only relevant files are included in OCR text search operations.
 * @param path The file path to check.
 * @return True if the path is within the OCR text index directory, false otherwise.
 */
bool isPathInOcrTextIndexDirectory(const QString &path);

/**
 * @brief Check if the OCR text index is available.
 * This function checks the status of the OCR text index to determine if it is accessible and ready for search operations.
 * @return True if the OCR text index is available, false otherwise.
 */
bool isOcrTextIndexAvailable();

/**
 * @brief Get the OCR text index directory path.
 * This function provides the path to the directory where the OCR text index is stored,
 * which is essential for performing searches on indexed OCR-extracted text from images.
 * @return The path to the OCR text index directory.
 */
QString ocrTextIndexDirectory();

/**
 * @brief Check if the specified path is within the filename index directory.
 * This function verifies whether a given file path is located within the designated filename index directory,
 * ensuring that only relevant files are included in filename search operations.
 * @param path The file path to check.
 * @return True if the path is within the filename index directory, false otherwise.
 */
bool isPathInFileNameIndexDirectory(const QString &path);

/**
 * @brief Check if the filename index directory is available.
 * This function checks if the filename index directory physically exists.
 * @return True if the filename index directory is available, false otherwise.
 */
bool isFileNameIndexDirectoryAvailable();

/**
 * @brief Check if the filename index is ready for search operations.
 * Ready when the index physically exists, lastUpdateTime is present in
 * index_status.json, and none of createInProgress, updateInProgress, or
 * backlogExceeded is set (full build / recovery / rebuild / large event
 * backlog in progress means the index is not trustworthy). The dirty/clean
 * state is not checked: ordinary incremental updates keep the index searchable.
 * @return True if the filename index is ready for search, false otherwise.
 */
bool isFileNameIndexReadyForSearch();

/**
 * @brief Returns the current indexing status of the file name index,
 * mapped from index_status.json (legacy semantics preserved).
 *
 * Possible status values:
 * - std::nullopt   : index missing or status unavailable
 * - "scanning"     : full build / recovery / rebuild in progress (index not trustworthy)
 * - "updating"     : large event backlog in progress (index severely lagged)
 * - "monitoring"   : index usable (ordinary incremental updates may still be running)
 *
 * @return The current status string (lowercase), or nullopt if unavailable
 */
std::optional<QString> fileNameIndexStatus();

/**
 * @brief Get the filename index directory path.
 * This function provides the path to the directory where the filename index is stored,
 * which is essential for performing searches on indexed filenames.
 * @return The path to the filename index directory.
 */
QString fileNameIndexDirectory();

/**
 * @brief Get the version of the filename index from the JSON configuration file.
 * This function reads the version field from the filename index JSON file and returns it as an integer.
 * @return The version number of the filename index, or -1 if the version cannot be retrieved.
 */
int fileNameIndexVersion();

/**
 * @brief Get the version of the content index from the JSON configuration file.
 * This function reads the version field from the content index JSON file and returns it as an integer.
 * @return The version number of the content index, or -1 if the version cannot be retrieved.
 */
int contentIndexVersion();

/**
 * @brief Get the version of the OCR text index from the JSON configuration file.
 * This function reads the version field from the OCR text index JSON file and returns it as an integer.
 * @return The version number of the OCR text index, or -1 if the version cannot be retrieved.
 */
int ocrTextIndexVersion();

}   // namespace Global

// Enumeration for different types of search methods
enum SearchType {
    FileName,   // Search by file name
    Content,   // Search by content within files
    Ocr,   // Search by OCR-extracted text from images
    Recent = 10,   // Search recently-used files (DBus RecentManager data source)
    Semantic = 40,   // Semantic / natural-language search (launches sub-engines internally)
    Custom = 50   // User-defined search type
};
Q_ENUM_NS(SearchType)

// Enumeration for the status of the search operation
enum SearchStatus {
    Ready,   // The search engine is ready to perform a search
    Searching,   // The search operation is currently in progress
    Finished,   // The search operation has completed
    Cancelled,   // The search operation has been cancelled
    Error   // An error occurred during the search operation
    // Pause ?   // Optional: Indicates if the search can be paused
};
Q_ENUM_NS(SearchStatus)

// Enumeration for the method of searching
enum SearchMethod {
    Indexed,   // Search using pre-built indexes for faster results
    Realtime   // Search the file system in real-time for the most current results
};
Q_ENUM_NS(SearchMethod)

// Enumeration for the scope of searching
enum class SearchScope {
    Recursive,   // Search the search path and all of its subdirectories (default)
    CurrentFolder   // Search only direct children of each search path
};
Q_ENUM_NS(SearchScope)

// Enumeration for filtering result entries by filesystem kind
enum class SearchEntryKind {
    Any,   // Files and directories (default)
    FilesOnly,   // Exclude directories
    DirectoriesOnly   // Directories only
};
Q_ENUM_NS(SearchEntryKind)

// Enumeration for time field type
enum class TimeField {
    Unspecified,    // No specific time field (direct filter falls back to ModifyTime; semantic default uses BirthOrModify)
    BirthTime,      // File creation time
    ModifyTime,     // File modification time
    Both,           // Search BirthTime, ModifyTime, and AccessTime (union of results)
    AccessTime,     // File last access time (stat st_atim)
    BirthOrModify   // Search BirthTime or ModifyTime (legacy two-field union)
};
Q_ENUM_NS(TimeField)

// Enumeration for time unit
enum class TimeUnit {
    Minutes,   // Minute unit
    Hours,     // Hour unit
    Days,      // Day unit
    Weeks,     // Week unit
    Months,    // Month unit
    Years      // Year unit
};
Q_ENUM_NS(TimeUnit)

DFM_SEARCH_END_NS

Q_DECLARE_METATYPE(DFMSEARCH::SearchType);

#endif   // DSEARCH_GLOBAL_H
