// SPDX-FileCopyrightText: 2022-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef INSTALLDEBTHREAD_H
#define INSTALLDEBTHREAD_H

#include <QThread>
#include <QProcess>
#include <QFile>
#include <QCommandLineParser>
#include <QStringList>

#include "kprocess.h"

class InstallDebThread : public QThread
{
    Q_OBJECT

public:
    enum Command {
        Install = 1 << 1,  // common process
        Remove = 1 << 2,

        InstallWine = 1 << 3,
        InstallConfig = 1 << 4,  // DebConf install

        Compatible = 1 << 5,   // compatible mode
        Immutable = 1 << 6,    // immutable system
        LinglongUab = 1 << 7,  // linglong app(lingyaps)

        AppCheck = 1 << 8,  // compatible appcheck
        Reinstall = 1 << 9,  // reinstall same version installed package
    };
    Q_DECLARE_FLAGS(Commands, Command)
    Q_FLAG(Commands)

    InstallDebThread();
    virtual ~InstallDebThread();

    void setParam(const QStringList &arguments);
    bool getDescription(const QString &debPath);

    void run();

    inline int retFlag() const { return m_resultFlag; }

public slots:
    void onFinished(int num, QProcess::ExitStatus exitStatus);
    void onReadoutput();

private:
    void installWine();
    void installConfig();
    void compatibleProcess();
    void immutableProcess();
    void uabProcessCli();
    bool readTemplatesOrAbort(const QString &debPath);

    QCommandLineParser m_parser;
    Commands m_cmds;
    QString m_rootfs;  // for comaptible mode : select rootfs
    QString m_user;

    KProcess *m_proc;
    QStringList m_listParam;
    QStringList m_listDescribeData;
    int m_resultFlag = -1;
};
#endif  // INSTALLDEBTHREAD_H
