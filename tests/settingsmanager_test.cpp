// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Regression test for SettingsManager profile scope (vehicle/implement vs
// global settings), full property sync after profile load, list parsing and
// corrected defaults. Plain executable, returns non-zero on failure:
//   cmake -DAOG_BUILD_TESTS=ON, then ctest.

#include "settingsmanager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariant>
#include <cstdio>

namespace {

int failures = 0;

void check(bool ok, const char *name, const char *what)
{
    std::printf("%s %-30s %s\n", ok ? "  ok  " : "FAILED", name, what);
    if (!ok) failures++;
}

void testScopeClassification()
{
    // vehicle / implement settings belong to the profile
    check(SettingsManager::isProfileKey("vehicle/wheelbase"), "scope", "vehicle geometry is profile");
    check(SettingsManager::isProfileKey("as/Kp"), "scope", "vehicle autosteer Kp is profile");
    check(SettingsManager::isProfileKey("as/isSteerInReverse"), "scope", "vehicle steer-in-reverse is profile");
    check(SettingsManager::isProfileKey("imu/rollZero"), "scope", "vehicle IMU roll zero is profile");
    check(SettingsManager::isProfileKey("imu/fusionWeight2"), "scope", "vehicle IMU fusion weight is profile");
    check(SettingsManager::isProfileKey("gps/forwardComp"), "scope", "vehicle GPS geometry is profile");
    check(SettingsManager::isProfileKey("ardSteer/setting0"), "scope", "steer controller config is profile");
    check(SettingsManager::isProfileKey("brand/TBrand"), "scope", "vehicle brand is profile");
    check(SettingsManager::isProfileKey("vehicle/toolWidth"), "scope", "implement width is profile");
    check(SettingsManager::isProfileKey("section/position1"), "scope", "section position is profile");
    check(SettingsManager::isProfileKey("tool/zones"), "scope", "tool zones are profile");
    check(SettingsManager::isProfileKey("as/deadZoneHeading"), "scope", "tool dead zone is profile");
    check(SettingsManager::isProfileKey("ardMac/user1"), "scope", "machine config is profile");
    check(SettingsManager::isProfileKey("headland/isSectionControlled"), "scope", "tool headland flag is profile");
    check(SettingsManager::isProfileKey("f/isSteerWorkSwitchEnabled"), "scope", "steer switch flag is profile");

    // common/environment settings never belong to a vehicle profile
    check(!SettingsManager::isProfileKey("menu/language"), "scope", "language is global");
    check(!SettingsManager::isProfileKey("menu/isSimulatorOn"), "scope", "simulator toggle is global");
    check(!SettingsManager::isProfileKey("display/lineWidth"), "scope", "display is global");
    check(!SettingsManager::isProfileKey("gps/simLatitude"), "scope", "sim position is global");
    check(!SettingsManager::isProfileKey("gps/isRTK"), "scope", "RTK alarm config is global");
    check(!SettingsManager::isProfileKey("as/isAutoSteerAutoOn"), "scope", "autosteer auto-on is global");
    check(!SettingsManager::isProfileKey("as/guidanceLookAheadTime"), "scope", "guidance lookahead is global");
    check(!SettingsManager::isProfileKey("as/uTurnCompensation"), "scope", "U-turn compensation is global");
    check(!SettingsManager::isProfileKey("as/numGuideLines"), "scope", "guide line count is global");
    check(!SettingsManager::isProfileKey("imu/isReverseOn"), "scope", "IMU reverse toggle is global");
    check(!SettingsManager::isProfileKey("ntrip/password"), "scope", "NTRIP credentials are global");
    check(!SettingsManager::isProfileKey("serial/gpsSerialport"), "scope", "serial ports are global");
    check(!SettingsManager::isProfileKey("yield/binCapacity"), "scope", "yield settings are global");
    check(!SettingsManager::isProfileKey("profile/activeVehicle"), "scope", "active profile pointer is global");
}

void testDefaultsAndTypes(SettingsManager *sm)
{
    check(sm->ardSteer_setting0() == 56, "defaults", "ardSteer setting0 default is 56");
    check(sm->ardSteer_setting1() == 0, "defaults", "ardSteer setting1 default is 0");
    check(sm->as_Kp() == 50, "defaults", "as_Kp default is 50");
    check(sm->as_numGuideLines() == 10, "defaults", "as_numGuideLines default is 10");
    check(sm->section_isFast() == true, "defaults", "section_isFast default is true");
    check(sm->vehicle_numSections() == 3, "defaults", "vehicle_numSections default is 3");
    check(sm->gps_jumpFixAlarmDistance() == 0, "defaults", "jumpFixAlarmDistance default is 0");
    check(sm->color_sec01() == QColor(249, 22, 10), "defaults", "sec01 color matches AOG");
    check(sm->color_sec02() == QColor(68, 84, 254), "defaults", "sec02 color matches AOG");
}

void testProfileRoundTrip(SettingsManager *sm, const QString &profilePath)
{
    sm->setMenu_language("ru");
    sm->setAs_Kp(77);
    sm->setImu_rollZero(2.5);
    sm->setSection_isFast(false);
    sm->setVehicle_toolWidth(9.0);
    sm->setGps_forwardComp(0.4);

    check(sm->saveJson(profilePath), "save", "profile saved");

    QFile f(profilePath);
    check(f.open(QIODevice::ReadOnly), "save", "profile file readable");
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    check(o.contains("as/Kp"), "save", "vehicle setting present in profile");
    check(o.contains("imu/rollZero"), "save", "IMU calibration present in profile");
    check(o.contains("gps/forwardComp"), "save", "GPS geometry present in profile");
    check(o.contains("section/isFast"), "save", "tool setting present in profile");
    check(o.contains("vehicle/toolWidth"), "save", "implement width present in profile");
    check(!o.contains("menu/language"), "save", "global language absent from profile");
    check(!o.contains("display/lineWidth"), "save", "global display absent from profile");
    check(!o.contains("gps/simLatitude"), "save", "simulator position absent from profile");
    check(!o.contains("ntrip/password"), "save", "NTRIP credentials absent from profile");
    check(!o.contains("profile/activeVehicle"), "save", "profile pointer absent from profile");

    // change vehicle + global values, then load the profile
    sm->setMenu_language("de");
    sm->setAs_Kp(1);
    sm->setImu_rollZero(0.0);
    sm->setSection_isFast(true);
    sm->setVehicle_toolWidth(2.0);
    sm->setGps_forwardComp(0.1);

    check(sm->loadJson(profilePath), "load", "profile loaded");
    check(sm->as_Kp() == 77, "load", "vehicle Kp restored");
    check(sm->imu_rollZero() == 2.5, "load", "IMU roll zero restored (full sync)");
    check(sm->section_isFast() == false, "load", "tool setting restored");
    check(qFuzzyCompare(sm->vehicle_toolWidth(), 9.0), "load", "implement width restored");
    check(sm->menu_language() == "de", "load", "global language untouched by profile load");
    check(qFuzzyCompare(sm->gps_forwardComp(), 0.4), "load", "GPS geometry restored");

    // An old profile file may contain global keys; they must be ignored.
    sm->setMenu_language("de");
    sm->setDisplay_lineWidth(2.0);
    const char *oldFormat = R"({
        "menu/language": "fr",
        "display/lineWidth": 9,
        "as/Kp": 88,
        "imu/rollZero": 1.25,
        "gps/forwardComp": 0.3
    })";
    check(sm->loadJsonString(QString::fromUtf8(oldFormat)), "legacy", "old full profile accepted");
    check(sm->menu_language() == "de", "legacy", "old profile cannot overwrite language");
    check(qFuzzyCompare(sm->display_lineWidth(), 2.0), "legacy", "old profile cannot overwrite display");
    check(sm->as_Kp() == 88, "legacy", "vehicle setting from old profile applied");
    check(sm->imu_rollZero() == 1.25, "legacy", "IMU calibration from old profile applied");
    check(qFuzzyCompare(sm->gps_forwardComp(), 0.3), "legacy", "GPS geometry from old profile applied");
}

void testListParsing(SettingsManager *sm)
{
    const char *json = R"({
        "tool/zones": "@List:2,10,20,0",
        "relay/pinConfig": "@List:1,2,3,0"
    })";
    check(sm->loadJsonString(QString::fromUtf8(json)), "lists", "list profile loaded");

    const QVector<int> zones = sm->tool_zones();
    check(zones == (QVector<int>{2, 10, 20, 0}), "lists", "tool zones list restored");
    const QVector<int> pins = sm->relay_pinConfig();
    check(pins == (QVector<int>{1, 2, 3, 0}), "lists", "relay pin list restored");
}

void testSaveAsAndLoadIdentity(SettingsManager *sm, const QString &dir)
{
    const QString a = dir + "/vehicle_a";
    const QString b = dir + "/vehicle_b";

    // Save profile A
    sm->saveVehicleProfileAs(a, "vehicle_a");
    sm->setAs_Kp(11);
    sm->setVehicle_toolWidth(4.5);
    sm->saveJson(a);

    // Change settings and Save As profile B
    sm->setAs_Kp(22);
    sm->setVehicle_toolWidth(8.5);
    sm->saveVehicleProfileAs(b, "vehicle_b");
    sm->saveJson(b);

    check(sm->getActiveVehicleProfile() == b, "saveas", "new profile becomes active");

    // A must still contain A's settings and name
    QFile fa(a);
    check(fa.open(QIODevice::ReadOnly), "saveas", "profile A readable");
    const QJsonObject oa = QJsonDocument::fromJson(fa.readAll()).object();
    check(oa.value("vehicle/vehicleName").toString() == "vehicle_a",
          "saveas", "profile A keeps its name");
    check(oa.value("as/Kp").toInt() == 11 && qFuzzyCompare(oa.value("vehicle/toolWidth").toDouble(), 4.5),
          "saveas", "profile A was not overwritten by Save As");

    QFile fb(b);
    check(fb.open(QIODevice::ReadOnly), "saveas", "profile B readable");
    const QJsonObject ob = QJsonDocument::fromJson(fb.readAll()).object();
    check(ob.value("vehicle/vehicleName").toString() == "vehicle_b",
          "saveas", "profile B has its name");
    check(ob.value("as/Kp").toInt() == 22 && qFuzzyCompare(ob.value("vehicle/toolWidth").toDouble(), 8.5),
          "saveas", "profile B has current settings");

    // Loading A restores A's values and name
    sm->setActiveVehicleProfile(a);
    check(sm->as_Kp() == 11, "load", "selecting A restores A's settings");
    check(qFuzzyCompare(sm->vehicle_toolWidth(), 4.5), "load", "selecting A restores A's width");
    check(sm->vehicle_vehicleName() == "vehicle_a", "load", "selecting A shows A's name");
    check(sm->getActiveVehicleProfile() == a, "load", "A is the active profile");

    // A profile whose stored name does not match its file name (old bug)
    // must still activate the selected file and adopt its file name.
    const QString c = dir + "/vehicle_c";
    {
        QFile fc(c);
        check(fc.open(QIODevice::WriteOnly), "identity", "mismatched profile writable");
        fc.write(R"({"vehicle/vehicleName":"SomeoneElse","as/Kp":33})");
    }
    sm->setAs_Kp(44);
    sm->setActiveVehicleProfile(c);
    check(sm->getActiveVehicleProfile() == c, "identity", "selected file is active");
    check(sm->as_Kp() == 33, "identity", "selected file's settings applied");
    check(sm->vehicle_vehicleName() == "vehicle_c", "identity", "name normalised to file name");
}

} // namespace

int main(int argc, char **argv)
{
    // Isolate the test from the user's real Documents/QtAgOpenGPS directory.
    QTemporaryDir settingsDir;
    qputenv("QTAOG_SETTINGS_DIR", settingsDir.path().toUtf8());
    QCoreApplication app(argc, argv);

    testScopeClassification();

    SettingsManager *sm = SettingsManager::instance();
    testDefaultsAndTypes(sm);

    QTemporaryDir tmp;
    check(tmp.isValid(), "setup", "temporary directory available");
    testProfileRoundTrip(sm, tmp.path() + "/vehicle_profile_test.json");
    testListParsing(sm);
    testSaveAsAndLoadIdentity(sm, tmp.path());

    std::printf("\n%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}
