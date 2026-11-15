// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Satellite imagery underlay for the field designer views (LineDrawer,
// HeadlandDesigner, HeadAcheDesigner, TramLineDesigner).
// Matches the projection those views use in C++: perspective 58deg FOV,
// camera at maxDistance*zoom above (centerX - sX*maxDistance, centerY - sY*maxDistance).
// Place it as the first child of the square renderer so lines draw on top.
import QtQuick
import QtLocation
import QtPositioning
import AOG

Loader {
    id: underlay
    anchors.fill: parent

    // view parameters from the designer's interface (e.g. TracksInterface.zoom)
    property real zoom: 1
    property real sX: 0
    property real sY: 0
    property bool shown: true

    readonly property real viewDistance: Backend.currentField.maxDistance * zoom
    readonly property real viewCenterE: Backend.currentField.centerX - sX * Backend.currentField.maxDistance
    readonly property real viewCenterN: Backend.currentField.centerY - sY * Backend.currentField.maxDistance
    readonly property real metersPerPixel: height > 0 ? 2 * viewDistance * Math.tan(29 * Math.PI / 180) / height : 0

    active: shown && metersPerPixel > 0
            && (Backend.pn.latStart !== 0 || Backend.pn.lonStart !== 0)

    Plugin {
        id: satellitePlugin
        name: "osm"
        parameters: [
            PluginParameter {
                name: "osm.mapping.host"
                value: "http://mt1.google.com/vt/lyrs=s&x=%x&y=%y&z=%z"
            }
        ]
    }

    sourceComponent: Map {
        plugin: satellitePlugin
        copyrightsVisible: false
        activeMapType: supportedMapTypes[supportedMapTypes.length - 1]
        bearing: 0
        tilt: 0

        readonly property var centerWgs: {
            Backend.pn.latStart; Backend.pn.lonStart
            return Backend.pn.convertLocalToWGS84(underlay.viewCenterN, underlay.viewCenterE)
        }
        // Web Mercator: metres per pixel = 40075016.686 * cos(lat) / (256 * 2^zoom)
        readonly property real exactZoom: Math.log2(40075016.686 * Math.cos(centerWgs[0] * Math.PI / 180)
                                                    / (256 * underlay.metersPerPixel))

        center: QtPositioning.coordinate(centerWgs[0], centerWgs[1])
        zoomLevel: Math.min(exactZoom, maximumZoomLevel)
        // Past the provider's max zoom, scale the map item up so the scale still matches
        scale: Math.pow(2, exactZoom - zoomLevel)
    }
}
