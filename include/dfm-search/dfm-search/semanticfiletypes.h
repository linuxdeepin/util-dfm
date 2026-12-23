// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SEMANTICFILETYPES_H
#define SEMANTICFILETYPES_H

#include <QString>
#include <QStringList>

#include <dfm-search/dsearch_global.h>

DFM_SEARCH_BEGIN_NS

/**
 * @brief Public read-only access to the semantic file type rule metadata
 * already loaded by dfm-search.
 *
 * This namespace only exposes existing rule data (rule ID and its extensions);
 * it does not change parsing or search behavior. Callers own the mapping from
 * these rule IDs to their own UI categories.
 *
 * Rule metadata is loaded from disk once on the first call and cached for the
 * lifetime of the process. Changes to rule files made afterwards (including
 * user overrides) are not reflected by this API.
 */
namespace SemanticFileTypes {

/**
 * @brief Enabled semantic file type rule IDs.
 */
QStringList ruleIds();

/**
 * @brief Extensions configured for a semantic file type rule ID.
 * @return Extensions, or empty when the rule ID is unknown/disabled.
 */
QStringList extensionsForRule(const QString &ruleId);

}   // namespace SemanticFileTypes

DFM_SEARCH_END_NS

#endif   // SEMANTICFILETYPES_H
