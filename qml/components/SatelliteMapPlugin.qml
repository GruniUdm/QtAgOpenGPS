// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Phase 2: single shared "aog" plugin for all satellite map views
// (BoundaryOSM, SatelliteUnderlay designers, YieldDock). Tiles are cached in
// the shared GeoPackage `tiles` table, so a tile downloaded in any view is
// available offline in every other view. No providers repository, no flat
// file cache.
import QtQuick
import QtCore
import QtLocation

Plugin {
    id: satPlugin
    name: "aog"

    parameters: [
        PluginParameter {
            // http, not https: the Android APK ships no OpenSSL (libssl_3/libcrypto_3),
            // so TLS fails there and no tiles load.
            name: "aog.mapping.host"
            value: "http://mt1.google.com/vt/lyrs=s&x=%x&y=%y&z=%z"
        },
        PluginParameter {
            name: "aog.mapping.cache.disk.size"
            value: 512
        },
        PluginParameter {
            name: "aog.mapping.cache.memory.size"
            value: 32
        },
        PluginParameter {
            name: "aog.mapping.cache.texture.size"
            value: 64
        },
        PluginParameter {
            name: "aog.useragent"
            value: "QtAgOpenGPS/1.0"
        },
        PluginParameter {
            name: "aog.mapping.prefetching_style"
            value: "TwoNeighbourLayers"
        }
    ]
}