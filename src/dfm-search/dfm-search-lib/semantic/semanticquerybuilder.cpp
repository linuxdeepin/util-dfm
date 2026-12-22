// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "semanticquerybuilder.h"

#include <dfm-search/filenamesearchapi.h>
#include <dfm-search/contentsearchapi.h>
#include <dfm-search/ocrtextsearchapi.h>
#include <dfm-search/searchfactory.h>
#include <dfm-search/dsearch_global.h>

DFM_SEARCH_BEGIN_NS

SemanticQueryBuilder::SemanticQueryBuilder() = default;
SemanticQueryBuilder::~SemanticQueryBuilder() = default;

SemanticSearchPlan SemanticQueryBuilder::build(const ParsedIntent &intent)
{
    SemanticSearchPlan plan;

    // Pass location info through to plan (searcher handles per-directory options)
    plan.searchDirectories = intent.searchDirectories();
    plan.includeHidden = intent.includeHidden() || intent.hiddenOnly();
    plan.hiddenOnly = intent.hiddenOnly();
    plan.recentOnly = intent.recentOnly();

    // When hiddenOnly is true, or the user asked for folders (文件夹/目录),
    // force filename-only search (no content/OCR).
    const SearchEntryKind entryKind = intent.entryKind();
    const bool directoryTarget = entryKind == SearchEntryKind::DirectoriesOnly;
    const SearchTarget effectiveTarget = (intent.hiddenOnly() || directoryTarget)
            ? SearchTarget::FileNameOnly
            : intent.searchTarget();

    // ── Recently-used files: route to RecentSearchEngine (DBus data source) ──
    // 最近使用记录不在 lucene++ 索引中，因此当 recentOnly 为 true 时，
    // 抑制所有 index-based 引擎，仅启动 Recent 引擎。
    if (plan.recentOnly) {
        plan.recentOptions = buildBaseOptions(intent.timeConstraint(), intent.sizeConstraint());
        // Recent 引擎不依赖 SearchMethod::Indexed，但保留 options 一致性
        plan.recentOptions->setSearchMethod(SearchMethod::Realtime);

        FileNameOptionsAPI recentApi(*plan.recentOptions);
        recentApi.setEntryKind(entryKind);
        if (!intent.fileExtensions().isEmpty()) {
            recentApi.setFileExtensions(intent.fileExtensions());
        }

        if (intent.keywords().size() == 1) {
            plan.recentQuery = SearchFactory::createQuery(intent.keywords().first());
        } else if (intent.keywords().size() > 1) {
            plan.recentQuery = SearchFactory::createQuery(intent.keywords(), SearchQuery::Type::Boolean);
        } else {
            plan.recentQuery = SearchFactory::createQuery(QStringLiteral(""));
        }

        return plan;   // recentOnly 独占搜索路径，不启动其他引擎
    }

    // Determine time field strategy
    switch (intent.timeConstraint().timeField()) {
    case TimeField::Unspecified:
        // Time constraint exists but no action specified → legacy two-field union
        plan.timeField = TimeField::BirthOrModify;
        break;
    case TimeField::BirthTime:
    case TimeField::ModifyTime:
    case TimeField::AccessTime:
    case TimeField::BirthOrModify:
    case TimeField::Both:
        plan.timeField = intent.timeConstraint().timeField();
        break;
    }

    // Base options shared across all search paths
    SearchOptions baseOpts = buildBaseOptions(intent.timeConstraint(), intent.sizeConstraint());
    baseOpts.setSearchMethod(SearchMethod::Indexed);

    // Determine which search paths to enable based on user intent
    const bool enableFileName = (effectiveTarget == SearchTarget::All
                              || effectiveTarget == SearchTarget::FileNameOnly);
    const bool enableContent = (effectiveTarget == SearchTarget::All
                             || effectiveTarget == SearchTarget::ContentOnly);
    const bool enableOcr = enableContent;   // OCR is a content search path

    // --- File name search ---
    if (enableFileName) {
        SearchOptions opts = baseOpts;
        FileNameOptionsAPI fnameApi(opts);
        fnameApi.setEntryKind(entryKind);

        if (!intent.fileExtensions().isEmpty()) {
            fnameApi.setFileExtensions(intent.fileExtensions());
        }

        if (intent.keywords().size() == 1) {
            plan.fileNameQuery = SearchFactory::createQuery(intent.keywords().first());
        } else if (intent.keywords().size() > 1) {
            plan.fileNameQuery = SearchFactory::createQuery(intent.keywords(), SearchQuery::Type::Boolean);
        } else {
            // 无关键字时的兜底 —— 必须区分是否有 fileExtensions，避免走错 indexedstrategy 分支：
            // - 有 fileExtensions（"今天的图片"、"下载的pdf"）：保持空 Simple query，让
            //   determineSearchType 走 Combined 分支，由 extQuery 作为主查询条件
            // - 无 fileExtensions（"桌面的文件"、"下载的隐藏文件"、"下载的文件"）：用
            //   wildcard "*" 匹配所有文件名，让 pathPrefixQuery / hiddenOnlyQuery 作为
            //   真正的过滤器（Wildcard 分支不会被 Combined 误导走 NGram）
            if (!intent.fileExtensions().isEmpty()) {
                plan.fileNameQuery = SearchFactory::createQuery("");
            } else {
                plan.fileNameQuery = SearchFactory::createQuery(QStringLiteral("*"),
                        SearchQuery::Type::Wildcard);
            }
        }

        plan.fileNameOptions = opts;
    }

    // --- Content search (when keywords available and content target enabled) ---
    if (enableContent) {
        const bool hasKeywords = !intent.keywords().isEmpty();
        bool contentEnabled = hasKeywords;

        // Check if content index is available
        if (contentEnabled && !Global::isContentIndexAvailable()) {
            contentEnabled = false;
        }

        if (contentEnabled) {
            // Check minimum keyword length
            const int minLen = Global::kMinContentSearchKeywordLength;
            bool hasValidKeyword = false;
            for (const QString &kw : intent.keywords()) {
                if (kw.length() >= minLen) {
                    hasValidKeyword = true;
                    break;
                }
            }
            if (!hasValidKeyword) {
                contentEnabled = false;
            }
        }

        if (contentEnabled) {
            SearchOptions opts = baseOpts;
            ContentOptionsAPI contentApi(opts);

            // Enable filename-content mixed AND search
            contentApi.setFilenameContentMixedAndSearchEnabled(true);

            // Pass file extension filter to content search
            if (!intent.fileExtensions().isEmpty()) {
                contentApi.setFileExtensions(intent.fileExtensions());
            }

            if (intent.keywords().size() == 1) {
                plan.contentQuery = SearchFactory::createQuery(intent.keywords().first());
            } else if (intent.keywords().size() > 1) {
                plan.contentQuery = SearchFactory::createQuery(intent.keywords(), SearchQuery::Type::Boolean);
            }

            plan.contentOptions = opts;
        }
    }

    // --- OCR search (when keywords available and content target enabled) ---
    if (enableOcr) {
        const bool hasKeywords = !intent.keywords().isEmpty();
        bool ocrEnabled = hasKeywords;

        if (ocrEnabled && !Global::isOcrTextIndexAvailable()) {
            ocrEnabled = false;
        }

        if (ocrEnabled) {
            SearchOptions opts = baseOpts;
            OcrTextOptionsAPI ocrApi(opts);

            // Enable filename-OCR content mixed AND search
            ocrApi.setFilenameOcrContentMixedAndSearchEnabled(true);

            // Pass file extension filter to OCR search
            if (!intent.fileExtensions().isEmpty()) {
                ocrApi.setFileExtensions(intent.fileExtensions());
            }

            if (intent.keywords().size() == 1) {
                plan.ocrQuery = SearchFactory::createQuery(intent.keywords().first());
            } else if (intent.keywords().size() > 1) {
                plan.ocrQuery = SearchFactory::createQuery(intent.keywords(), SearchQuery::Type::Boolean);
            }

            plan.ocrOptions = opts;
        }
    }

    return plan;
}

TimeRangeFilter SemanticQueryBuilder::buildTimeRangeFilter(const TimeConstraint &tc) const
{
    TimeRangeFilter filter;

    if (!tc.isValid()) {
        return filter;
    }

    switch (tc.kind()) {
    case TimeConstraintKind::Preset:
        switch (tc.preset()) {
        case TimePreset::Today:
            filter.setToday();
            break;
        case TimePreset::Yesterday:
            filter.setYesterday();
            break;
        case TimePreset::DayBeforeYesterday: {
            const QDate today = QDate::currentDate();
            const QDate dayBefore = today.addDays(-2);
            filter.setRange(QDateTime(dayBefore, QTime(0, 0, 0)),
                            QDateTime(dayBefore, QTime(23, 59, 59)));
            break;
        }
        case TimePreset::ThisWeek:
            filter.setThisWeek();
            break;
        case TimePreset::LastWeek:
            filter.setLastWeek();
            break;
        case TimePreset::ThisMonth:
            filter.setThisMonth();
            break;
        case TimePreset::LastMonth:
            filter.setLastMonth();
            break;
        case TimePreset::ThisYear:
            filter.setThisYear();
            break;
        case TimePreset::LastYear:
            filter.setLastYear();
            break;
        }
        break;
    case TimeConstraintKind::Relative:
        filter.setRange(tc.customStart(), tc.customEnd());
        break;
    case TimeConstraintKind::Custom:
        filter.setRange(tc.customStart(), tc.customEnd());
        break;
    case TimeConstraintKind::None:
        break;
    }

    // Set time field on the filter
    switch (tc.timeField()) {
    case TimeField::BirthTime:
    case TimeField::ModifyTime:
    case TimeField::AccessTime:
    case TimeField::BirthOrModify:
    case TimeField::Both:
        filter.setTimeField(tc.timeField());
        break;
    case TimeField::Unspecified:
        // No specific time field requested → keep legacy birth/modify union;
        // access time is only searched when explicitly requested.
        filter.setTimeField(TimeField::BirthOrModify);
        break;
    }

    return filter;
}

SizeRangeFilter SemanticQueryBuilder::buildSizeRangeFilter(const SizeConstraint &sc) const
{
    SizeRangeFilter filter;
    if (!sc.isValid()) {
        return filter;
    }
    filter.setMin(sc.minSize());
    filter.setMax(sc.maxSize());
    filter.setIncludeLower(sc.includeLower());
    filter.setIncludeUpper(sc.includeUpper());
    return filter;
}

SearchOptions SemanticQueryBuilder::buildBaseOptions(const TimeConstraint &tc, const SizeConstraint &sc) const
{
    SearchOptions opts;
    const TimeRangeFilter timeFilter = buildTimeRangeFilter(tc);
    if (timeFilter.isValid()) {
        opts.setTimeRangeFilter(timeFilter);
    }
    const SizeRangeFilter sizeFilter = buildSizeRangeFilter(sc);
    if (sizeFilter.isValid()) {
        opts.setSizeRangeFilter(sizeFilter);
    }
    return opts;
}

DFM_SEARCH_END_NS
