// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include "templateextractor.h"

#include <archive.h>
#include <archive_entry.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>

namespace {

struct TestTarEntry
{
    enum Type {
        Regular,
        Directory,
        Symlink,
        Hardlink,
        Fifo,
    };

    QByteArray path;
    Type type = Regular;
    QByteArray data;
    QByteArray link;
};

QByteArray buildTar(const QList<TestTarEntry> &entries)
{
    qint64 dataSize = 0;
    for (const TestTarEntry &entry : entries)
        dataSize += entry.data.size();

    const int capacity = static_cast<int>(dataSize + 65536 + entries.size() * 1024);
    QByteArray buffer;
    buffer.resize(capacity);
    size_t used = 0;

    struct archive *ar = archive_write_new();
    if (!ar)
        return {};

    archive_write_set_format_ustar(ar);
    if (archive_write_open_memory(ar, buffer.data(), static_cast<size_t>(buffer.size()), &used) != ARCHIVE_OK) {
        archive_write_free(ar);
        return {};
    }

    bool failed = false;
    for (const TestTarEntry &entry : entries) {
        struct archive_entry *archiveEntry = archive_entry_new();
        archive_entry_set_pathname(archiveEntry, entry.path.constData());
        archive_entry_set_mtime(archiveEntry, 0, 0);

        switch (entry.type) {
        case TestTarEntry::Regular:
            archive_entry_set_filetype(archiveEntry, AE_IFREG);
            archive_entry_set_perm(archiveEntry, 0644);
            archive_entry_set_size(archiveEntry, entry.data.size());
            break;
        case TestTarEntry::Directory:
            archive_entry_set_filetype(archiveEntry, AE_IFDIR);
            archive_entry_set_perm(archiveEntry, 0755);
            archive_entry_set_size(archiveEntry, 0);
            break;
        case TestTarEntry::Symlink:
            archive_entry_set_filetype(archiveEntry, AE_IFLNK);
            archive_entry_set_perm(archiveEntry, 0777);
            archive_entry_set_symlink(archiveEntry, entry.link.constData());
            archive_entry_set_size(archiveEntry, 0);
            break;
        case TestTarEntry::Hardlink:
            archive_entry_set_filetype(archiveEntry, AE_IFREG);
            archive_entry_set_perm(archiveEntry, 0644);
            archive_entry_set_hardlink(archiveEntry, entry.link.constData());
            archive_entry_set_size(archiveEntry, 0);
            break;
        case TestTarEntry::Fifo:
            archive_entry_set_filetype(archiveEntry, AE_IFIFO);
            archive_entry_set_perm(archiveEntry, 0644);
            archive_entry_set_size(archiveEntry, 0);
            break;
        }

        if (archive_write_header(ar, archiveEntry) != ARCHIVE_OK) {
            archive_entry_free(archiveEntry);
            failed = true;
            break;
        }
        if (entry.type == TestTarEntry::Regular && !entry.data.isEmpty()
            && archive_write_data(ar, entry.data.constData(), static_cast<size_t>(entry.data.size())) < 0) {
            archive_entry_free(archiveEntry);
            failed = true;
            break;
        }
        archive_write_finish_entry(ar);
        archive_entry_free(archiveEntry);
    }

    archive_write_close(ar);
    archive_write_free(ar);
    if (failed)
        return {};

    buffer.resize(static_cast<int>(used));
    return buffer;
}

QByteArray debTemplates()
{
    return QByteArray("Template: demo/feature\n"
                      "Type: boolean\n"
                      "Default: false\n"
                      "Description: Enable demo feature?\n"
                      " More details.\n");
}

bool buildTestDeb(const QString &debPath)
{
    QTemporaryDir root;
    if (!root.isValid())
        return false;
    if (!QDir(root.path()).mkpath(QStringLiteral("DEBIAN")))
        return false;

    QFile control(root.filePath(QStringLiteral("DEBIAN/control")));
    if (!control.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    control.write("Package: demo\nVersion: 1.0\nArchitecture: all\nMaintainer: Test <test@example.com>\n"
                  "Description: demo\n");
    control.close();

    QFile templates(root.filePath(QStringLiteral("DEBIAN/templates")));
    if (!templates.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    templates.write(debTemplates());
    templates.close();

    QProcess build;
    build.start(QStringLiteral("dpkg-deb"),
                {QStringLiteral("--build"),
                 QStringLiteral("--root-owner-group"),
                 root.path(),
                 debPath});
    if (!build.waitForFinished(10000))
        return false;
    return build.exitStatus() == QProcess::NormalExit && build.exitCode() == 0;
}

}  // namespace

TEST(TemplateExtractor_Test, TemplateExtractor_UT_ExtractsTopLevelTemplatesAndDescriptions)
{
    const QList<TestTarEntry> entries{
        {"./", TestTarEntry::Directory, {}, {}},
        {"./control", TestTarEntry::Regular, QByteArray("Package: demo\nVersion: 1.0\n"), {}},
        {"./templates", TestTarEntry::Regular, debTemplates(), {}},
        {"postinst", TestTarEntry::Regular, QByteArray("#!/bin/sh\n"), {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    ASSERT_TRUE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error)) << qPrintable(error);
    EXPECT_EQ(debTemplates(), templates);

    const QStringList descriptions = TemplateExtractor::extractDescriptions(templates);
    ASSERT_EQ(1, descriptions.size());
    EXPECT_EQ(QStringLiteral("Enable demo feature?"), descriptions.first());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_IgnoresExtendedDescriptionField)
{
    const QByteArray templates("Template: demo/feature\n"
                               "Type: string\n"
                               "Extended-Description: Not a Description field?\n"
                               "Description: Real question?\n");
    const QStringList descriptions = TemplateExtractor::extractDescriptions(templates);
    ASSERT_EQ(1, descriptions.size());
    EXPECT_EQ(QStringLiteral("Real question?"), descriptions.first());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsSymlinkTemplatesEntry)
{
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
        {"templates", TestTarEntry::Symlink, {}, QByteArray("/etc/passwd")},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsHardlinkTemplatesEntry)
{
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
        {"templates", TestTarEntry::Hardlink, {}, QByteArray("control")},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsFifoEntry)
{
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
        {"templates", TestTarEntry::Regular, debTemplates(), {}},
        {"fifo", TestTarEntry::Fifo, {}, {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsSubpathTemplatesEntry)
{
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
        {"templates", TestTarEntry::Regular, debTemplates(), {}},
        {"x/templates", TestTarEntry::Regular, QByteArray("attacker content\n"), {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsArchiveWithOnlySubpathTemplates)
{
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
        {"x/templates", TestTarEntry::Regular, QByteArray("attacker content\n"), {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsMissingTemplatesEntry)
{
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsDuplicateTemplatesEntry)
{
    const QList<TestTarEntry> entries{
        {"./control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
        {"./templates", TestTarEntry::Regular, debTemplates(), {}},
        {"templates", TestTarEntry::Regular, debTemplates(), {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsTruncatedControlTar)
{
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\nVersion: 1.0\n"), {}},
        {"templates", TestTarEntry::Regular, debTemplates(), {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_GT(tar.size(), 1024);

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar.left(tar.size() / 2), &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsOversizedControlTar)
{
    QByteArray tar(static_cast<int>(TemplateExtractor::kMaxControlTarBytes + 1), 'x');
    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsOversizedTemplatesEntry)
{
    QByteArray big(static_cast<int>(TemplateExtractor::kMaxTemplatesBytes + 1), 'a');
    const QList<TestTarEntry> entries{
        {"control", TestTarEntry::Regular, QByteArray("Package: demo\n"), {}},
        {"templates", TestTarEntry::Regular, big, {}},
    };
    const QByteArray tar = buildTar(entries);
    ASSERT_FALSE(tar.isEmpty());

    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(tar, &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsMalformedTar)
{
    QByteArray templates;
    QString error;
    EXPECT_FALSE(TemplateExtractor::readTemplatesFromControlTar(QByteArray("not a tar archive"), &templates, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_ExtractsDescriptionsFromDebWithoutFixedTemporaryPath)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const QString debPath = root.filePath(QStringLiteral("demo.deb"));
    ASSERT_TRUE(buildTestDeb(debPath));

    const QString fixedPath = QStringLiteral("/tmp/DEBIAN_TMP");
    const bool existedBefore = QFileInfo::exists(fixedPath);

    QStringList descriptions;
    QString error;
    ASSERT_TRUE(TemplateExtractor::extractDescriptionsFromDeb(debPath, &descriptions, &error))
            << qPrintable(error);
    ASSERT_EQ(1, descriptions.size());
    EXPECT_EQ(QStringLiteral("Enable demo feature?"), descriptions.first());
    EXPECT_EQ(existedBefore, QFileInfo::exists(fixedPath));
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_ExtractsDescriptionsFromDebWithSpecialCharacterPath)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    const QString debPath = root.filePath(QStringLiteral("demo space & ; | ` .deb"));
    ASSERT_TRUE(buildTestDeb(debPath));

    QStringList descriptions;
    QString error;
    ASSERT_TRUE(TemplateExtractor::extractDescriptionsFromDeb(debPath, &descriptions, &error))
            << qPrintable(error);
    ASSERT_EQ(1, descriptions.size());
    EXPECT_EQ(QStringLiteral("Enable demo feature?"), descriptions.first());
}

TEST(TemplateExtractor_Test, TemplateExtractor_UT_RejectsMissingDebFile)
{
    QStringList descriptions;
    QString error;
    EXPECT_FALSE(TemplateExtractor::extractDescriptionsFromDeb(QStringLiteral("/tmp/not-exist-demo.deb"),
                                                               &descriptions,
                                                               &error));
    EXPECT_FALSE(error.isEmpty());
}