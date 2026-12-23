// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <dfm-search/semanticfiletypes.h>

#include "semanticruleengine.h"

#include <QHash>

DFM_SEARCH_BEGIN_NS

namespace {

const QHash<QString, QStringList> &cachedRuleExtensions()
{
    static const QHash<QString, QStringList> map = []() {
        QHash<QString, QStringList> result;
        SemanticRuleEngine engine;
        if (!engine.loadRules())
            return result;

        for (const QString &ruleId : engine.enabledRuleIds(QStringLiteral("filetype"))) {
            const QVariantMap metadata = engine.ruleMetadata(QStringLiteral("filetype"), ruleId);
            const QStringList extensions = metadata.value(QStringLiteral("extensions")).toStringList();
            if (!ruleId.isEmpty() && !extensions.isEmpty())
                result.insert(ruleId, extensions);
        }
        return result;
    }();
    return map;
}

}   // namespace

namespace SemanticFileTypes {

QStringList ruleIds()
{
    QStringList ids = cachedRuleExtensions().keys();
    ids.sort();
    return ids;
}

QStringList extensionsForRule(const QString &ruleId)
{
    return cachedRuleExtensions().value(ruleId);
}

}   // namespace SemanticFileTypes

DFM_SEARCH_END_NS
