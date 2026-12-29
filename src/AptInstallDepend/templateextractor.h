// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TEMPLATEEXTRACTOR_H
#define TEMPLATEEXTRACTOR_H

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QtGlobal>

class TemplateExtractor
{
public:
    static constexpr qint64 kMaxControlTarBytes = 16 * 1024 * 1024;
    static constexpr qint64 kMaxTemplatesBytes = 4 * 1024 * 1024;
    static constexpr int kProcessTimeoutMs = 30000;

    static bool extractDescriptionsFromDeb(const QString &debPath,
                                           QStringList *descriptions,
                                           QString *error);
    static QStringList extractDescriptions(const QByteArray &templates);
    static bool readTemplatesFromControlTar(const QByteArray &tarData,
                                            QByteArray *templates,
                                            QString *error);

private:
    static bool runDpkgDebCtrlTarfile(const QString &debPath,
                                      QByteArray *tarData,
                                      QString *error);
};

#endif  // TEMPLATEEXTRACTOR_H