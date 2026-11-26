#include "RuntimeDiagnostics.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QtLogging>
#include <cstdio>
#include <exception>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace {
QMutex logMutex;
QString logPath;
QtMessageHandler previousHandler=nullptr;
#ifdef Q_OS_WIN
wchar_t crashPath[32768]={};
void writeNativeCrash(const char* text, unsigned long length) noexcept {
    HANDLE file=CreateFileW(crashPath,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE) { DWORD written=0; WriteFile(file,text,length,&written,nullptr); CloseHandle(file); }
}
LONG WINAPI crashFilter(EXCEPTION_POINTERS* details) {
    char text[256];
    const int count=std::snprintf(text,sizeof(text),"Native exception 0x%08lx at %p\r\n",details->ExceptionRecord->ExceptionCode,details->ExceptionRecord->ExceptionAddress);
    if(count>0) writeNativeCrash(text,static_cast<unsigned long>(count));
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
void messageHandler(QtMsgType type,const QMessageLogContext& context,const QString& message) {
    const char* level=type==QtDebugMsg?"DEBUG":type==QtInfoMsg?"INFO":type==QtWarningMsg?"WARN":type==QtCriticalMsg?"ERROR":"FATAL";
    {
        QMutexLocker lock(&logMutex);
        if(QFile(logPath).size()>2*1024*1024) { QFile::remove(logPath+".previous"); QFile::rename(logPath,logPath+".previous"); }
        QFile file(logPath);
        if(file.open(QIODevice::WriteOnly|QIODevice::Append)) {
            const QByteArray line=(QDateTime::currentDateTime().toString(Qt::ISODateWithMs)+" ["+level+"] "+message+"\n").toUtf8();
            file.write(line);
            file.flush();
        }
    }
    if(previousHandler) previousHandler(type,context,message);
    else std::fprintf(stderr,"%s: %s\n",level,message.toUtf8().constData());
}
}
void RuntimeDiagnostics::install() {
    QString directory=QCoreApplication::applicationDirPath()+"/data/logs";
    if(!QDir().mkpath(directory)) { directory=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/logs"; QDir().mkpath(directory); }
    logPath=directory+"/runtime.log";
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(directory+"/crash.log").toStdWString();
    std::wcsncpy(crashPath,native.c_str(),32767);
    SetUnhandledExceptionFilter(crashFilter);
#endif
    previousHandler=qInstallMessageHandler(messageHandler);
    std::set_terminate([] {
#ifdef Q_OS_WIN
        static const char text[]="Unrecoverable C++ termination\r\n";
        writeNativeCrash(text,sizeof(text)-1);
#endif
        std::abort();
    });
    qInfo("Application started; runtime diagnostics enabled");
}
