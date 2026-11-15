# Tramlines + Tramline Implementation Plan

## Architecture

Each tool = 3 layers:
```
C++ Logic Class  <->  QML Interface Singleton  <->  QML UI (Popup)
FormTramLine           TramInterface                TramLinesEditor.qml / TramLineDesigner.qml
```

Rendering:
- 3D field: QSG nodes (TramNode with ThickLineMaterial)
- 2D editors: QML Shape + ShapePath + PathPolyline

## Implementation Steps

### Step 1: TramInterface (QML Bridge)
- Files: backend/traminterface.h, backend/traminterface.cpp
- Pattern: identical to HeadlandInterface/HeadacheInterface
- Properties: passes, tramWidth, alpha, generateMode, displayMode, isOuter, zoom, sX, sY, vehiclePoint, currentLineIndex, lineCount
- Models: boundaryLineModel (FenceLineModel), tramLineModel (FenceLineModel), guidanceLineModel (FenceLineModel)
- Signals: load, close, saveExit, buildTram, buildTramBnd, setMode, setPasses, setAlpha, swapAB, deleteAllTrams, mouseClicked, mouseDragged, cycleForward, cycleBackward, addLines, cancelTouch, updateLines

### Step 2: TramLinesEditor.qml Wiring
- File: qml/TramLinesEditor.qml (complete rewrite)
- Pattern: identical to HeadlandDesigner.qml
- Layout: left=renderer (boundary+tram lines via Shape), right=buttons (mode, passes, swap, alpha, save/close)

### Step 3: TramIndicators.qml Fix
- File: qml/TramIndicators.qml
- Uncomment toggle() function
- Bind to CTram isLeftManualOn / isRightManualOn

### Step 4: ConfigTrams.qml Completion
- File: qml/config/ConfigTrams.qml
- Add tram_passes SpinBox
- Add tool_isTramOuterInverted toggle

### Step 5: FormTramLine C++ Logic Class
- Files: formtramline.h, formtramline.cpp
- Pattern: identical to FormHeadland/FormHeadache
- Port algorithms from AgOpenGPS FormTramLine.cs:
  - LoadAndFixLines(): copy visible tracks to gTemp
  - BuildTram(): dispatcher for AB/Curve
  - BuildABTram(): AB line tram generation
  - BuildCurveTram(): Curve tram generation
  - 3-click cut tool
  - Viewport/projection

### Step 6: TramLineDesigner.qml Advanced Builder
- File: qml/TramLineDesigner.qml
- Pattern: identical to HeadAcheDesigner.qml
- Layout: left=renderer (boundary+guidance+tram lines), right=controls (navigation, generation, save)

### Step 7: Interactive Cut Tool (3-click)
- In FormTramLine: ptA→ptB→side selection
- Cross product for side determination
- GetLineIntersection for segment-segment test
- Remove points on chosen side of each tram line

### Step 8: TramProperties + TramNode (QSG 3D)
- Files: scenegraph/tramproperties.h/.cpp, scenegraph/tramnode.h/.cpp
- Pattern: identical to TracksProperties/TracksNode
- TramProperties: tramLines, tramBndOuter, tramBndInner, visible, tramColor, alpha
- TramNode: thick line rendering with ThickLineMaterial

### Step 9: FieldViewNode Integration
- Add TramNode to FieldViewNode hierarchy (after tracksNode)
- Wire TramProperties to FieldViewItem
- Feed data from CTram in CalculatePositionHeading()

### Step 10: MainWindow + FieldToolsMenu Integration
- Add TramLineDesigner.qml Popup to MainWindow.qml
- Add "Tram Line Builder" menu entry to FieldToolsMenu.qml
- Wire FormTramLine signals in formgps_ui.cpp

### Step 11: CTram Modernization
- Replace setContextProperty("tram", &tram) with qmlRegisterSingletonInstance
