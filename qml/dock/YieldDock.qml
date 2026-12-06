// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
// Docked (right half) copy of YieldData popup content.
import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts
import QtCore
import QtLocation
import QtPositioning
import AOG
import ".."
import "../components" as Comp

Item {
    id: yieldDock
    property string calState: "idle"
    property var yieldGeoPolys: []
    property bool yieldCentered: false

    // Yield records are appended while harvesting, so re-read them
    // periodically while the dock is shown instead of loading once.
    Timer {
        interval: 3000
        repeat: true
        running: yieldDock.visible
        triggeredOnStart: true
        onTriggered: yieldDock.loadYield()
    }

    function loadYield() {
        var polys = []
        try {
            // No polygon cap: thinning dropped most of the map and the dock
            // showed too little of the field.
            polys = Yield.getYieldPolygonsGeo()
        } catch(e) {}
        if (polys.length !== yieldGeoPolys.length)
            yieldGeoPolys = polys
        // Fit once, as soon as there is something to fit: on completion the
        // polygons are usually not loaded yet (they arrive with the timer).
        if (!yieldCentered && yieldGeoPolys.length > 0) {
            yieldSatMap.fitToYield()
            yieldCentered = true
        }
    }

    function pointLatLon(p) {
        if (!p) return null
        if (Array.isArray(p) && p.length >= 2)
            return { lat: Number(p[0]), lon: Number(p[1]) }
        if (p.lat !== undefined && p.lon !== undefined)
            return { lat: Number(p.lat), lon: Number(p.lon) }
        return null
    }

    function buildPolygonPath(points) {
        var coords = []
        if (!points) return coords
        for (var i = 0; i < points.length; ++i) {
            var p = pointLatLon(points[i])
            if (p && isFinite(p.lat) && isFinite(p.lon))
                coords.push(QtPositioning.coordinate(p.lat, p.lon))
        }
        return coords
    }

    function zoomBy(delta) {
        var map = yieldSatMap
        if (!map) return
        var z = map.zoomLevel + delta
        map.zoomLevel = Math.max(map.minimumZoomLevel,
                                 Math.min(map.maximumZoomLevel, z))
    }

    function yieldCenterCoordinate() {
        var polys = yieldDock.yieldGeoPolys
        if (polys && polys.length > 0) {
            var minLat = 90, maxLat = -90, minLon = 180, maxLon = -180, count = 0
            for (var i = 0; i < polys.length; ++i) {
                var pts = polys[i].points
                if (!pts) continue
                for (var j = 0; j < pts.length; ++j) {
                    var p = pointLatLon(pts[j])
                    if (!p || !isFinite(p.lat) || !isFinite(p.lon)) continue
                    minLat = Math.min(minLat, p.lat); maxLat = Math.max(maxLat, p.lat)
                    minLon = Math.min(minLon, p.lon); maxLon = Math.max(maxLon, p.lon)
                    count++
                }
            }
            if (count > 0)
                return QtPositioning.coordinate((minLat + maxLat) / 2, (minLon + maxLon) / 2)
        }
        try {
            if (typeof Backend !== 'undefined' && Backend) {
                if (Backend.pn) {
                    var lat = Backend.pn.latStart
                    var lon = Backend.pn.lonStart
                    if (lat && lon && lat !== 0 && lon !== 0)
                        return QtPositioning.coordinate(lat, lon)
                }
                if (Backend.fixFrame && Backend.fixFrame.latitude && Backend.fixFrame.longitude)
                    return QtPositioning.coordinate(Backend.fixFrame.latitude,
                                                    Backend.fixFrame.longitude)
            }
        } catch(e) {}
        return QtPositioning.coordinate()
    }

    function centerOnYield() {
        var center = yieldCenterCoordinate()
        if (!center || !center.isValid) return false
        yieldSatMap.center = center
        return true
    }

    // Largest side of the yield extent, in metres.
    function yieldSpanMeters() {
        var polys = yieldDock.yieldGeoPolys
        var minLat = 90, maxLat = -90, minLon = 180, maxLon = -180, count = 0
        for (var i = 0; i < polys.length; ++i) {
            var pts = polys[i].points
            if (!pts) continue
            for (var j = 0; j < pts.length; ++j) {
                var p = pointLatLon(pts[j])
                if (!p || !isFinite(p.lat) || !isFinite(p.lon)) continue
                minLat = Math.min(minLat, p.lat); maxLat = Math.max(maxLat, p.lat)
                minLon = Math.min(minLon, p.lon); maxLon = Math.max(maxLon, p.lon)
                count++
            }
        }
        if (count === 0) return 0
        var midLat = (minLat + maxLat) / 2 * Math.PI / 180
        var h = (maxLat - minLat) * 111132.0
        var w = (maxLon - minLon) * 111320.0 * Math.cos(midLat)
        return Math.max(h, w)
    }

    Rectangle {
        id: yieldData
        anchors.fill: parent
        color: "#4d4d4d"


        // Map view
        Item {
            id: mapView
            anchors.fill: parent
            anchors.margins: 6 * theme.scaleHeight
            z: 10

            // Phase 0.7: shared plugin config (same tile cache as all other
            // map views; previously used a separate yield-map-sat cache which
            // duplicated downloads).
            Comp.SatelliteMapPlugin {
                id: yieldSatPlugin
            }

            component YieldMap: Map {
                id: yieldMap
                property var mapPlugin

                anchors.fill: parent
                plugin: mapPlugin
                zoomLevel: 16
                copyrightsVisible: false
                color: "#202020"
                // No opacity gating here: the aog plugin exposes its only map as
                // SatelliteMapDay, so testing for MapType.CustomMap left every
                // map at opacity 0 and the dock showed just the dark fill.
                // Other views pick supportedMapTypes[last] and work.

                // Center and zoom are set once, not bound: yielding geometry is
                // refreshed every 3 s, and a binding would snap the view back
                // and undo whatever pan/zoom the operator just did.
                function fitToYield() {
                    if (yieldDock.yieldGeoPolys.length === 0) return
                    if (width <= 0 || height <= 0) return   // not laid out yet
                    var c = yieldDock.yieldCenterCoordinate()
                    if (!c || !c.isValid) return
                    var span = yieldDock.yieldSpanMeters()
                    if (span <= 0) return
                    // Web Mercator: metres per pixel = 40075016.686 * cos(lat) / (256 * 2^z)
                    var z = Math.log2(40075016.686 * Math.cos(c.latitude * Math.PI / 180)
                                      * Math.min(width, height) / (256 * span))
                    center = c
                    zoomLevel = Math.max(minimumZoomLevel, Math.min(maximumZoomLevel, z))
                }

                Component.onCompleted: fitToYield()

                MapItemView {
                    model: yieldDock.yieldGeoPolys
                    delegate: MapPolygon {
                        path: yieldDock.buildPolygonPath(modelData ? modelData.points : [])
                        color: modelData.color
                        opacity: 0.7
                        border.width: 0
                    }
                }

                MouseArea {
                    anchors.fill: parent
                    property point pressPos

                    onPressed: (mouse) => {
                        pressPos = Qt.point(mouse.x, mouse.y)
                    }

                    onPositionChanged: (mouse) => {
                        if (!pressed) return
                        var dx = mouse.x - pressPos.x
                        var dy = mouse.y - pressPos.y
                        yieldMap.pan(-dx, -dy)
                        pressPos = Qt.point(mouse.x, mouse.y)
                    }

                    onDoubleClicked: yieldDock.zoomBy(1)
                }

                PinchHandler {
                    id: pinch
                    target: null
                    property var startCoord

                    onActiveChanged: if (active)
                        startCoord = yieldMap.toCoordinate(pinch.centroid.position, false)

                    onScaleChanged: (delta) => {
                        var z = yieldMap.zoomLevel + Math.log2(delta)
                        yieldMap.zoomLevel = Math.max(yieldMap.minimumZoomLevel,
                                                      Math.min(yieldMap.maximumZoomLevel, z))
                        if (startCoord)
                            yieldMap.alignCoordinateToPoint(startCoord, pinch.centroid.position)
                    }

                    onRotationChanged: (delta) => {
                        yieldMap.bearing -= delta
                        if (startCoord)
                            yieldMap.alignCoordinateToPoint(startCoord, pinch.centroid.position)
                    }

                    grabPermissions: PointerHandler.TakeOverForbidden
                }

                WheelHandler {
                    acceptedDevices: Qt.platform.pluginName === "cocoa"
                                     || Qt.platform.pluginName === "wayland"
                                     ? PointerDevice.Mouse | PointerDevice.TouchPad
                                     : PointerDevice.Mouse
                    rotationScale: 1 / 120
                    property: "zoomLevel"
                }
            }

            YieldMap {
                id: yieldSatMap
                mapPlugin: yieldSatPlugin
            }

            Column {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: 8 * theme.scaleHeight
                spacing: 6 * theme.scaleHeight
                z: 50

                Rectangle {
                    width: 42 * theme.scaleWidth
                    height: 42 * theme.scaleHeight
                    radius: 5
                    color: "#cc2d2d2d"
                    border.width: 1
                    border.color: "#888"

                    Text {
                        anchors.centerIn: parent
                        color: "white"
                        font.pointSize: 20
                        text: "+"
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: yieldDock.zoomBy(1)
                    }
                }

                Rectangle {
                    width: 42 * theme.scaleWidth
                    height: 42 * theme.scaleHeight
                    radius: 5
                    color: "#cc2d2d2d"
                    border.width: 1
                    border.color: "#888"

                    Text {
                        anchors.centerIn: parent
                        color: "white"
                        font.pointSize: 20
                        text: "\u2212"
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: yieldDock.zoomBy(-1)
                    }
                }

                Rectangle {
                    width: 42 * theme.scaleWidth
                    height: 42 * theme.scaleHeight
                    radius: 5
                    color: "#cc2d2d2d"
                    border.width: 1
                    border.color: "#888"

                    Text {
                        anchors.centerIn: parent
                        color: "white"
                        font.pointSize: 16
                        text: "\u2316"
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: yieldDock.centerOnYield()
                    }
                }
            }
        }

    }
}
