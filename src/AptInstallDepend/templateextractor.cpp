// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "templateextractor.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QStringList>

#include <archive.h>
#include <archive_entry.h>

namespace {

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

bool normalizeTopLevelName(const char *rawName, QByteArray *name)
{
    if (!rawName)
        return false;

    QByteArray path(rawName);
    if (path.isEmpty() || path.startsWith('/'))
        return false;

    if (path.startsWith("./"))
        path.remove(0, 2);

    if (path == "." || path.isEmpty()) {
        name->clear();
        return true;
    }

    if (path == ".." || path.contains('/'))
        return false;

    *name = path;
    return true;
}

QString archiveError(const struct archive *ar, const QString &fallback)
{
    const char *message = archive_error_string(const_cast<struct archive *>(ar));
    return message ? QString::fromLocal8Bit(message) : fallback;
}

class ArchiveReader
{
public:
    ArchiveReader()
        : m_archive(archive_read_new())
    {
    }

    ~ArchiveReader()
    {
        if (m_archive)
            archive_read_free(m_archive);
    }

    ArchiveReader(const ArchiveReader &) = delete;
    ArchiveReader &operator=(const ArchiveReader &) = delete;

    struct archive *get() const { return m_archive; }

private:
    struct archive *m_archive;
};

}  // namespace

bool TemplateExtractor::extractDescriptionsFromDeb(const QString &debPath,
                                                   QStringList *descriptions,
                                                   QString *error)
{
    if (!descriptions) {
        setError(error, QStringLiteral("Invalid descriptions output"));
        return false;
    }

    QByteArray tarData;
    if (!runDpkgDebCtrlTarfile(debPath, &tarData, error))
        return false;

    QByteArray templates;
    if (!readTemplatesFromControlTar(tarData, &templates, error))
        return false;

    *descriptions = extractDescriptions(templates);
    return true;
}

QStringList TemplateExtractor::extractDescriptions(const QByteArray &templates)
{
    static const QString kDescriptionPrefix = QStringLiteral("Description: ");

    QStringList result;
    QBuffer buffer;
    buffer.setData(templates);
    if (!buffer.open(QIODevice::ReadOnly | QIODevice::Text))
        return result;

    while (!buffer.atEnd()) {
        const QString line = QString::fromUtf8(buffer.readLine());
        if (!line.startsWith(kDescriptionPrefix))
            continue;
        QString str = line.mid(kDescriptionPrefix.size());
        str.remove(QChar('\n'), Qt::CaseInsensitive);
        result << str;
    }
    return result;
}

bool TemplateExtractor::readTemplatesFromControlTar(const QByteArray &tarData,
                                                    QByteArray *templates,
                                                    QString *error)
{
    if (!templates) {
        setError(error, QStringLiteral("Invalid templates output"));
        return false;
    }

    if (tarData.size() > kMaxControlTarBytes) {
        setError(error, QStringLiteral("Control archive exceeds size limit"));
        return false;
    }

    ArchiveReader reader;
    struct archive *ar = reader.get();
    if (!ar) {
        setError(error, QStringLiteral("Failed to allocate archive reader"));
        return false;
    }

    if (archive_read_support_format_tar(ar) != ARCHIVE_OK) {
        setError(error, archiveError(ar, QStringLiteral("Failed to initialize tar reader")));
        return false;
    }

    if (archive_read_open_memory(ar, tarData.constData(), static_cast<size_t>(tarData.size())) != ARCHIVE_OK) {
        setError(error, archiveError(ar, QStringLiteral("Failed to open control archive")));
        return false;
    }

    bool ok = true;
    bool found = false;
    QByteArray content;
    struct archive_entry *entry = nullptr;

    auto fail = [&](const QString &message) {
        setError(error, message);
        ok = false;
    };

    while (ok) {
        const int ret = archive_read_next_header(ar, &entry);
        if (ret == ARCHIVE_EOF)
            break;
        if (ret != ARCHIVE_OK) {
            fail(archiveError(ar, QStringLiteral("Invalid control archive header")));
            break;
        }

        QByteArray name;
        if (!normalizeTopLevelName(archive_entry_pathname(entry), &name)) {
            fail(QStringLiteral("Unsupported pathname in control archive"));
            break;
        }

        const mode_t type = archive_entry_filetype(entry);
        if (name.isEmpty()) {
            if (type != AE_IFDIR) {
                fail(QStringLiteral("Unsupported root entry in control archive"));
                break;
            }
            if (archive_read_data_skip(ar) != ARCHIVE_OK) {
                fail(archiveError(ar, QStringLiteral("Failed to skip control archive directory")));
                break;
            }
            continue;
        }

        if (type != AE_IFREG || archive_entry_symlink(entry) || archive_entry_hardlink(entry)) {
            fail(QStringLiteral("Unsupported entry type in control archive: %1")
                     .arg(QString::fromLatin1(name)));
            break;
        }

        if (name == "templates") {
            if (found) {
                fail(QStringLiteral("Duplicate templates entry in control archive"));
                break;
            }

            const la_int64_t size = archive_entry_size(entry);
            if (size < 0 || size > kMaxTemplatesBytes) {
                fail(QStringLiteral("Templates entry exceeds size limit"));
                break;
            }

            content.clear();
            content.reserve(static_cast<int>(size));

            char buffer[8192];
            while (true) {
                const la_ssize_t bytes = archive_read_data(ar, buffer, sizeof(buffer));
                if (bytes < 0) {
                    fail(archiveError(ar, QStringLiteral("Failed to read templates entry")));
                    break;
                }
                if (bytes == 0)
                    break;
                if (content.size() + bytes > kMaxTemplatesBytes) {
                    fail(QStringLiteral("Templates entry exceeds size limit"));
                    break;
                }
                content.append(buffer, static_cast<int>(bytes));
            }
            if (!ok)
                break;

            if (content.size() != size) {
                fail(QStringLiteral("Templates entry size mismatch"));
                break;
            }
            found = true;
        } else if (archive_read_data_skip(ar) != ARCHIVE_OK) {
            fail(archiveError(ar, QStringLiteral("Failed to skip control archive entry")));
            break;
        }
    }

    if (!ok)
        return false;

    if (!found) {
        setError(error, QStringLiteral("Top-level templates file not found"));
        return false;
    }

    *templates = content;
    return true;
}

bool TemplateExtractor::runDpkgDebCtrlTarfile(const QString &debPath,
                                              QByteArray *tarData,
                                              QString *error)
{
    const QFileInfo info(debPath);
    if (!info.exists() || !info.isFile()) {
        setError(error, QStringLiteral("Deb package does not exist or is not a regular file"));
        return false;
    }

    QProcess process;
    process.setProcessChannelMode(QProcess::ForwardedErrorChannel);

    const QStringList args{QStringLiteral("--ctrl-tarfile"),
                           QStringLiteral("--"),
                           info.absoluteFilePath()};

    QElapsedTimer timer;
    timer.start();

    process.start(QStringLiteral("dpkg-deb"), args);
    if (!process.waitForStarted(kProcessTimeoutMs)) {
        process.kill();
        process.waitForFinished(1000);
        setError(error, QStringLiteral("Failed to start dpkg-deb: %1").arg(process.errorString()));
        return false;
    }

    QByteArray data;
    auto drainOutput = [&]() -> bool {
        const QByteArray chunk = process.readAllStandardOutput();
        if (chunk.isEmpty())
            return true;
        if (data.size() + chunk.size() > kMaxControlTarBytes) {
            setError(error, QStringLiteral("Control archive output exceeds size limit"));
            return false;
        }
        data.append(chunk);
        return true;
    };

    while (process.state() != QProcess::NotRunning) {
        if (timer.elapsed() >= kProcessTimeoutMs) {
            process.kill();
            process.waitForFinished(1000);
            setError(error, QStringLiteral("dpkg-deb timed out"));
            return false;
        }

        const qint64 remaining = kProcessTimeoutMs - timer.elapsed();
        const int waitMs = static_cast<int>(qMin<qint64>(remaining, 100));
        process.waitForReadyRead(qMax(waitMs, 1));

        if (!drainOutput()) {
            process.kill();
            process.waitForFinished(1000);
            return false;
        }
    }

    if (!drainOutput())
        return false;

    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        setError(error, QStringLiteral("dpkg-deb exited with code %1").arg(process.exitCode()));
        return false;
    }

    if (data.isEmpty()) {
        setError(error, QStringLiteral("dpkg-deb produced empty control archive"));
        return false;
    }

    *tarData = data;
    return true;
}