/**
 * Copyright (C) 2021 Jo2003 (olenka.joerg@gmail.com)
 * This file is part of cd2netmd_gui
 *
 * cd2netmd is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * cd2netmd is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 */
#include "mainwindow.h"
#include "apptabs.h"

#include <QApplication>
#include <QFile>
#include <QDir>
#include <QDateTime>
#include <QtGlobal>
#include <QMutex>
#include <QThread>
#include <QCoreApplication>
#ifdef Q_OS_MAC
    #include "cdrutil.h"
#endif // Q_OS_MAC
#include "defines.h"

QString g_logFileName = QString("%1/cd2netmd_gui.log").arg(QDir::tempPath());
static QFile  s_logFile;
static QMutex s_logMtx;   // workers of several tabs log at the same time
c2n::LogLevel g_LogFilter = c2n::LogLevel::INFO;

bool log(QtMsgType type)
{
    bool ret = false;
    switch(type)
    {
    case QtDebugMsg:
        ret = (g_LogFilter == c2n::LogLevel::DEBUG);
        break;
    case QtInfoMsg:
        ret = (g_LogFilter <= c2n::LogLevel::INFO);
        break;
    case QtWarningMsg:
        ret = (g_LogFilter <= c2n::LogLevel::WARN);
        break;
    case QtCriticalMsg:
        ret = (g_LogFilter <= c2n::LogLevel::CRITICAL);
        break;
    case QtFatalMsg:
        ret = (g_LogFilter <= c2n::LogLevel::FATAL);
        break;
    }
    return ret;
}

void logger(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    if (!log(type))
        return;

    QMutexLocker lck(&s_logMtx);
    QString t = QDateTime::currentDateTime().toLocalTime().toString("yyyy-MM-dd hh:mm:ss.zzz");
    QString message;
    QTextStream mss(&message);
    QTextStream oss(&s_logFile);

    if (context.file && context.function)
    {
        mss << context.file << ":" << context.line << "|" << context.function << "|";
    }

    // worker threads carry the name of their tab
    if (QThread* thr = QThread::currentThread(); thr && qApp && (thr != qApp->thread()) && !thr->objectName().isEmpty())
    {
        mss << "[" << thr->objectName() << "] ";
    }

    mss << msg;

    message.replace("\n\n", "\n");
    message.replace("\r\n", "\n");

    message = message.trimmed();

    switch (type)
    {
    case QtDebugMsg:
        oss << t << "|DEBUG|" << message << "\n";
        break;
    case QtInfoMsg:
        oss << t << "|INFO|" << message << "\n";
        break;
    case QtWarningMsg:
        oss << t << "|WARNING|" << message << "\n";
        break;
    case QtCriticalMsg:
        oss << t << "|CRITICAL|" << message << "\n";
        break;
    case QtFatalMsg:
        oss << t << "|FATAL|" << message << "\n";
        oss.flush();
        s_logFile.flush();
        abort();
    }
    // keep the log on disk (crash / hang analysis)
    oss.flush();
    s_logFile.flush();
}

int main(int argc, char *argv[])
{
    int exitCode = 0;

    // dark mode support
    // qputenv("QT_QPA_PLATFORM", "windows:darkmode=2");

    qRegisterMetaType<c2n::AudioTracks>("c2n::AudioTracks");
#ifdef Q_OS_MAC
    qRegisterMetaType<CDRUtil::CDTextData>("CDRUtil::CDTextData");
#endif // Q_OS_MAC
    {
        // keep the log of the previous session (e.g. after a hang / kill)
        const QString prev = QString("%1/cd2netmd_gui.prev.log").arg(QDir::tempPath());
        QFile::remove(prev);
        if (QFile::exists(g_logFileName) && !QFile::rename(g_logFileName, prev))
        {
            // log still open by another running instance: don't truncate it
            g_logFileName = QString("%1/cd2netmd_gui_%2.log").arg(QDir::tempPath()).arg(QCoreApplication::applicationPid());
        }
    }
    s_logFile.setFileName(g_logFileName);
    s_logFile.open(QIODevice::Text | QIODevice::Truncate | QIODevice::WriteOnly);
    qInstallMessageHandler(logger);
    QApplication a(argc, argv);
    QCoreApplication::setOrganizationName("Jo2003");
    QCoreApplication::setOrganizationDomain("coujo.de");
    QCoreApplication::setApplicationName(c2n::PROGRAM_NAME);
    AppTabs w;
    w.show();
    exitCode = a.exec();
    s_logFile.close();
    return exitCode;
}
