// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Interface between formgps_ui_tracks and frontend tracks stuff. 
// Should be renamed to TracksInterface maybe?
import QtQuick

/******************************************************************************
 * This mock file is used only when viewing qml files in 
 * the qml viewer, or when designing in QtDS. When compiled,
 * formgps_ui.cpp calls 
 * qmlRegisterSingletonInstance("Interface", 1, 0, "TracksInterface", &trk);
 * to place the instance of CTracks (classes/ctracks.h) into
 * the qml namespace in place of this mock file.
 ******************************************************************************/

pragma Singleton

Item {
    id: tracksInterface

    //Assume trk->model is always updated, although I guess we could call for an update?
    //trk->model is like this:
    /*
    property var model: [
        {index: 0, name: "one", isVisible: true, mode: 2 },
        {index: 1, name: "two", isVisible: false, mode: 4 },
        {index: 2, name: "three", isVisible: true, mode: 64}
    ]*/
    //MockTrack.qml provides a trk->model for testing

    //to select a track, set trk->idx to the index. -1 means tracks are off.

    //modes:
    //AB=2, Curve = 4, waterPivot = 64
    signal start_new(int mode)
    signal mark_start(double easting, double northing, double heading)
    //ref_side is negative for left, positive for right, zero for centered
    signal mark_end(int refSide, double easting, double northing)
    signal finish_new(string name)
    signal cancel_new()
    signal pause_or_resume(bool pause)
    signal add_point(double easting, double northing, double heading)

    signal select(int index)
    signal next()
    signal prev()
    signal swapAB(int index)
    signal changeName(int index, string new_name)
    signal delete_track(int index)
    signal setVisible(int index, bool isVisible)
    signal copy(int index, string new_name)

    //signal updateModel()

    //offset and nudge signals
    property double nudgeDistance: 0 // current line offset from AB reference (metres)
    signal ref_nudge(double dist_m) //negative left, positive right

    signal nudge_zero()
    signal nudge_center()
    signal nudge(double dist_m)

}
