// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 0.7: single shared osm plugin configuration for all satellite map
// views (BoundaryOSM, SatelliteUnderlay designers, YieldDock). One cache
// directory means a tile downloaded in any view is available offline in
// every other view; the providers repository is disabled so the plugin
// never resolves provider metadata online or evicts "obsolete" tiles.
import QtQuick
import QtCore
import QtLocation

Plugin {
    id: satPlugin
    name: "osm"

    function cacheDir() {
        var path = decodeURIComponent(StandardPaths.writableLocation(StandardPaths.CacheLocation).toString())
        if (path.indexOf("file://") === 0)
            path = path.substring(7)
        if (/^\/[A-Za-z]:/.test(path))
            path = path.substring(1)
        return path + "/sat-tiles"
    }

    parameters: [
        PluginParameter {
            name: "osm.mapping.providersrepository.disabled"
            value: true
        },
        PluginParameter {
            name: "osm.mapping.cache.directory"
            value: satPlugin.cacheDir()
        },
        PluginParameter {
            name: "osm.mapping.cache.disk.size"
            value: 512
        },
        PluginParameter {
            name: "osm.mapping.cache.memory.size"
            value: 32
        },
        PluginParameter {
            name: "osm.mapping.cache.texture.size"
            value: 64
        },
        PluginParameter {
            // http, not https: the Android APK ships no OpenSSL (libssl_3/libcrypto_3),
            // so TLS fails there and no tiles load.
            name: "osm.mapping.host"
            value: "http://mt1.google.com/vt/lyrs=s&x=%x&y=%y&z=%z"
        },
        PluginParameter {
            name: "osm.mapping.custom.host"
            value: "http://mt1.google.com/vt/lyrs=s&x=%x&y=%y&z=%z"
        },
        PluginParameter {
            name: "osm.useragent"
            value: "QtAgOpenGPS/1.0"
        },
        PluginParameter {
            name: "osm.mapping.prefetching_style"
            value: "TwoNeighbourLayers"
        },
        PluginParameter {
            name: "osm.mapping.custom.mapcopyright"
            value: "Google"
        },
        PluginParameter {
            name: "osm.mapping.custom.datacopyright"
            value: "Google"
        }
    ]
}