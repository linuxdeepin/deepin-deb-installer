// SPDX-FileCopyrightText: 2022-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "installDebThread.h"
#include "templateextractor.h"

#include <QDebug>
#include <QFileInfo>
#include <QVersionNumber>

static const QString kParamInstallWine = "install_wine";
static const QString kParamInstallConfig = "install_config";
static const QString kParamInstallComaptible = "install_compatible";
static const QString kParamInstallImmutable = "install_immutable";
static const QString kParamInstallUab = "uab";
static const QString kParamReinstall = "reinstall";

static const QString kAptBin = "apt";
static const QString kInstall = "install";
static const QString kRemove = "remove";

// for compatible mode
static const QString kCompatibleBin = "deepin-compatible-ctl";
static const QString kCompCheck = "check";
static const QString kCompApp = "app";
static const QString kCompRootfs = "rootfs";
static const QString kCompRootfsName = "--name";
static const QString kCompJsonFormat = "--json";
// current user(non root)
static const QString kCompUser = "user";

// for disable DebConf
static const QString kDebConfEnv = "DEBIAN_FRONTEND";
static const QString kDebConfDisable = "noninteractive";

InstallDebThread::InstallDebThread()
{
    qDebug() << "Initializing InstallDebThread";
    m_proc = new KProcess;

    // Note: 目前 deepin-deb-installer 使用 KPty 捕获所有通道进行设置，因此旧版的
    // installDebThread 手动捕获输入流程不再响应。
    // 修改输入模式为响应主进程输入，而不是手动管理。
    m_proc->setInputChannelMode(QProcess::ForwardedInputChannel);

    connect(m_proc, SIGNAL(finished(int, QProcess::ExitStatus)), this, SLOT(onFinished(int, QProcess::ExitStatus)));
    connect(m_proc, SIGNAL(readyReadStandardOutput()), this, SLOT(onReadoutput()));
    connect(m_proc, &KProcess::readyReadStandardError, this, [this]() { qWarning() << m_proc->readAllStandardError(); });
}

InstallDebThread::~InstallDebThread()
{
    qDebug() << "Destroying InstallDebThread";
    if (m_proc)
        delete m_proc;
}

void InstallDebThread::setParam(const QStringList &arguments)
{
    if (!m_listParam.isEmpty()) {
        qDebug() << "m_listParam is not empty, return";
        return;
    }

    // normal command
    static QMap<QString, Command> kParamMap{{kParamInstallWine, InstallWine},
                                            {kParamInstallConfig, InstallConfig},
                                            {kParamInstallComaptible, Compatible},
                                            {kParamInstallImmutable, Immutable},
                                             {kParamInstallUab, LinglongUab},
                                             {kParamReinstall, Reinstall},
                                             {kInstall, Install},
                                            {kRemove, Remove},
                                            {kCompCheck, AppCheck}};

    for (auto itr = kParamMap.begin(); itr != kParamMap.end(); ++itr) {
        m_parser.addOption(QCommandLineOption(itr.key()));
    }
    QCommandLineOption rootfsOpt(kCompRootfs, "", "rootfsname");
    m_parser.addOption(rootfsOpt);
    QCommandLineOption userOpt(kCompUser, "", "current user");
    m_parser.addOption(userOpt);

    m_parser.process(arguments);

    for (auto itr = kParamMap.begin(); itr != kParamMap.end(); ++itr) {
        if (m_parser.isSet(itr.key())) {
            m_cmds.setFlag(itr.value());
        }
    }
    if (m_parser.isSet(rootfsOpt)) {
        m_rootfs = m_parser.value(rootfsOpt);
        qDebug() << "isSet rootfsOpt, m_rootfs:" << m_rootfs;
    }
    if (m_parser.isSet(userOpt)) {
        m_user = m_parser.value(userOpt);
        qDebug() << "isSet userOpt, m_user:" << m_user;
    }

    m_listParam = m_parser.positionalArguments();
    qDebug() << "Set param end, m_listParam:" << m_listParam;
}

bool InstallDebThread::getDescription(const QString &debPath)
{
    qDebug() << "Get description:" << debPath;

    QStringList descriptions;
    QString error;
    if (!TemplateExtractor::extractDescriptionsFromDeb(debPath, &descriptions, &error)) {
        qWarning() << "Get description failed:" << debPath << error;
        return false;
    }

    m_listDescribeData = descriptions;
    qDebug() << "Exec finished:" << "dpkg-deb --ctrl-tarfile " << debPath;
    return true;
}

bool InstallDebThread::readTemplatesOrAbort(const QString &debPath)
{
    if (getDescription(debPath))
        return true;

    qWarning() << "Failed to read DebConf templates, aborting install";
    m_resultFlag = -1;
    return false;
}

void InstallDebThread::onReadoutput()
{
    qDebug() << "onReadoutput";

    QString tmp = m_proc->readAllStandardOutput().data();
    qDebug() << "read output tmp:" << tmp;

    foreach (QString eachData, m_listDescribeData) {
        if (tmp.contains(eachData)) {
            char c_input[20];
            while (fgets(c_input, 10, stdin)) {
                QString str = c_input;
                str.remove(QChar('\\'), Qt::CaseInsensitive);
                str.remove(QChar('"'), Qt::CaseInsensitive);

                m_proc->write(str.toLatin1().data());

                m_proc->waitForFinished(1500);
                qDebug() << "break, finished write input:" << str;

                break;
            }
        }
    }
}

void InstallDebThread::onFinished(int num, QProcess::ExitStatus exitStatus)
{
    qDebug() << "onFinished:" << num << exitStatus;
    m_resultFlag = num;
}

void InstallDebThread::run()
{
    qDebug() << "thread enter run >>";
    if (m_listParam.isEmpty()) {
        qDebug() << "m_listParam is empty, return";
        return;
    }

    if (m_cmds.testFlag(InstallWine)) {
        qDebug() << "cmd test flag: InstallWine";   
        installWine();
    } else if (m_cmds.testFlag(Compatible)) {
        qDebug() << "cmd test flag: Compatible";
        compatibleProcess();
    } else if (m_cmds.testFlag(Immutable)) {
        qDebug() << "cmd test flag: Immutable";
        immutableProcess();
    } else if (m_cmds.testFlag(InstallConfig)) {
        qDebug() << "cmd test flag: InstallConfig";
        // InstallConfig must last, Compatible and Immutable maybe set InstallConfig too.
        installConfig();
    } else if (m_cmds.testFlag(LinglongUab)) {
        qDebug() << "cmd test flag: LinglongUab";
        uabProcessCli();
    } else {
        qDebug() << "other unknow cmd:" << m_cmds;
    }
}

/**
 * @brief Install the Wine dependency package, the incoming param is the wine package name.
 */
void InstallDebThread::installWine()
{
    qDebug() << "InstallWine";
    if (m_listParam.isEmpty()) {
        qDebug() << "m_listParam is empty, return";
        return;
    }

    // Note: Notify the front-end installation to start, don't remove it.
    qDebug() << "StartInstallDeepinwine";

    // On immutable system: --fix-missing not support, apt command will transport to deepin-immutable-ctl
    system("echo 'libpam-runtime libpam-runtime/override boolean false' | debconf-set-selections");
    system("echo 'libc6 libraries/restart-without-asking boolean true' | sudo debconf-set-selections\n");
    m_proc->setProgram("apt-get", QStringList() << "install" << m_listParam << "-y");
    m_proc->start();
    m_proc->waitForFinished(-1);
    m_proc->close();

    qDebug() << "Exec finished:" << "apt-get install " << m_listParam << "-y";
}

/**
   @brief Install the package that contains DebConf.
       Work with deepin-deb-installer to handle the configuration process of Deb packages.
 */
void InstallDebThread::installConfig()
{
    qDebug() << "InstallConfig";
    if (m_listParam.isEmpty()) {
        qDebug() << "m_listParam is empty, return";
        return;
    }

    QString debPath = m_listParam.first();
    const QFileInfo info(debPath);
    const QFile debFile(debPath);
    qDebug() << "debPath:" << debPath;

    if (debFile.exists() && info.isFile() && info.suffix().toLower() == "deb") {  // 大小写不敏感的判断是否为deb后缀
        qDebug() << "StartInstallAptConfig";

        if (!readTemplatesOrAbort(debPath))
            return;

        m_proc->setProgram("sudo",
                           QStringList() << "-S"
                                         << "dpkg"
                                         << "-i" << debPath);
        m_proc->start();
        m_proc->waitForFinished(-1);

        qDebug() << "Exec finished:" << "sudo dpkg -i " << debPath;

        m_proc->close();
        qDebug() << "EndInstallAptConfig";
    }
    qDebug() << "EndInstallConfig";
}

/**
   @brief Install / remove package in compatible mode.
 */
void InstallDebThread::compatibleProcess()
{
    qDebug() << "CompatibleProcess";
    if (m_listParam.isEmpty()) {
        qDebug() << "m_listParam is empty, return";
        return;
    }

    QStringList params;

    if (m_cmds.testFlag(Install)) {
        // only one package support
        QString debPath = m_listParam.first();
        qDebug() << "flag Install, debPath:" << debPath;

        if (m_cmds.testFlag(InstallConfig)) {
            qDebug() << "flag InstallConfig";
            if (!readTemplatesOrAbort(debPath))
                return;
        }

        // e.g.: deepin-comptabile-ctl app --json install [deb file] [--name rootfsname]
        params << kCompApp << kCompJsonFormat << kInstall << debPath;

    } else if (m_cmds.testFlag(Remove)) {
        // e.g.: deepin-compatible-ctl app --json remove [package name]
        params << kCompApp << kCompJsonFormat << kRemove << m_listParam.first();
        qDebug() << "flag Remove, package name:" << m_listParam.first();
    } else if (m_cmds.testFlag(AppCheck)) {
        // e.g.: deepin-compatible-ctl app --json check [package name]
        params << kCompApp << kCompJsonFormat << kCompCheck << m_listParam.first();
        qDebug() << "flag AppCheck, package name:" << m_listParam.first();
    } else {
        qDebug() << "return, other unknow cmd:" << m_cmds;
        return;
    }

    if (!m_rootfs.isEmpty()) {
        qDebug() << "flag Compatible, rootfs name:" << m_rootfs;
        params << kCompRootfsName << m_rootfs;
    }

    if (!m_user.isEmpty()) {
        qDebug() << "flag Compatible, current user:" << m_user;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("SUDO_USER", m_user);
        m_proc->setProcessEnvironment(env);
    }

    m_proc->setProgram(kCompatibleBin, params);
    qInfo() << "Exec:" << qPrintable(m_proc->program().join(' '));

    m_proc->start();
    m_proc->waitForFinished(-1);
    m_proc->close();

    qDebug() << "Exec finished:" << qPrintable(m_proc->program().join(' '));
    qDebug() << "EndCompatibleProcess";
}

bool newImmutableVersion() {
    qDebug() << "Check new immutable version";

    QProcess process;
    process.start("dpkg-query", {"-W", "-f='${Version}'", "deepin-immutable-ctl"});
    process.waitForFinished();
    QString versionStr = process.readAllStandardOutput();

    qDebug() << "deepin-immutable-ctl version:" << versionStr;

    QVersionNumber version = QVersionNumber::fromString(versionStr.remove('\''));

    return version >= QVersionNumber(0, 0, 28);
}

/**
   @brief Install / remove package in immutable system.
 */
void InstallDebThread::immutableProcess()
{
    qDebug() << "ImmutableProcess";

    if (m_listParam.isEmpty()) {
        qDebug() << "m_listParam is empty, return";
        return;
    }
    // for immutable system
    // FIXME: 暂时不设置 DEEPIN_IMMUTABLE_CTL_WAIT_LOCK，避免其它进程持有操作锁时安装/卸载一直等待。
    // 保留定义方便后续恢复。
    // static const QString kImmuEnvEnableWait = "DEEPIN_IMMUTABLE_CTL_WAIT_LOCK";
    static const QString kImmuYes = "-y";
    static const QString kImmuAllowDowngrades = "--allow-downgrades";
    static const QString kImmuReinstall = "--reinstall";

    QStringList params;

    if (m_cmds.testFlag(Install)) {
        // e.g.: deepin-compatible app install [deb file]
        // only one package support
        QString debPath = m_listParam.first();
        qDebug() << "flag Install, debPath:" << debPath;

        if (m_cmds.testFlag(InstallConfig)) {
            if (!readTemplatesOrAbort(debPath))
                return;
            qDebug() << "flag InstallConfig, get description";
        } else {
            // If current pacakge no DebConf config, disable DebConf
            m_proc->setEnv(kDebConfEnv, kDebConfDisable);
            qDebug() << "other flag, set Env";
        }

        // Note: deepin-immutable-ctl actually use apt to install/uninstall. (params transport to deepin-immutable-ctl)
        // e.g.: apt install [deb file] -y (--allow-downgrades) (--reinstall)
        params << kInstall << debPath << kImmuYes;

        // FIXME: temporary code, check if current Immutable System need --allow-downgrades
        if (newImmutableVersion()) {
            qDebug() << "new immutable version, add --allow-downgrades";
            params << kImmuAllowDowngrades;
        }

        // apt skips when the same version is already installed, force reinstall
        if (m_cmds.testFlag(Reinstall)) {
            qDebug() << "flag Reinstall, add --reinstall";
            params << kImmuReinstall;
        }

    } else if (m_cmds.testFlag(Remove)) {
        // e.g.: apt remove [package name] -y
        params << kRemove << m_listParam.first() << kImmuYes;

        qDebug() << "flag Remove, package name:" << m_listParam.first();

        // Disable DebConf while remove package
        m_proc->setEnv(kDebConfEnv, kDebConfDisable);

    } else {
        qDebug() << "return, other unknow cmd:" << m_cmds;
        return;
    }
    qDebug() << "params:" << params;

    // 不再设置 DEEPIN_IMMUTABLE_CTL_WAIT_LOCK 环境变量：当 deepin-immutable-ctl
    // 的操作锁被其它进程占用时直接失败，而不是一直等待锁释放。
    // 如需恢复等待行为，取消下面一行注释即可。
    // enable wait another process release dpkg lock
    // m_proc->setEnv(kImmuEnvEnableWait, "1");
    m_proc->setProgram(kAptBin, params);
    qInfo() << "Exec:" << qPrintable(m_proc->program().join(' '));

    m_proc->start();
    m_proc->waitForFinished(-1);
    m_proc->close();

    qDebug() << "Exec finished:" << qPrintable(m_proc->program().join(' '));
    qDebug() << "EndImmutableProcess";
}

/**
   @brief Install / unisntall uab package in Linglong.

   @todo Linglong's backend DBus interface is unstable, may change frequently in the near future.
        We currently choose the cli interface, use the DBus interface in the future.
 */
void InstallDebThread::uabProcessCli()
{
    qDebug() << "UabProcessCli";

    if (m_listParam.isEmpty()) {
        qDebug() << "m_listParam is empty, return";
        return;
    }
    // The Linglong params
    static const QString kUabBin = "ll-cli";
    static const QString kUabInstall = "install";
    static const QString kUabUninstall = "uninstall";
    static const QString kUabJson = "--json";
    static const QString kUabForce = "--force";  // Force install the application
    static const QString kUabPass = "-y";        // Automatically answer yes to all questions

    QStringList params;

    if (m_cmds.testFlag(Install)) {
        // e.g.: ll-cli install --json --force -y [uab file]
        params << kUabInstall << kUabJson << kUabForce << kUabPass << m_listParam.first();
        qDebug() << "flag Install, uabPath:" << m_listParam.first();
    } else if (m_cmds.testFlag(Remove)) {
        // e.g.: ll-cli uninstall --json [id/version]
        params << kUabUninstall << kUabJson << m_listParam.first();
        qDebug() << "flag Remove, package name:" << m_listParam.first();
    } else {
        qDebug() << "return, other unknow cmd:" << m_cmds;
        return;
    }

    m_proc->setProgram(kUabBin, params);
    qInfo() << "Exec:" << qPrintable(m_proc->program().join(' '));

    m_proc->start();
    m_proc->waitForFinished(-1);
    m_proc->close();

    qDebug() << "Exec finished:" << qPrintable(m_proc->program().join(' '));
}
