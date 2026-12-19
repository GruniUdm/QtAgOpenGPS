# Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
# SPDX-License-Identifier: GNU General Public License v3.0 or later
# CMake 3.22 ships with Ubuntu 22.04
# CMake 3.27 and QtCreator 12 recommended
cmake_minimum_required(VERSION 3.22)

# Compiler cache for faster rebuilds (must be before project())
# sccache supports GCC, Clang, and MSVC; ccache supports GCC and Clang
find_program(SCCACHE_PROGRAM sccache
    HINTS "$ENV{HOME}/.cargo/bin" "$ENV{USERPROFILE}/.cargo/bin"
)
find_program(CCACHE_PROGRAM ccache)
if(SCCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER ${SCCACHE_PROGRAM})
    set(CMAKE_CXX_COMPILER_LAUNCHER ${SCCACHE_PROGRAM})
    message(STATUS "Using sccache: ${SCCACHE_PROGRAM}")
elseif(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
    set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE_PROGRAM})
    message(STATUS "Using ccache: ${CCACHE_PROGRAM}")
endif()

# Remove _cmake suffix when the .pro is removed.  Added here for clarity
project(QtAgOpenGPS
    VERSION 0.0
    HOMEPAGE_URL https://github.com/torriem/QtAgOpenGPS
    LANGUAGES CXX
)

# Configure project options
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOMOC ON)  # Required for automatic QML_ELEMENT/QML_SINGLETON registration

# Build options
option(USE_PCH "Use precompiled headers for faster compilation" ON)

# Cross-compilation: Set host Qt path for tools when cross-compiling
# This allows CMake to find host tools (like Qt6WidgetsTools) on Fedora
# while using MinGW Qt6 libraries for the Windows target
# Check for MinGW cross-compilation by looking at the compiler
if((CMAKE_CXX_COMPILER MATCHES "mingw" OR CMAKE_CROSSCOMPILING) AND NOT QT_HOST_PATH)
    set(QT_HOST_PATH "/usr" CACHE PATH "Path to host Qt installation")
    message("Cross-compiling detected: QT_HOST_PATH set to ${QT_HOST_PATH}")
endif()

# MinGW-specific compiler flags for large object files
# -Wa,-mbig-obj: Allow assembler to handle large object files with many sections
# This is required for SettingsManager with Q_OBJECT_BINDABLE_PROPERTY which
# generates >65,536 sections in the object file
if(MINGW)
    add_compile_options(-Wa,-mbig-obj)
    message("MinGW: -Wa,-mbig-obj flag enabled for large object files")

    # Increase stack size to 8MB (default is 2MB on MinGW)
    # Required for large Qt resource initialization
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--stack,8388608")
    message("MinGW: Stack size increased to 8MB for large resource initialization")
endif()

# MSVC-specific compiler flags
# /bigobj: Required for SettingsManager with 389 Q_OBJECT_BINDABLE_PROPERTY
# Phase 6.0: Qt6 property system generates >65,536 sections (MSVC default limit)
# /bigobj extends limit to 4,294,967,296 sections (COFF extended format)
if(MSVC)
    add_compile_options(/bigobj)
    message("MSVC: /bigobj flag enabled for large object files (SettingsManager)")

    # Increase stack size to 8MB (default is 1MB)
    # Required for large Qt resource initialization (qrc files with embedded resources)
    # The qrc_QtAgOpenGPS_raw_res_0.cpp file (89MB) has global object constructors
    # that call qRegisterResourceData() before main(), which can exhaust the stack
    #set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /STACK:8388608")
    #message("MSVC: Stack size increased to 8MB for large resource initialization")

    # Optional: Enable debug symbols for profiling even in Release builds
    # Uncomment these lines when creating profiler builds:
    # set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /Zi")
    # set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF")
    # message("MSVC: Debug symbols enabled in Release for profiling")
endif()

# Android-specific linker flags
if(ANDROID)
    # Increase stack size to 8MB (default is 1MB on Android)
    # Required for large Qt resource initialization (qrc files with embedded resources)
    # The qrc_QtAgOpenGPS_raw_res_0.cpp file (89MB) has global object constructors
    # that call qRegisterResourceData() before main(), which can exhaust the stack
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,-z,stack-size=8388608")
    message("Android: Stack size increased to 8MB for large resource initialization")
endif()

# Find required libraries
#find_package(Qt6 REQUIRED COMPONENTS Core)
 find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets) #used only for opengl ?
 find_package(Qt6 REQUIRED COMPONENTS Gui)
 find_package(Qt6 REQUIRED COMPONENTS SerialPort)
# find_package(Qt6 REQUIRED COMPONENTS OpenGL)
find_package(Qt6 REQUIRED COMPONENTS Quick)
find_package(Qt6 REQUIRED COMPONENTS QuickWidgets) #used only for opengl ?
find_package(Qt6 REQUIRED COMPONENTS Network)
find_package(Qt6 REQUIRED COMPONENTS Multimedia)
find_package(Qt6 REQUIRED COMPONENTS LinguistTools) #for i18n internationalization support
find_package(Qt6 REQUIRED COMPONENTS Bluetooth)
find_package(Qt6 REQUIRED COMPONENTS Network)
find_package(Qt6 REQUIRED COMPONENTS ShaderTools)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(Qt6 REQUIRED COMPONENTS Positioning)
find_package(Qt6 REQUIRED COMPONENTS PositioningQuick)
find_package(Qt6 REQUIRED COMPONENTS Location)
# LocationPrivate is a separate package in Qt 6.9 but bundled into Location in
# 6.8 (the cross-build target). QUIET keeps both working; Qt6::LocationPrivate
# is defined either way.
find_package(Qt6 QUIET COMPONENTS LocationPrivate)
find_package(Qt6 REQUIRED COMPONENTS Sql)



# Add Qt policies
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

# Qt standard project setup with internationalization support
qt_standard_project_setup(REQUIRES 6.8
    I18N_SOURCE_LANGUAGE en
    I18N_TRANSLATED_LANGUAGES en fr ru sr de hi kz pt
)

# Because modules are not in top folder//
    set(QT_QML_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/)

    # Configure QML import paths for Qt Creator and Qt Design Studio
    set(QML_IMPORT_PATH
        ${CMAKE_SOURCE_DIR}
        ${CMAKE_BINARY_DIR}
        ${QT_QML_OUTPUT_DIRECTORY}
        CACHE STRING "Import paths for Qt Creator's code model"
        FORCE
    )

    # Configure Designer-specific import paths
    set(QML_DESIGNER_IMPORT_PATH
        ${CMAKE_BINARY_DIR}
        CACHE STRING "Import paths for Qt Design Studio designer mode"
        FORCE
    )
# //



# Create the executable
qt_add_executable(QtAgOpenGPS
    main.cpp
    # Windows resource file for application icon
    QtAgOpenGPS.rc
    # agopengps.qrc removed - resources now handled by qt_add_qml_module
    # $<$<NOT:$<BOOL:${LOCAL_QML}>>:agopengps.qrc>
    # Phase 6.0.19: SettingsManager Qt6 Pure Architecture with generated files
    classes/settingsmanager.h classes/settingsmanager.cpp
    classes/settingsmanager_macros.h
    classes/settingsmanager_properties.h
    classes/settingsmanager_members.h
    # NOTE: settingsmanager_implementations.cpp is INCLUDED in settingsmanager.cpp, not compiled separately
    classes/vehiclebrands.h classes/vehiclebrands.cpp
    btnenum.h
    common.h
    formgps.h formgps.cpp
    formgps_classcallbacks.cpp
    formgps_opengl.cpp
    formgps_position.cpp
    formgps_saveopen.cpp

    formgps_settings.cpp
    formgps_sim.cpp

    formgps_ui.cpp
    formgps_ui_boundary.cpp
    formgps_ui_field.cpp
    formgps_ui_vehicle.cpp
    formheadache.h formheadache.cpp
    formheadland.h formheadland.cpp
    formtramline.h formtramline.cpp
    formcoveragepath.h formcoveragepath.cpp
    glutils.h glutils.cpp
    qmlutil.h
    setter.h

    pch.h

    classes/cabcurve.h classes/cabcurve.cpp
    classes/cabline.h classes/cabline.cpp
    classes/cahrs.h classes/cahrs.cpp
    classes/cboundary.h classes/cboundary.cpp
    classes/cboundarylist.h classes/cboundarylist.cpp
    classes/ccontour.h classes/ccontour.cpp
    classes/cdubins.h classes/cdubins.cpp
    classes/coverageplanner.h classes/coverageplanner.cpp
    classes/cfence.cpp
    classes/cfielddata.h classes/cfielddata.cpp
    classes/chead.cpp
    classes/cheadline.h classes/cheadline.cpp
    classes/cnmea.h classes/cnmea.cpp
    classes/cpatches.h classes/cpatches.cpp
    classes/cpgn.h classes/cpgn.cpp
    classes/csection.h classes/csection.cpp

    classes/ctool.h classes/ctool.cpp
    classes/ctram.h classes/ctram.cpp
    classes/cturn.cpp
    classes/cturnlines.cpp
    classes/cyouturn.h classes/cyouturn.cpp
    classes/glm.h
    classes/vec2.h classes/vec2.cpp
    classes/vec3.h classes/vec3.cpp
    classes/vec4.h classes/vec4.cpp
    classes/vecfix2fix.h
    # LICENSE
     android/AndroidManifest.xml
    # android/build.gradle
    # android/gradle.properties
    # android/gradle/wrapper/gradle-wrapper.jar
    # android/gradle/wrapper/gradle-wrapper.properties
    # android/gradlew
    # android/gradlew.bat
    # android/res/values/libs.xml
    # android/res/xml/qtprovider_paths.xml
    classes/agioservice.cpp
    classes/androidgnsssource.cpp
    classes/pgnparser.cpp
    classes/satellitemodel.cpp
    classes/ctraffic.cpp
    classes/ntripworker.cpp
    classes/ctrack.cpp
    classes/ctrackdrawer.cpp
    classes/cvehicle.cpp
)

target_compile_definitions(QtAgOpenGPS PRIVATE QT_QML_DEBUG)



if(ANDROID)
    set(LOCAL_QML OFF)
    message("Local QML is off on Android")
else()
    option(LOCAL_QML "Load QML from disc instead of compiling them in.")
endif()

# Option to enable console window on Windows (useful for debugging)
# Set to OFF to see console output (qDebug, std::cout, etc.)
option(WIN32_EXECUTABLE "Build as Windows GUI application (no console)" ON)

if(NOT LOCAL_QML AND NOT ANDROID)
    message("Local QML is off. Turn on for faster QML development")
    message("See https://github.com/torriem/QtAgOpenGPS/wiki/Building-QtAgOpenGPS-without-compiling-resources-with-QMake for more information")
endif()

###### Handling Local QML Handling QML in module in LOCAL_QML OFF######
if(NOT LOCAL_QML) #LOCAL_QML OFF or ANDROID

    # Qt Design Studio configuration (from official examples)
    set(QT_QML_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/)
    set(QML_IMPORT_PATH ${QT_QML_OUTPUT_DIRECTORY}
        CACHE STRING "Import paths for Qt Creator's code model"
        FORCE
    )
    # Function to process resource files in a given directory (recursive)
    function(process_files DIR OUT_VAR)
        file(GLOB_RECURSE RESOURCE_FILES "${DIR}/*.*")
        set(REL_PATHS)
        foreach(RESOURCE_FILE ${RESOURCE_FILES})
            file(RELATIVE_PATH REL_PATH "${CMAKE_CURRENT_SOURCE_DIR}" "${RESOURCE_FILE}")
            set_source_files_properties(${RESOURCE_FILE} PROPERTIES
                QT_RESOURCE_ALIAS "${REL_PATH}")
            # message(WARNING "file: ${REL_PATH}")
            list(APPEND REL_PATHS "${REL_PATH}")
        endforeach()
        set(${OUT_VAR} ${REL_PATHS} PARENT_SCOPE)
    endfunction()

    # Process image files in images/ directory
    process_files("${CMAKE_CURRENT_SOURCE_DIR}/images" IMAGE_REL_PATHS)

    # Process shader files in shaders/ directory
    process_files("${CMAKE_CURRENT_SOURCE_DIR}/shaders" SHADER_REL_PATHS)

    # Process sound files in sound/ directory
    process_files("${CMAKE_CURRENT_SOURCE_DIR}/sounds" SOUND_REL_PATHS)

    # message(WARNING "All image relative paths: ${IMAGE_REL_PATHS}")

    # Function to process QML files in a given directory
    function(process_qml_files DIR)
        file(GLOB QML_FILES "${DIR}/*.qml" "${DIR}/*.js")
        set(REL_PATHS)
        foreach(QML_FILE ${QML_FILES})
            if(NOT QML_FILE MATCHES ".*\\.test\\..*\\.qml$")  #Remove *Test*.qml files from the list
                file(RELATIVE_PATH REL_PATH "${CMAKE_CURRENT_SOURCE_DIR}" "${QML_FILE}")
                # Create alias relative to qml/ directory for module structure
                file(RELATIVE_PATH MODULE_REL_PATH "${CMAKE_CURRENT_SOURCE_DIR}/qml" "${QML_FILE}")
                set_source_files_properties(${QML_FILE} PROPERTIES
                    QT_RESOURCE_ALIAS "${MODULE_REL_PATH}")
                #message(WARNING "file QML_FILE: ${QML_FILE}")
                #message(WARNING "file REL_PATH: ${REL_PATH}")
                # Use relative path from project root for qt_add_qml_module
                list(APPEND REL_PATHS "${REL_PATH}")
            endif()
        endforeach()
        set(${ARGV1} ${REL_PATHS} PARENT_SCOPE)
    endfunction()

    # Process QML files for each directory
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml" QML_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/AOG" AOG_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/agio" AGIO_REL_PATHS)
    # process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/agio/components" AGIO_COMPONENTS_REL_PATHS) # DISABLED: Use unified /qml/components instead
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/agio/interfaces" AGIO_INTERFACES_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/boundary" BOUNDARY_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/components" COMPONENTS_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/config" CONFIG_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/config/steercomponents" STEERCOMPONENTS_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/field" FIELD_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/steerconfig" STEERCONFIG_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/tracks" TRACKS_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/recpath" RECPATH_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/wizards" WIZARDS_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/singletons" SINGLETONS_REL_PATHS) #adding singletons
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/yield" YIELD_REL_PATHS)
    process_qml_files("${CMAKE_CURRENT_SOURCE_DIR}/qml/dock" DOCK_REL_PATHS)

    # Combine all relative paths
    set(ALL_REL_PATHS
        ${QML_REL_PATHS}
        ${AOG_REL_PATHS}
        ${AGIO_REL_PATHS}
        # ${AGIO_COMPONENTS_REL_PATHS} # DISABLED: Use unified /qml/components instead
        ${AGIO_INTERFACES_REL_PATHS}
        ${BOUNDARY_REL_PATHS}
        ${COMPONENTS_REL_PATHS}
        ${CONFIG_REL_PATHS}
        ${STEERCOMPONENTS_REL_PATHS}
        ${FIELD_REL_PATHS}
        ${STEERCONFIG_REL_PATHS}
        ${TRACKS_REL_PATHS}
        ${RECPATH_REL_PATHS}
        ${WIZARDS_REL_PATHS}
        ${SINGLETONS_REL_PATHS} # adding singletons relative paths
        ${YIELD_REL_PATHS}
        ${DOCK_REL_PATHS}
    )


    # message(WARNING "All relative paths: ${ALL_REL_PATHS}")

    #add singletons (singletons/ path)
    set_source_files_properties(${SINGLETONS_REL_PATHS}
        PROPERTIES QT_QML_SINGLETON_TYPE TRUE
    )
else() #LOCAL_QML ON
    file(GLOB_RECURSE qml_files "qml/*" "images/*" "sounds/*" "shaders/*")
    add_custom_target(AOGQML SOURCES
        ${qml_files}
    )
    message("Local QML is ON!")
    add_compile_definitions(LOCAL_QML)

endif()

# Qt 6.8 PURE OFFICIAL convention
qt_add_qml_module(QtAgOpenGPS
    URI AOG
    VERSION 1.0
    RESOURCE_PREFIX "/"
    QML_FILES
    ${ALL_REL_PATHS} #all qml files
    SOURCES
    classes/settingsmanager.cpp
    classes/settingsmanager.h
    classes/settingsmanager_macros.h
    classes/settingsmanager_properties.h
    classes/settingsmanager_members.h
    # NOTE: settingsmanager_implementations.cpp is INCLUDED, not compiled separately
    classes/vehiclebrands.cpp
    classes/vehiclebrands.h
    classes/ctrack.cpp
    classes/ctrack.h
    classes/ctrackdrawer.cpp
    classes/cvehicle.cpp
    classes/cvehicle.h
    classes/agioservice.cpp
    classes/agioservice.h
    classes/canbridge.cpp
    classes/canbridge.h
    classes/androidgnsssource.cpp
    classes/androidgnsssource.h
    # Phase 6.0.21: GPSWorker removed (useless thread - no I/O)
    classes/pgnparser.cpp
    classes/pgnparser.h
    classes/ctraffic.cpp
    classes/ctraffic.h
    classes/ntripworker.cpp
    classes/ntripworker.h
    # Phase 6.0.24: udpworker removed (event-driven QUdpSocket in main thread)
    classes/qtserialdevice.h classes/qtserialdevice.cpp

    RESOURCES
    ${IMAGE_REL_PATHS}
    ${SHADER_REL_PATHS}
    ${SOUND_REL_PATHS}
    RESOURCES android/AndroidManifest.xml android/build.gradle android/res/values/libs.xml android/res/xml/qtprovider_paths.xml android/gradle.properties android/gradlew android/gradlew.bat
    SOURCES backend/backend.h backend/backend.cpp
    SOURCES backend/brightnesscontroller.h backend/brightnesscontroller.cpp
    SOURCES backend/screenbrightness.h backend/screenbrightness.cpp
    SOURCES backend/guidance.h backend/guidance.cpp
    SOURCES simpleproperty.h
    #SOURCES globals.h globals.cpp

    SOURCES backend/mainwindowstate.h backend/mainwindowstate.cpp
    SOURCES backend/autosteerarm.h backend/autosteerarm.cpp
    SOURCES backend/boundaryinterface.h backend/boundaryinterface.cpp
    SOURCES backend/fieldinterface.h backend/fieldinterface.cpp
    SOURCES backend/fieldinfo.h backend/fieldinfo.cpp
    SOURCES backend/fieldstore.h backend/fieldstore.cpp
    SOURCES backend/legacyfieldimport.h backend/legacyfieldimport.cpp
    SOURCES formgps_store.cpp
    SOURCES backend/headlandinterface.h backend/headlandinterface.cpp
    SOURCES backend/headacheinterface.h backend/headacheinterface.cpp
    SOURCES backend/traminterface.h backend/traminterface.cpp
    SOURCES backend/coveragepathinterface.h backend/coveragepathinterface.cpp
    SOURCES backend/flagsinterface.h backend/flagsinterface.cpp
    SOURCES backend/recordedpath.h backend/recordedpath.cpp
    SOURCES backend/recordedpathinterface.h backend/recordedpathinterface.cpp
    SOURCES backend/siminterface.h backend/siminterface.cpp
    SOURCES backend/tool.h backend/tool.cpp
    SOURCES backend/tools.h backend/tools.cpp
    SOURCES backend/sectionstate.h
    SOURCES backend/fixframe.h
    SOURCES backend/modulecomm.h backend/modulecomm.cpp
    SOURCES backend/blockage.h backend/blockage.cpp backend/blockageworker.h backend/blockageworker.cpp
    SOURCES backend/ratecontrol.h backend/ratecontrol.cpp
    SOURCES backend/ploughcontrol.h backend/ploughcontrol.cpp
    SOURCES backend/yield.h backend/yield.cpp backend/areagrid.h backend/areagrid.cpp
    SOURCES backend/steerconfig.h backend/steerconfig.cpp
    SOURCES backend/camera.h backend/camera.cpp
    SOURCES backend/rtspvideoplayer.h backend/rtspvideoplayer.cpp
    SOURCES backend/worldgrid.h backend/worldgrid.cpp
    SOURCES backend/serverimportservice.h backend/serverimportservice.cpp
    SOURCES backend/sectionproperties.h backend/sectionproperties.cpp
    SOURCES backend/layerservice.h backend/layerservice.cpp
    SOURCES backend/deviceinterface.h backend/deviceinterface.cpp
    SOURCES backend/deviceconnection.h backend/deviceconnection.cpp
    SOURCES backend/devicemanager.h backend/devicemanager.cpp
    SOURCES classes/bluetoothserialdevice.h classes/bluetoothserialdevice.cpp
    SOURCES classes/bluetoothscanner.h classes/bluetoothscanner.cpp
    SOURCES classes/androidpermissionflow.h classes/androidpermissionflow.cpp
    SOURCES classes/devicefactory.h classes/devicefactory.cpp
    SOURCES classes/androidserial/androidserialport.h classes/androidserial/androidserialport.cpp
    SOURCES classes/androidserial/androidcanserialport.h classes/androidserial/androidcanserialport.cpp
    SOURCES classes/androidserial/androidserialportinfo.h classes/androidserial/androidserialportinfo.cpp
    SOURCES models/recordedpathmodel.h models/recordedpathmodel.cpp
    SOURCES models/fencelinemodel.h models/fencelinemodel.cpp
    SOURCES models/flagmodel.h models/flagmodel.cpp
    SOURCES models/blockagemodel.h models/blockagemodel.cpp
    SOURCES models/ploughmodel.h models/ploughmodel.cpp
    SOURCES models/sectionbuttonsmodel.h models/sectionbuttonsmodel.cpp
    SOURCES models/toolswithsectionsmodel.h models/toolswithsectionsmodel.cpp
    SOURCES models/rcmodel.h models/rcmodel.cpp
    SOURCES backendaccess.h

    #scenegraph geometry and texture helpers and types
    SOURCES scenegraph/aoggeometry.h scenegraph/aoggeometry.cpp
    SOURCES scenegraph/texturefactory.h scenegraph/texturefactory.cpp
    SOURCES scenegraph/layertypes.h

    #scenegraph materials
    SOURCES scenegraph/aogmaterial.h scenegraph/aogmaterial.cpp
    SOURCES scenegraph/materials.h scenegraph/materials.cpp
    SOURCES scenegraph/thicklinematerial.h scenegraph/thicklinematerial.cpp
    SOURCES scenegraph/thicklinecolorsmaterial.h scenegraph/thicklinecolorsmaterial.cpp
    SOURCES scenegraph/dashedthicklinematerial.h scenegraph/dashedthicklinematerial.cpp
    SOURCES scenegraph/roundpointsizematerial.h scenegraph/roundpointsizematerial.cpp

    #scenegraph QML properties objects
    SOURCES scenegraph/cameraproperties.h scenegraph/cameraproperties.cpp
    SOURCES scenegraph/gridproperties.h scenegraph/gridproperties.cpp
    SOURCES scenegraph/fieldsurfaceproperties.h scenegraph/fieldsurfaceproperties.cpp
    SOURCES scenegraph/vehicleproperties.h scenegraph/vehicleproperties.cpp
    SOURCES scenegraph/toolsproperties.h scenegraph/toolsproperties.cpp
    SOURCES scenegraph/boundaryproperties.h scenegraph/boundaryproperties.cpp
    SOURCES scenegraph/boundariesproperties.h scenegraph/boundariesproperties.cpp
    SOURCES scenegraph/tracksproperties.h scenegraph/tracksproperties.cpp
    SOURCES scenegraph/tramproperties.h scenegraph/tramproperties.cpp
    SOURCES scenegraph/flagproperties.h scenegraph/flagproperties.cpp
    SOURCES scenegraph/lineproperties.h scenegraph/lineproperties.cpp
    SOURCES scenegraph/layersproperties.h scenegraph/layersproperties.cpp
    SOURCES scenegraph/recordedpathproperties.h scenegraph/recordedpathproperties.cpp

    #scenegraph items and nodes
    SOURCES scenegraph/fieldviewitem.h scenegraph/fieldviewitem.cpp
    SOURCES scenegraph/fieldsurfacenode.h scenegraph/fieldsurfacenode.cpp
    SOURCES scenegraph/gridnode.h scenegraph/gridnode.cpp
    SOURCES scenegraph/vehiclenode.h scenegraph/vehiclenode.cpp
    SOURCES scenegraph/boundariesnode.h scenegraph/boundariesnode.cpp
    SOURCES scenegraph/textnode.h scenegraph/textnode.cpp
    SOURCES scenegraph/dotsnode.h scenegraph/dotsnode.cpp
    SOURCES scenegraph/toolsnode.h scenegraph/toolsnode.cpp
    SOURCES scenegraph/tracksnode.h scenegraph/tracksnode.cpp
    SOURCES scenegraph/tramnode.h scenegraph/tramnode.cpp
    SOURCES scenegraph/flagnode.h scenegraph/flagnode.cpp
    SOURCES scenegraph/recordedpathnode.h scenegraph/recordedpathnode.cpp
    SOURCES scenegraph/layersnode.h scenegraph/layersnode.cpp
)

###### End Script of Handling QML in module ######

###### Precompiled Headers ######

# Precompiled headers for faster compilation (Qt and standard library headers)
# Disable with: cmake -DUSE_PCH=OFF
if(USE_PCH)
    target_precompile_headers(QtAgOpenGPS PRIVATE pch.h)
    message(STATUS "Precompiled headers enabled")
endif()

###### End Precompiled Headers ######

###### Script for Translation ######

# Set the output directory for the QM files
if(ANDROID)
    # Android requires QM files to be in the assets directory
    set(QM_OUTPUT_DIR "${CMAKE_BINARY_DIR}/android-build-QtAgOpenGPS/assets/i18n")
else()
    set(QM_OUTPUT_DIR "${CMAKE_BINARY_DIR}/i18n")
endif()

# Find all TS translation files
file(GLOB TS_FILES "${CMAKE_CURRENT_SOURCE_DIR}/i18n/*.ts")
set_source_files_properties(${TS_FILES} PROPERTIES OUTPUT_LOCATION "${QM_OUTPUT_DIR}")

# process all TS files (lupdate and lrelease)
qt_add_translations(QtAgOpenGPS
    RESOURCE_PREFIX /qt/qml/AOG/i18n
    TS_FILE_BASE qml
    TS_FILE_DIR i18n
)
message("Translation path for QM files: ${QM_OUTPUT_DIR}")

###### End script for Translation ######

# show some of our mockup files in the project tree without compiling it
set(qml_mockup_files
    qml/AOG/qmldir
    qml/AOG/MockAOGRenderer.qml
    # Interface module mocks removed - now using QML_SINGLETON + QML_ELEMENT
    qml/Settings/qmldir
    qml/Settings/MockSettings.qml
)

add_custom_target(MockQML SOURCES ${qml_mockup_files})

# Show documentation files in claudedocs/ in the project tree without compiling them
file(GLOB_RECURSE claudedocs_files "claudedocs/*.md" "claudedocs/*.txt")
file(GLOB_RECURSE docs_files "docs/*")
add_custom_target(Documentation SOURCES
    ${claudedocs_files}
    ${docs_files}
    TODO.md
    README.md
    README_TRANSLATIONS.md
)


# Where to look for header files
target_include_directories(QtAgOpenGPS PRIVATE
    .
    classes
    backend
    models
    scenegraph
)

# Clipper2 polygon offsetting for the coverage path planner (vendored, BSL-1.0)
add_library(clipper2 STATIC
    thirdparty/clipper2/src/clipper.engine.cpp
    thirdparty/clipper2/src/clipper.offset.cpp
    thirdparty/clipper2/src/clipper.rectclip.cpp
)
target_include_directories(clipper2 PUBLIC thirdparty/clipper2/include)
set_target_properties(clipper2 PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Phase 2: GeoPackage-backed QtLocation plugin "aog", built as a static plugin.
# QT_STATICPLUGIN is scoped to this target only so the rest of the app still
# loads shared Qt plugins (e.g. the QSQLITE driver) normally.
add_library(aoggeoplugin STATIC
    backend/aogtiles/aogtilecache.cpp
    backend/aogtiles/aogtilefetcher.cpp
    backend/aogtiles/aogtileengine.cpp
    backend/aogtiles/aoggeoplugin.cpp
)
set_target_properties(aoggeoplugin PROPERTIES AUTOMOC ON POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(aoggeoplugin PRIVATE QT_STATICPLUGIN)
target_include_directories(aoggeoplugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/backend)
target_link_libraries(aoggeoplugin PRIVATE Qt6::Core Qt6::Gui Qt6::Network Qt6::LocationPrivate Qt6::Sql)

# Regression test for the coverage path planner (desktop only)
option(AOG_BUILD_TESTS "Build the coverage planner regression test" OFF)
if(AOG_BUILD_TESTS AND NOT ANDROID)
    enable_testing()
    add_executable(coverageplanner_test
        tests/coverageplanner_test.cpp
        classes/coverageplanner.cpp
    )
    target_include_directories(coverageplanner_test PRIVATE classes)
    target_link_libraries(coverageplanner_test PRIVATE clipper2 Qt6::Core)
    add_test(NAME coverageplanner COMMAND coverageplanner_test)

    add_executable(fieldstore_test
        tests/fieldstore_test.cpp
        backend/fieldstore.cpp
        backend/legacyfieldimport.cpp
    )
    target_include_directories(fieldstore_test PRIVATE backend)
    # fieldstore.cpp dissolves coverage with Clipper2
    target_link_libraries(fieldstore_test PRIVATE clipper2 Qt6::Core Qt6::Sql)
    add_test(NAME fieldstore COMMAND fieldstore_test)

    add_executable(areagrid_test
        tests/areagrid_test.cpp
        backend/areagrid.cpp
    )
    target_include_directories(areagrid_test PRIVATE backend)
    target_link_libraries(areagrid_test PRIVATE Qt6::Core)
    add_test(NAME areagrid COMMAND areagrid_test)

    add_executable(yieldwindow_test
        tests/yieldwindow_test.cpp
    )
    target_include_directories(yieldwindow_test PRIVATE backend)
    target_link_libraries(yieldwindow_test PRIVATE Qt6::Core)
    add_test(NAME yieldwindow COMMAND yieldwindow_test)

    add_executable(settingsmanager_test
        tests/settingsmanager_test.cpp
        classes/settingsmanager.cpp
        backend/fieldstore.cpp
        backend/legacyfieldimport.cpp
    )
    target_include_directories(settingsmanager_test PRIVATE . classes backend)
    target_link_libraries(settingsmanager_test PRIVATE clipper2 Qt6::Core Qt6::Gui Qt6::Qml Qt6::Sql)
    add_test(NAME settingsmanager COMMAND settingsmanager_test)

    add_executable(autosteerarm_test
        tests/autosteerarm_test.cpp
        backend/autosteerarm.cpp
    )
    target_include_directories(autosteerarm_test PRIVATE backend)
    target_link_libraries(autosteerarm_test PRIVATE Qt6::Core)
    add_test(NAME autosteerarm COMMAND autosteerarm_test)
endif()

# Low-latency RTSP player (FFmpeg)
set(AOG_FFMPEG_LIBRARY_DIR "" CACHE PATH "Directory containing FFmpeg libraries")
set(_aog_ffmpeg_vendored "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/ffmpeg/include")

if(NOT DEFINED AOG_FFMPEG_INCLUDE_DIR OR AOG_FFMPEG_INCLUDE_DIR STREQUAL "")
    if(CMAKE_CROSSCOMPILING AND NOT ANDROID)
        find_path(_AOG_FFMPEG_INCLUDE_DIR libavformat/avformat.h
            HINTS "${CMAKE_SYSROOT}/usr/include/${CMAKE_LIBRARY_ARCHITECTURE}"
                  "${CMAKE_SYSROOT}/usr/include")
    elseif(EXISTS "${_aog_ffmpeg_vendored}/libavformat/avformat.h")
        set(_AOG_FFMPEG_INCLUDE_DIR "${_aog_ffmpeg_vendored}")
    else()
        find_path(_AOG_FFMPEG_INCLUDE_DIR libavformat/avformat.h)
    endif()
    if(_AOG_FFMPEG_INCLUDE_DIR)
        set(AOG_FFMPEG_INCLUDE_DIR "${_AOG_FFMPEG_INCLUDE_DIR}" CACHE PATH "FFmpeg include directory" FORCE)
    endif()
endif()

if(CMAKE_CROSSCOMPILING AND NOT ANDROID)
    find_library(AOG_AVFORMAT_LIBRARY NAMES avformat
        HINTS "${CMAKE_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}")
    find_library(AOG_AVCODEC_LIBRARY NAMES avcodec
        HINTS "${CMAKE_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}")
    find_library(AOG_AVUTIL_LIBRARY NAMES avutil
        HINTS "${CMAKE_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}")
    find_library(AOG_SWSCALE_LIBRARY NAMES swscale
        HINTS "${CMAKE_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}")
    find_library(AOG_SWRESAMPLE_LIBRARY NAMES swresample
        HINTS "${CMAKE_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}")
else()
    get_filename_component(_aog_qt_prefix "${Qt6_DIR}/../../.." ABSOLUTE)
    find_library(AOG_AVFORMAT_LIBRARY NAMES avformat
        HINTS "${AOG_FFMPEG_LIBRARY_DIR}" "${_aog_qt_prefix}/lib" NO_DEFAULT_PATH)
    find_library(AOG_AVCODEC_LIBRARY NAMES avcodec
        HINTS "${AOG_FFMPEG_LIBRARY_DIR}" "${_aog_qt_prefix}/lib" NO_DEFAULT_PATH)
    find_library(AOG_AVUTIL_LIBRARY NAMES avutil
        HINTS "${AOG_FFMPEG_LIBRARY_DIR}" "${_aog_qt_prefix}/lib" NO_DEFAULT_PATH)
    find_library(AOG_SWSCALE_LIBRARY NAMES swscale
        HINTS "${AOG_FFMPEG_LIBRARY_DIR}" "${_aog_qt_prefix}/lib" NO_DEFAULT_PATH)
    find_library(AOG_SWRESAMPLE_LIBRARY NAMES swresample
        HINTS "${AOG_FFMPEG_LIBRARY_DIR}" "${_aog_qt_prefix}/lib" NO_DEFAULT_PATH)
endif()

if(NOT AOG_FFMPEG_INCLUDE_DIR OR NOT AOG_AVFORMAT_LIBRARY OR NOT AOG_AVCODEC_LIBRARY
   OR NOT AOG_AVUTIL_LIBRARY OR NOT AOG_SWSCALE_LIBRARY OR NOT AOG_SWRESAMPLE_LIBRARY)
    message(FATAL_ERROR "FFmpeg headers/libraries not found for the RTSP player. "
                        "Set AOG_FFMPEG_INCLUDE_DIR and AOG_FFMPEG_LIBRARY_DIR.")
endif()

target_include_directories(QtAgOpenGPS PRIVATE "${AOG_FFMPEG_INCLUDE_DIR}")

# QtAgIO QML module disabled - migrated to qml/agio/ in Phase 4.2
# add_subdirectory(QtAgIO)
# Libraries to link
target_link_libraries(QtAgOpenGPS PRIVATE
    clipper2
    aoggeoplugin
    ${AOG_AVFORMAT_LIBRARY}
    ${AOG_AVCODEC_LIBRARY}
    ${AOG_AVUTIL_LIBRARY}
    ${AOG_SWSCALE_LIBRARY}
    ${AOG_SWRESAMPLE_LIBRARY}
    # QtAgIO  # QML module disabled - sources integrated in Phase 4.2
    Qt6::Core
    Qt6::Widgets
    Qt6::Gui
#   Qt6::OpenGL
    Qt6::Quick
    Qt6::QuickWidgets
    Qt6::Network
    Qt6::Multimedia
    Qt6::SerialPort
    Qt6::Bluetooth
    Qt6::Positioning
    Qt6::PositioningQuick
    Qt6::Location
    Qt6::LocationPrivate
    Qt6::Sql
)

# ============================================================================
# QRhi Shader Compilation
# ============================================================================
# Automatically compile GLSL shaders to .qsb format for cross-platform use
# The .qsb files contain compiled shaders for: OpenGL, Vulkan, Metal, Direct3D
#
# Shaders are compiled for:
#   - GLSL 100 ES (OpenGL ES 2.0 / WebGL)
#   - GLSL 300 ES (OpenGL ES 3.0)
#   - GLSL 150 (OpenGL 3.2 core)
#   - HLSL 5.0 (Direct3D 11)
#   - MSL 1.2 (Metal - macOS/iOS)
#
# Output .qsb files are embedded in resources at build time
# ============================================================================

qt_add_shaders(QtAgOpenGPS "rhi_shaders"
    PREFIX "/AOG"
    GLSL "100es,300es,140,150"
    HLSL 50
    MSL 12
    FILES
        shaders/color_vshader.vert
        shaders/color_fshader.frag
        shaders/colors_vshader.vert
        shaders/colors_fshader.frag
        shaders/colortex_vshader.vert
        shaders/colortex_fshader.frag
        shaders/thickline.vert
        shaders/thickline.frag
        shaders/thicklinecolors.vert
        shaders/thicklinecolors.frag
        shaders/dashedthickline.vert
        shaders/dashedthickline.frag
        shaders/roundpointsize.frag
        shaders/roundpointsize.vert
)

# Compile defines
target_compile_definitions(QtAgOpenGPS PRIVATE
    QT_DEPRECATED_WARNINGS
)

set_target_properties(QtAgOpenGPS PROPERTIES
    WIN32_EXECUTABLE ${WIN32_EXECUTABLE}
    MACOSX_BUNDLE TRUE
    QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/android
)

install(TARGETS QtAgOpenGPS
    #BUNDLE  DESTINATION .
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}QtAgOpenGPS"
    LIBRARY DESTINATION "${CMAKE_INSTALL_BINDIR}QtAgOpenGPS"
)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/qmldir
    DESTINATION "${CMAKE_INSTALL_BINDIR}/QtAgOpenGPS"
)

# target_compile_options(QtAgOpenGPS PRIVATE
#     -Wall
#     -Werror
# )

# qt_generate_deploy_qml_app_script(
#     TARGET QtAgOpenGPS
#     OUTPUT_SCRIPT deploy_script
#     MACOS_BUNDLE_POST_BUILD
#     NO_UNSUPPORTED_PLATFORM_ERROR
#     DEPLOY_USER_QML_MODULES_ON_UNSUPPORTED_PLATFORM
# )
# install(SCRIPT ${deploy_script})

add_custom_command(TARGET QtAgOpenGPS POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/icons
        $<TARGET_FILE_DIR:QtAgOpenGPS>/icons
    COMMENT "Copying icons"
)
