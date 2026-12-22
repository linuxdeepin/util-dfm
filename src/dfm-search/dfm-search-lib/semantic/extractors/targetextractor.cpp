// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "targetextractor.h"

#include "semantic/semanticruleengine.h"

#include <algorithm>

DFM_SEARCH_BEGIN_NS

namespace {

struct TargetMatch
{
    QRegularExpressionMatch match;
    QString ruleId;
};

bool isContainedInSpans(int start, int end, const QList<MatchSpan> &spans)
{
    for (const MatchSpan &span : spans) {
        if (start >= span.start() && end <= span.end()) {
            return true;
        }
    }
    return false;
}

}   // namespace

TargetExtractor::TargetExtractor(SemanticRuleEngine *engine)
    : m_engine(engine)
{
}

TargetExtractor::~TargetExtractor() = default;

void TargetExtractor::extract(const QString &input, ParsedIntent &intent)
{
    if (!m_engine->hasGroup("target")) {
        return;
    }

    QStringList ruleIds;
    const QList<QRegularExpressionMatch> matches = m_engine->matchAll("target", input, &ruleIds);

    QList<TargetMatch> candidates;
    candidates.reserve(matches.size());
    for (int i = 0; i < matches.size(); ++i) {
        candidates.append({ matches[i], ruleIds[i] });
    }

    // Prefer the longest match at each position: "文件夹" and "文件名" both
    // contain the generic "文件" pattern and must not be swallowed by it.
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const TargetMatch &a, const TargetMatch &b) {
                         const int lengthA = a.match.capturedEnd() - a.match.capturedStart();
                         const int lengthB = b.match.capturedEnd() - b.match.capturedStart();
                         if (lengthA != lengthB) {
                             return lengthA > lengthB;
                         }
                         return a.match.capturedStart() < b.match.capturedStart();
                     });

    const QList<MatchSpan> priorSpans = intent.consumedSpans();
    QList<MatchSpan> targetSpans;
    bool folderMatched = false;
    bool fileMatched = false;

    for (const TargetMatch &candidate : candidates) {
        const QRegularExpressionMatch &match = candidate.match;
        const int start = match.capturedStart();
        const int end = match.capturedEnd();

        // Drop contained lower-priority target matches ("文件" inside
        // "文件夹" / "文件名"). The longest target match wins the span.
        if (isContainedInSpans(start, end, targetSpans)) {
            continue;
        }

        MatchSpan span;
        span.setStart(start);
        span.setEnd(end);
        span.setRuleId(candidate.ruleId);
        intent.consumedSpans().append(span);
        targetSpans.append(span);

        const bool containedInPrior = isContainedInSpans(start, end, priorSpans);
        if (candidate.ruleId == QLatin1String("target_folder")) {
            // A folder noun inside an already-consumed phrase (e.g. "视频目录")
            // belongs to that phrase, not to the result entry kind filter.
            if (!containedInPrior) {
                folderMatched = true;
            }
        } else if (candidate.ruleId == QLatin1String("target_file_generic")) {
            // Keep FilesOnly even when the phrase is shared with another
            // extractor ("大文件", "隐藏文件"): those still ask for files.
            fileMatched = true;
        }
    }

    if (folderMatched) {
        intent.setEntryKind(SearchEntryKind::DirectoriesOnly);
    } else if (fileMatched) {
        intent.setEntryKind(SearchEntryKind::FilesOnly);
    }
}

QString TargetExtractor::name() const
{
    return QStringLiteral("target");
}

DFM_SEARCH_END_NS
