// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDateTime>
#include <QFile>
#include <QString>

namespace dfmsearchtest {

inline bool createFileWithSize(const QString &path, qint64 size)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }

    if (size > 0) {
        file.write(QByteArray(static_cast<int>(size), 'a'));
    }

    file.close();
    return true;
}

inline bool setFileTimes(const QString &path, const QDateTime &modifyTime, const QDateTime &accessTime)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite)) {
        return false;
    }

    bool ok = true;
    if (modifyTime.isValid()) {
        ok = file.setFileTime(modifyTime, QFileDevice::FileModificationTime) && ok;
    }
    if (accessTime.isValid()) {
        ok = file.setFileTime(accessTime, QFileDevice::FileAccessTime) && ok;
    }
    file.close();
    return ok;
}

}   // namespace dfmsearchtest
