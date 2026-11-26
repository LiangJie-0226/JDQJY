#pragma once
#include <QGuiApplication>
#include <QDebug>
#include <functional>
#include <exception>

class SafeApplication : public QGuiApplication {
public:
    using QGuiApplication::QGuiApplication;
    std::function<void(const QString&)> onUnexpectedError;
    bool notify(QObject* receiver,QEvent* event) override {
        try { return QGuiApplication::notify(receiver,event); }
        catch(const std::exception& error) { report(QString::fromUtf8(error.what())); }
        catch(...) { report(QStringLiteral("未识别的操作异常")); }
        return false;
    }
private:
    bool reporting_=false;
    void report(const QString& message) noexcept {
        if(reporting_) return;
        reporting_=true;
        try {
            qCritical().noquote()<<"Unhandled UI operation:"<<message;
            if(onUnexpectedError) onUnexpectedError(message);
        } catch(...) { }
        reporting_=false;
    }
};
