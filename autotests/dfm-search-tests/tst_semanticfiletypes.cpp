// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>

#include <dfm-search/semanticfiletypes.h>

#include "semantic/ruleconfigloader.h"

using namespace DFMSEARCH;

namespace {

QString sourceRulesDir()
{
    QString base = QString::fromUtf8(TEST_SOURCE_DIR);
    if (base.isEmpty()) {
        base = QCoreApplication::applicationDirPath() + "/../../..";
    }
    return base + "/src/dfm-search/dfm-search-lib/semantic/rules/zh_CN";
}

bool sourceRulesAvailable()
{
    const QString dir = sourceRulesDir();
    return QDir(dir).exists()
            && !QDir(dir).entryList({ "*.json" }, QDir::Files).isEmpty();
}

}   // namespace

class tst_SemanticFileTypes : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void exposesExistingFileTypeRuleMetadata();

private:
    QString m_tempConfigRoot;
    QByteArray m_oldXdgConfigHome;
    bool m_hadXdgConfigHome = false;
};

void tst_SemanticFileTypes::initTestCase()
{
    if (!sourceRulesAvailable()) {
        QSKIP("Rule files not found in source tree, skipping SemanticFileTypes tests");
    }

    // Point the user rules directory at a temporary copy of the source-tree
    // rules so the public API does not depend on dfm-search being installed.
    m_tempConfigRoot = QDir::temp().filePath(
            "tst_semanticfiletypes_" + QString::number(QDateTime::currentMSecsSinceEpoch()));
    const QString targetDir =
            m_tempConfigRoot + "/deepin/dfm-search/semantic/rules/zh_CN";
    QVERIFY(QDir().mkpath(targetDir));

    const QDir srcDir(sourceRulesDir());
    const QStringList ruleFiles = srcDir.entryList({ "*.json" }, QDir::Files);
    QVERIFY(!ruleFiles.isEmpty());
    for (const QString &filename : ruleFiles) {
        const QString dst = targetDir + "/" + filename;
        QVERIFY2(QFile::copy(srcDir.filePath(filename), dst),
                 qUtf8Printable("Failed to copy rule file: " + filename));
    }

    m_hadXdgConfigHome = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
    m_oldXdgConfigHome = qgetenv("XDG_CONFIG_HOME");
    qputenv("XDG_CONFIG_HOME", m_tempConfigRoot.toUtf8());

    QCOMPARE(RuleConfigLoader::userRulesDir(),
             m_tempConfigRoot + "/deepin/dfm-search/semantic/rules");
}

void tst_SemanticFileTypes::cleanupTestCase()
{
    if (m_hadXdgConfigHome)
        qputenv("XDG_CONFIG_HOME", m_oldXdgConfigHome);
    else
        qunsetenv("XDG_CONFIG_HOME");

    if (!m_tempConfigRoot.isEmpty())
        QDir(m_tempConfigRoot).removeRecursively();
}

void tst_SemanticFileTypes::exposesExistingFileTypeRuleMetadata()
{
    const QStringList ids = SemanticFileTypes::ruleIds();
    QVERIFY(ids.contains(QStringLiteral("filetype_word")));
    QVERIFY(ids.contains(QStringLiteral("filetype_pdf")));
    QVERIFY(ids.contains(QStringLiteral("filetype_image")));

    const QStringList wordExtensions =
            SemanticFileTypes::extensionsForRule(QStringLiteral("filetype_word"));
    QVERIFY(wordExtensions.contains(QStringLiteral("doc")));
    QVERIFY(wordExtensions.contains(QStringLiteral("docx")));
    QVERIFY(SemanticFileTypes::extensionsForRule(QStringLiteral("no_such_rule")).isEmpty());
}

QObject *create_tst_SemanticFileTypes()
{
    return new tst_SemanticFileTypes();
}

#include "tst_semanticfiletypes.moc"
