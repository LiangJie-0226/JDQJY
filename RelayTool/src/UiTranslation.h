#pragma once
#include <QQmlApplicationEngine>
#include <QTranslator>
#include <QCoreApplication>
#include <QDebug>
#include "WaveformView.h"

inline bool applyUiLanguage(const QString& language, QTranslator& translator, QQmlApplicationEngine& engine) {
    QCoreApplication::removeTranslator(&translator);
    bool loaded = true;
    if (language == QStringLiteral("en")) {
        loaded = translator.load(QStringLiteral(":/i18n/jy5323_en.qm"));
        if (loaded) QCoreApplication::installTranslator(&translator);
        else qWarning("English translation resource could not be loaded");
    }
    engine.retranslate();
    for (auto* root : engine.rootObjects())
        for (auto* wave : root->findChildren<WaveformView*>()) wave->refreshTranslations();
    return loaded;
}
