#include "SettingsController.hpp"

#include <algorithm>

SettingsController::SettingsController(QObject* parent)
    : QObject(parent)
    , settings_(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("perflens"),
                QStringLiteral("perflens")) {
    config_path_ = settings_.fileName();
    load();
}

void SettingsController::setDark(bool value) {
    if (dark_ == value) {
        return;
    }
    dark_ = value;
    save();
    emit darkChanged();
}

void SettingsController::setReduceMotion(bool value) {
    if (reduce_motion_ == value) {
        return;
    }
    reduce_motion_ = value;
    save();
    emit reduceMotionChanged();
}

void SettingsController::setDemonstration(bool value) {
    if (demonstration_ == value) {
        return;
    }
    demonstration_ = value;
    emit demonstrationChanged();
}

void SettingsController::setIntervalMs(int value) {
    value = std::max(250, std::min(value, 5000));
    if (interval_ms_ == value) {
        return;
    }
    interval_ms_ = value;
    save();
    emit intervalMsChanged();
}

void SettingsController::setGraphicProfile(bool value) {
    if (graphic_profile_ == value) {
        return;
    }
    graphic_profile_ = value;
    save();
    emit graphicProfileChanged();
}

void SettingsController::setBackgroundCollection(bool value) {
    if (background_collection_ == value) {
        return;
    }
    background_collection_ = value;
    save();
    emit backgroundCollectionChanged();
}

void SettingsController::toggleTheme() {
    setDark(!dark_);
}

void SettingsController::load() {
    dark_ = settings_.value(QStringLiteral("ui/dark"), false).toBool();
    reduce_motion_ = settings_.value(QStringLiteral("ui/reduceMotion"), false).toBool();
    interval_ms_ = settings_.value(QStringLiteral("telemetry/intervalMs"), 1000).toInt();
    graphic_profile_ = settings_.value(QStringLiteral("telemetry/graphicProfile"), false).toBool();
    background_collection_ = settings_.value(QStringLiteral("telemetry/backgroundCollection"), true).toBool();
}

void SettingsController::save() {
    settings_.setValue(QStringLiteral("ui/dark"), dark_);
    settings_.setValue(QStringLiteral("ui/reduceMotion"), reduce_motion_);
    settings_.setValue(QStringLiteral("telemetry/intervalMs"), interval_ms_);
    settings_.setValue(QStringLiteral("telemetry/graphicProfile"), graphic_profile_);
    settings_.setValue(QStringLiteral("telemetry/backgroundCollection"), background_collection_);
    settings_.sync();
}
