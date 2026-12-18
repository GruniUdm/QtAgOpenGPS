#ifndef FORMGPS_H
#define FORMGPS_H

#include <QMainWindow>
#include <QScopedPointer>
#include <memory> // C++17 smart pointers
#include <QProperty> // Qt 6.8 QProperty + BINDABLE
#include <QBindable> // Qt 6.8 QBindable for automatic change tracking
#include <QtQuick/QQuickItem>
#include <QOpenGLFunctions>
#include <QOpenGLTexture>
#include <QUdpSocket>
#include <QElapsedTimer>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QSurfaceFormat>
#include <QOpenGLFramebufferObject>
#include <QOpenGLBuffer>
#include <QQmlApplicationEngine>
#include <QTranslator>
//#include <QSerialPort>
#include "common.h"
#include "vecfix2fix.h"
#include "vec2.h"
#include "vec3.h"
#include "btnenum.h"

#include "cvehicle.h"
#include "ctool.h"
#include "backend/fieldstore.h"
#include "agioservice.h"
#include "pgnparser.h"  // Phase 6.0.21: For ParsedData struct
#include "cboundary.h"
#include "cabline.h"
#include "ctram.h"
#include "cabcurve.h"
#include "cyouturn.h"
#include "cfielddata.h"
#include "cahrs.h"
// CRecordedPath merged into RecordedPath singleton - use RecordedPath::instance()
#include "cheadline.h"
#include "ctrack.h"
#include "formheadland.h"
#include "formheadache.h"
#include "formtramline.h"
#include "formcoveragepath.h"

#include <QVector>
#include <QDateTime>
#include <QColor>
#include <functional>
#include <QDebug>
#include <QMutex>
#include <QFuture>

//forward declare classes referred to below, to break circular
//references in the code
class QOpenGLShaderProgram;
class QQuickCloseEvent;
class QVector3D;

struct PatchBuffer {
    QOpenGLBuffer patchBuffer;
    int length;
};

struct PatchInBuffer {
    int which;
    int offset;
    int length;
};


class FormGPS : public QQmlApplicationEngine
{
    Q_OBJECT

public:
    explicit FormGPS(QWidget *parent = 0);
    ~FormGPS();

    // Yield/geometry snapshot access: the app owns exactly one FormGPS instance
    // (created in main.cpp); the yield backend reads the current tool section
    // geometry through this accessor on the GUI thread.
    static FormGPS *instance();
    static FormGPS *s_instance;

    // ===== Q_PROPERTY GETTERS, SETTERS AND BINDABLES =====
    // Manual declarations for all Rectangle Pattern properties

    // Misc Status
    void setSensorData(int value);
    QBindable<int> bindableSensorData();

    // GPS/IMU Heading - Phase 6.0.20 Task 24 Step 2
    bool isReverseWithIMU() const;
    void setIsReverseWithIMU(bool value);
    QBindable<bool> bindableIsReverseWithIMU();

    // Job Control
    bool isPatchesChangingColor() const;
    void setIsPatchesChangingColor(bool value);
    QBindable<bool> bindableIsPatchesChangingColor();

     /***********************************************
     * Qt-specific things we need to keep track of *
     ***********************************************/
    QLocale locale;
    QSignalMapper *sectionButtonsSignalMapper;
    QTimer *tmrWatchdog;
    QTimer timerGPS;  // Phase 6.0.24: Fixed 40 Hz timer for real GPS mode (like timerSim for simulation)
    QTimer flagsSaveTimer;  // Phase 0.2: debounce Flags.txt rewrites

    /***************************
     * Qt and QML GUI elements *
     ***************************/
    //QQuickView *qmlview;
    QWidget *qmlcontainer;
    QQuickItem *openGLControl;

    //flag context menu and buttons
    QObject *recordedPathInterface;

    //section buttons
    QObject *sectionButton[MAXSECTIONS-1]; //zero based array

    QObject *txtDistanceOffABLine;

    //offscreen GL objects:
    QSurfaceFormat backSurfaceFormat;
    QOpenGLContext backOpenGLContext;
    QOffscreenSurface backSurface;
    std::unique_ptr<QOpenGLFramebufferObject> backFBO; // C++17 RAII - automatic cleanup


    /*******************
     * from FormGPS.cs *
     *******************/
    //The base directory where AgOpenGPS will be stored and fields and vehicles branch from
    QString baseDirectory;

    //current directory of vehicle
    QString vehiclesDirectory, vehicleFileName = "";

    //current directory of tools
    QString toolsDirectory, toolFileName = "";

    //current directory of Environments
    QString envDirectory, envFileName = "";

    //current fields and field directory
    QString fieldsDirectory, currentFieldDirectory, displayFieldName;

    // android directory
    QString androidDirectory = "/storage/emulated/0/Documents/";


    bool leftMouseDownOnOpenGL; //mousedown event in opengl window
    int flagNumberPicked = 0;

    //bool for whether or not a job is active
    bool /*setIsJobStarted(false),*/ isAreaOnRight = true /*, setIsBtnAutoSteerOn(false)*/;

    //if we are saving a file
    bool isSavingFile = false, isLogElevation = false;

    //the currentversion of software
    QString currentVersionStr, inoVersionStr;

    int inoVersionInt = 0;  // Phase 6.0.24 Problem 18: Initialize to prevent garbage

    //create instance of a stopwatch for timing of frames and NMEA hz determination
    QElapsedTimer swFrame;

    double secondsSinceStart = 0.0;  // Phase 6.0.24 Problem 18: Initialize to prevent garbage

    //Time to do fix position update and draw routine
    double gpsHz = 10;

    bool isStanleyUsed = false;

    // Phase 6.0.24 Problem 18: Initialize progress bar values
    int pbarSteer = 0;
    int pbarRelay = 0;
    int pbarUDP = 0;

    double nudNumber = 0;

private:
    // AgIO Service (main thread for zero-latency OpenGL access)
    AgIOService* m_agioService;

    // ⚡ QML Interface Initialization - Delayed to avoid timing issues
    void initializeQMLInterfaces();

    // Geodetic Conversion - Phase 6.0.20 Task 24 Step 3.5
    void updateMPerDegreeLat();

    // ⚡ PHASE 6.0.3.2: Constructor completion protection
    // Qt 6.8: Simplified - no complex state tracking needed
    
    //For field saving in background
    int fileSaveCounter = 1;
    int minuteCounter = 1;

    int tenMinuteCounter = 1;

    //used to update the screen status bar etc
    int displayUpdateHalfSecondCounter = 0, displayUpdateOneSecondCounter = 0, displayUpdateOneFifthCounter = 0, displayUpdateThreeSecondCounter = 0;
    int tenSecondCounter = 0, tenSeconds = 0;
    int threeSecondCounter = 0, threeSeconds = 0;
    int oneSecondCounter = 0, oneSecond = 0;
    int oneHalfSecondCounter = 0, oneHalfSecond = 0;
    int oneFifthSecondCounter = 0, oneFifthSecond = 0;

    //moved to CYouTurn
    //int makeUTurnCounter = 0;


     /*******************
     * GUI.Designer.cs *
     *******************/
public:
    //ABLines directory
    QString ablinesdirectory;

    //colors for sections and field background
    int flagColor = 0;

    //how many cm off line per big pixel
    int lightbarCmPerPixel = 2;

    //polygon mode for section drawing
    bool isDrawPolygons = false;

    QColor frameDayColor;
    QColor frameNightColor;
    QColor sectionColorDay;
    QColor fieldColorDay;
    QColor fieldColorNight;

    QColor textColorDay;
    QColor textColorNight;

    QColor vehicleColor;
    double vehicleOpacity;
    uchar vehicleOpacityByte;
    bool isVehicleImage;

    //Is it in 2D or 3D, metric or imperial, display lightbar, display grid etc
    bool isMetric = true, isLightbarOn = true, isGridOn, isFullScreen;
    bool isUTurnAlwaysOn, isCompassOn, isSpeedoOn, isSideGuideLines = true;
    bool isPureDisplayOn = true, isSkyOn = true, isRollMeterOn = false, isTextureOn = true;
    bool isDay = true, isDayTime = true, isBrightnessOn = true;
    bool isKeyboardOn = true, isAutoStartAgIO = true, isSvennArrowOn = true;
    bool isConnectedBlockage = false; //Dim
    bool isUTurnOn = true, isLateralOn = true;

    //sunrise, sunset

    bool isFlashOnOff = false;

private:
public:
    //for animated submenu
    //bool isMenuHid = true;

    // Storage For Our Tractor, implement, background etc Textures
    //Texture particleTexture;

    QElapsedTimer stopwatch; //general stopwatch for debugging purposes.
    //readonly Stopwatch swFrame = new Stopwatch();



    //Time to do fix position update and draw routine
    double HzTime = 5;


    //used to update the screen status bar etc
    int statusUpdateCounter = 1;

    CTram tram;

    CTool tool;

    //boundary instance (singleton)
    CBoundary &bnd = *CBoundary::instance();

    CAHRS ahrs;
    CFieldData fd;

    CHeadLine hdl;

    FormHeadland headland_form;
    FormHeadache headache_form;
    FormTramLine tramline_form;
    FormCoveragePath coveragepath_form;

    /* GUI synchronization lock */
    QReadWriteLock lock;
    bool newframe = false;

    bool bootstrap_field = false;
   /************************
     * Controls.Designer.cs *
     ************************/
public:
    bool isTT;
    bool isABCyled = false;

    void GetHeadland();
    void CloseTopMosts();
    void getAB();
    void FixTramModeButton();

    //other things will be in slots

    /*************************
     *  Position.designer.cs *
     *************************/
public:
    //very first fix to setup grid etc
    bool isFirstFixPositionSet = false, isGPSPositionInitialized = false;
    bool m_forceGPSReinitialization = false;  // PHASE 6.0.41: Force latStart/lonStart update on mode switch even if field open
    bool m_exitSavePerformed = false;  // Guard: run full save only once on application exit
    bool /*isReverse = false (CVehicle),*/ isSteerInReverse = true, isSuperSlow = false, isAutoSnaptoPivot = false;
    double startGPSHeading = 0;

    //string to record fixes for elevation maps
    QByteArray sbGrid;

    // autosteer variables for sending serial moved to CVehicle
    //short guidanceLineDistanceOff, guidanceLineSteerAngle; --> CVehicle
    double avGuidanceSteerAngle = 0.0;  // Phase 6.0.24 Problem 18

    short errorAngVel = 0;  // Phase 6.0.24 Problem 18
    double setAngVel = 0.0;  // Phase 6.0.24 Problem 18
    double actAngVel = 0.0;  // Phase 6.0.24 Problem 18
    bool isConstantContourOn;

    //for heading or Atan2 as camera
    QString headingFromSource, headingFromSourceBak;

    /* moved to CVehicle:
    Vec3 pivotAxlePos;
    Vec3 steerAxlePos;
    Vec3 toolPos;
    Vec3 tankPos;
    Vec3 hitchPos;
    */

    //history
    Vec2 prevFix;
    Vec2 prevDistFix;
    Vec2 lastReverseFix;

    //headings
    double smoothCamHeading = 0, prevGPSHeading = 0.0;

    //storage for the cos and sin of heading
    //moved to vehicle
    //double cosSectionHeading = 1.0, sinSectionHeading = 0.0;

    //how far travelled since last section was added, section points
    double sectionTriggerDistance = 0, contourTriggerDistance = 0, sectionTriggerStepDistance = 0, gridTriggerDistance;
    Vec2 prevSectionPos;
    Vec2 prevContourPos;
    Vec2 prevGridPos;
    double firstElevation = 0.0;
    bool isFirstElevationSet = false;
    int patchCounter = 0;

    Vec2 prevBoundaryPos;

    //Everything is so wonky at the start
    int startCounter = 0;

    //tally counters for display
    //public double totalSquareMetersWorked = 0, totalUserSquareMeters = 0, userSquareMetersAlarm = 0;


    double /*avgSpeed --> CVehicle,*/ previousSpeed = 0.0;  // Phase 6.0.24 Problem 18
    double crossTrackError = 0.0;  // Phase 6.0.24 Problem 18: for average cross track error

    //youturn
    double _distancePivotToTurnLine = -2222;  // Renamed to avoid Q_PROPERTY conflict
    double distanceToolToTurnLine = -2222;

    //the value to fill in you turn progress bar
    int youTurnProgressBar = 0;

    //IMU
    double rollCorrectionDistance = 0;
    double imuGPS_Offset = 0.0;
    double _imuCorrected = 0.0;  // Renamed to avoid Q_PROPERTY conflict

    //step position - slow speed spinner killer
    int currentStepFix = 0;
    int totalFixSteps = 10;
    VecFix2Fix stepFixPts[10];
    double distanceCurrentStepFix = 0, distanceCurrentStepFixDisplay = 0, minHeadingStepDist, startSpeed = 0.5;
    double fixToFixHeadingDistance = 0, gpsMinimumStepDistance;  // PHASE 6.0.35: Loaded from SettingsManager in loadSettings()

    // isReverseWithIMU moved to Q_OBJECT_BINDABLE_PROPERTY m_isReverseWithIMU (line 1848)

    double nowHz = 0, filteredDelta = 0, delta = 0;

    bool isRTK, isRTK_KillAutosteer;

    double headlandDistanceDelta = 0, boundaryDistanceDelta = 0;

    Vec2 lastGPS;

    double uncorrectedEastingGraph = 0;
    double correctionDistanceGraph = 0;

    double timeSliceOfLastFix = 0;

    bool isMaxAngularVelocity = false;

    int minSteerSpeedTimer = 0;


    void UpdateFixPosition(); //process a new position

    void TheRest();
    void CalculatePositionHeading(); // compute all headings and fixes
    void AddContourPoints();
    void AddSectionOrPathPoints();
    void UpdateLiveCoverage();
    void CalculateSectionLookAhead(double northing, double easting, double cosHeading, double sinHeading);
    void InitializeFirstFewGPSPositions();
    void ResetGPSState(bool toSimMode);  // PHASE 6.0.40: Reset GPS state on sim/real switch

    /************************
     * SaveOpen.Designer.cs *
     ************************/

    //moved to CTool
    //list of the list of patch data individual triangles for field sections
    //QVector<QSharedPointer<QVector<QVector3D>>> patchSaveList;

    //moved to CContour.
    //list of the list of patch data individual triangles for contour tracking
    QVector<QSharedPointer<QVector<Vec3>>> contourSaveList;

    void FileSaveHeadLines();
    void FileLoadHeadLines();
    //moved up to a SLOT: void FileSaveTracks();
    void FileLoadTracks();
    void FileSaveCurveLines();
    void FileLoadCurveLines();
    void FileSaveABLines();
    void FileLoadABLines();
    // field-open flags (shared by legacy and GeoPackage load paths)
    enum OPEN_FLAGS {
        LOAD_MAPPING = 1,
        LOAD_HEADLAND = 2,
        LOAD_LINES = 4,
        LOAD_FLAGS = 8
    };
    bool FileOpenField(QString fieldDir, int flags = -1, int jobId = -2);
    QMap<QString, QVariant> FileFieldInfo(QString fieldDir, bool showErrors = true);
    void FileCreateField();
    void FileCreateElevation();
    void FileSaveSections();
    void FileCreateSections();
    void FileCreateContour();
    void FileSaveContour();
    void FileCreateBoundary();
    void FileSaveBoundary();
    void FileSaveTram();
    void FileCreateRecPath();
    void FileSaveHeadland();
    void FileSaveRecPath();
    void FileSaveRecPath(const QString &filename);
    void FileLoadRecPath(const QString &filename);
    void FileSaveFlags();
    void fileSaveFlagsNow();
    void FileSaveNMEA();
    void FileSaveElevation();

    // Phase 0.4: background coverage autosave. The GPS thread appends to
    // tool.patchSaveList / contourSaveList / sbGrid; saveBuffersMutex guards
    // all three. Writers swap the buffers out and serialize them off-thread.
    QMutex saveBuffersMutex;
    QFuture<void> pendingFieldAutoSave;
    void flushPendingFieldAutoSave();
    // Yield-aware coverage: chunks are held until the delay-corrected yield
    // window for their timestamps has been received, then cut into patches and
    // written to the GeoPackage. pendingCoverageChunks is guarded by
    // saveBuffersMutex.
    QVector<PatchChunk> pendingCoverageChunks;
    QList<PatchRec> takeReadyCoveragePatches(bool force);
    static void writeSectionsBuffer(const QString &directoryName, const QVector<PatchChunk> &patches);
    static void writeContourBuffer(const QString &directoryName, const QVector<QSharedPointer<QVector<Vec3>>> &strips);
    static void writeElevationBuffer(const QString &directoryName, const QByteArray &grid);

    // Phase 0.1: cached field list; rescan happens off the GUI thread and
    // only after invalidation (create/delete/import/boundary save)
    QMutex fieldListCacheMutex;
    QList<QVariant> cachedFieldList;
    bool fieldListDirty = true;
    bool fieldListScanRunning = false;
    // Generation counter for asynchronous job-list requests; a result that
    // arrives after a newer request (quick field switching) is discarded.
    int jobListRequestId = 0;
    Q_INVOKABLE void ExportFieldAs_KML();
    QString GetBoundaryPointsLatLon(int bndNum);

    /************************
     * formgps_settimgs.cpp *
     ************************/

    void loadSettings();

    // Phase 1: open the shared GeoPackage and run background legacy import
    void setupFieldStore();

    // Phase 1: GeoPackage-backed field open/save (formgps_store.cpp).
    // m_storeFieldId > 0 means the current field lives in the GeoPackage;
    // -1 means a legacy txt field (not yet imported).
    int m_storeFieldId = -1;
    // Phase 3: active job (work session) of the open field; -1 = field-only
    // (no active session, coverage writes blocked).
    int m_storeJobId = -1;
    bool fileOpenFieldFromStore(int fieldId, int flags, int jobId = -1);

    // Async GeoPackage field open: the worker only reads/decodes from the
    // store (its own read connection); applyFieldOpenPayload runs on the GUI
    // thread and moves the result into the live singletons/models.
    struct LoadColors {
        bool dayMode = false;
        bool multiColor = false;
        bool sectionsNotZones = false;
        QColor sectionDay;
        QVector<QColor> sectionColors;
    };
    struct FieldOpenPayload;
    LoadColors currentLoadColors() const;
    static std::shared_ptr<FieldOpenPayload> loadFieldOpenPayload(int fieldId, int flags,
                                                                  int jobId,
                                                                  const LoadColors &colors);
    bool applyFieldOpenPayload(const std::shared_ptr<FieldOpenPayload> &data);
    bool startStoreFieldOpenAsync(int fieldId, int flags, int jobId,
                                  std::function<void(bool)> onDone = {});
    bool m_fieldOpening = false;
    int m_fieldOpenRequestId = 0;
    // First job of a field being created; set by the fieldNew* invokables
    // right before the (synchronous) field_new* call, consumed and cleared
    // by storeCreateField().
    struct NewJobInfo { QString workType, taskName, notes; };
    NewJobInfo m_newFieldJob;
    int storeCreateField();
    // A new field's origin is latStart/lonStart at creation; (0,0) means no
    // fix yet and would place the field (and its RTKBase geozone) at null island.
    bool newFieldOriginOk();
    void abortNewField();
    // Phase 3: job lifecycle
    int storeStartNewJob(const QString &workType, const QString &notes, const QString &taskName);
    bool storeResumeJob(int jobId);
    void storeCloseJob();
    void storeSaveBoundary();
    void storeSaveTracks();
    void storeSaveFlags();
    void storeSaveSections();
    void storeSaveContour();
    void storeSaveHeadland();
    void storeSaveHeadLines();
    void storeSaveTram();
    void storeSaveRecPath();
    void storeSaveElevation();
    void storeSaveSettings();
    QString storeFieldFullJson(int fieldId);
    bool storeImportFieldFromJson(const QString &fieldName, const QJsonObject &root);

    /**********************
     * OpenGL.Designer.cs *
     **********************/
    //extracted Near, Far, Right, Left clipping planes of frustum
    double frustum[24];

    double fovy = 0.7;
    double camDistanceFactor = -2;
    int mouseX = 0, mouseY = 0;
    double mouseEasting = 0, mouseNorthing = 0;
    // Phase 6.0.24 Problem 18: Initialize field boundary variables
    double offX = 0.0, offY = 0.0;

    //data buffer for pixels read from off screen buffer
    //uchar grnPixels[80001];
    LookAheadPixels grnPixels[150001];
    LookAheadPixels *overPixels = new LookAheadPixels[160000]; //400x400
    QImage overPix; //for debugging purposes to show in a window

    /*
    QOpenGLShaderProgram *simpleColorShader = 0;
    QOpenGLShaderProgram *texShader = 0;
    QOpenGLShaderProgram *interpColorShader = 0;
    */
    QOpenGLBuffer skyBuffer;

    /***********************
     * formgps_udpcomm.cpp *
     ***********************/
private:
    // UDP FormGPS REMOVED - Phase 4.6: Workers → AgIOService ONLY source
    // QUdpSocket *udpSocket = NULL;  // ❌ REMOVED - AgIOService Workers only

public:
    // ===== Q_INVOKABLE MODERN ACTIONS - Qt 6.8 Direct QML Calls =====
    // Phase 6.0.20: Modernization of button actions - replace signal/slot with direct calls
    // Batch 9 - 2 actions Snap Track - lines 237-238
    // Batch 10 - 8 actions Modules & Steering - lines 253-266

    // Batch 13 - 7 actions Field Management - lines 1826-1832
    Q_INVOKABLE void fieldUpdateList();
    Q_INVOKABLE void fieldClose();
    Q_PROPERTY(bool fieldOpening READ fieldOpening NOTIFY fieldOpeningChanged)
    bool fieldOpening() const { return m_fieldOpening; }
    Q_INVOKABLE void fieldOpen(const QString& fieldName);
    Q_INVOKABLE void fieldOpenOnly(const QString& fieldName);
    Q_INVOKABLE void fieldOpenJob(const QString& fieldName, int jobId);
    Q_INVOKABLE void fieldOpenNewJob(const QString& fieldName, const QString& workType,
                                     const QString& notes, const QString& taskName);
    Q_INVOKABLE void fieldDeleteJob(int jobId);
    Q_INVOKABLE void fieldRequestJobList(const QString& fieldName);
    // workType/taskName/notes describe the first job of the new field
    Q_INVOKABLE void fieldNew(const QString& fieldName, const QString& workType = QString(),
                              const QString& taskName = QString(), const QString& notes = QString());
    Q_INVOKABLE void fieldNewFrom(const QString& fieldName, const QString& sourceField, int fieldType,
                                  const QString& workType = QString(), const QString& taskName = QString(),
                                  const QString& notes = QString());
    Q_INVOKABLE void fieldNewFromKML(const QString& fieldName, const QString& kmlPath,
                                     const QString& workType = QString(), const QString& taskName = QString(),
                                     const QString& notes = QString());
    Q_INVOKABLE void fieldNewFromServer(const QString& fieldName, const QString& jsonData,
                                        const QString& workType = QString(), const QString& taskName = QString(),
                                        const QString& notes = QString());
    // built-in work types + those already used in the store
    Q_INVOKABLE QStringList fieldWorkTypeSuggestions();
    Q_INVOKABLE QString getFieldBoundaryJson(const QString& fieldName);
    Q_INVOKABLE int getFieldBoundaryCount(const QString& fieldName);
    Q_INVOKABLE QString getFieldFullJson(const QString& fieldName);
    Q_INVOKABLE bool importFieldFromJson(const QString &fieldName, const QString &jsonData);

    Q_INVOKABLE QString getCurrentFieldDirectory() const { return currentFieldDirectory; }

    // Batch 14 - 11 actions Boundary Management - lines 1843-1854
    Q_INVOKABLE void loadBoundaryFromKML(QString filename);

    // Batch 3 - 8 actions Camera Navigation - lines 201-208
    // Batch 4 - 2 actions Settings - lines 227-228
    Q_INVOKABLE void settingsReload();
    Q_INVOKABLE void settingsSave();

    // AB Lines and Curves management - Qt 6.8 additions
    Q_INVOKABLE void updateABLines();
    Q_INVOKABLE void updateCurves();
    Q_INVOKABLE void setCurrentABCurve(int index);

    // Recorded Path management - Qt 6.8 additions
    Q_INVOKABLE void pathNew(const QString& pathName);

    // AB Lines Methods - Phase 6.0.20
    Q_INVOKABLE void addABLine(const QString& name);

    Q_PROPERTY(bool tramDisplayOn READ tramDisplayOn NOTIFY tramDisplayChanged)
    bool tramDisplayOn() const { return tram.displayMode != 0; }
    // 0 off, 1 all, 2 lines, 3 outer
    Q_PROPERTY(int tramDisplayMode READ tramDisplayMode NOTIFY tramDisplayChanged)
    int tramDisplayMode() const { return tram.displayMode; }
    Q_INVOKABLE void toggleTramDisplay();

    // Manual tram override - forces a wheel "on tram" regardless of the
    // detected line, mirroring the original's tap zones
    //(GUI.Designer.cs:1368-1383).  The flags feed tram.controlByte, so the
    //override reaches the module over PGN 239 as well as the QML lamps.
    Q_PROPERTY(bool tramLeftManualOn READ tramLeftManualOn NOTIFY tramManualChanged)
    bool tramLeftManualOn() const { return tram.isLeftManualOn(); }
    Q_PROPERTY(bool tramRightManualOn READ tramRightManualOn NOTIFY tramManualChanged)
    bool tramRightManualOn() const { return tram.isRightManualOn(); }

    // ===== Q_INVOKABLE ALIASES FOR QML CONSISTENCY =====
    Q_INVOKABLE void settings_save() { settingsSave(); }
    Q_INVOKABLE void settings_revert() { settingsReload(); }
    // modules_send_252 not needed - modulesSend252() already exists as Q_INVOKABLE

    /******************
     * formgps_ui.cpp *
     ******************/
    //or should be under formgps_settings.cpp?

   /**********************
     * OpenGL.Designer.cs *
     **********************/
    ulong number = 0, lastNumber = 0;

    bool isHeadlandClose = false;

    double lightbarDistance=0;
    QString strHeading;
    int lenth = 4;

    void MakeFlagMark(QOpenGLFunctions *gl);
    void CalcFrustum(const QMatrix4x4 &mvp);
    void calculateMinMax();

    QVector3D mouseClickToField(int mouseX, int mouseY);
    QVector3D mouseClickToPan(int mouseX, int mouseY);

    void loadGLTextures();

private:
    bool toSend = false, isSA = false;

    // Language translation system
    QTranslator* m_translator;

    // PHASE 6.0.42: GPS jump detection for automatic field close and OpenGL regeneration
    double m_lastKnownLatitude = 0;
    double m_lastKnownLongitude = 0;
    const double GPS_JUMP_THRESHOLD_KM = 1.0;  // 1 km threshold for jump detection
    double latK = 0.0, lonK = 0.0;

private:
    void setupGui();
    void setupAgIOService();
    void connectToAgIOFactoryInstance(); // New: connect to factory-created instance
    void connectFormLoopToAgIOService();
    void cleanupAgIOService();

    // PHASE 6.0.42: GPS jump detection helper functions


    /**************
     * FormGPS.cs *
     **************/
public:
    void JobNew();
    void JobClose();

    /****************
     * form_sim.cpp *
     ****************/

    /**************************
     * UI/Qt object callbacks *
     **************************/

public slots:
    // Phase 6.0.21: Receive parsed data from AgIOService

    // Phase 6.0.25: Separated data handlers for optimal performance
    void onNmeaDataReady(const PGNParser::ParsedData& data);    // GPS position updates
    void onImuDataReady(const PGNParser::ParsedData& data);     // External IMU updates
    void onSteerDataReady(const PGNParser::ParsedData& data);   // AutoSteer feedback
    void onMachineDataReady(const PGNParser::ParsedData& data); // Machine
    void onBlockageDataReady(const PGNParser::ParsedData& data); // Blockage data
    void onRateControlDataReady(const PGNParser::ParsedData& data); // Rate control data
    void onAhrsSettingsChanged(); // Update ahrs when IMU settings change
    void onLogElevationSettingsChanged(); // Update isLogElevation when settings change


    /*******************
     * from FormGPS.cs *
     *******************/
    void tmrWatchdog_timeout();
    void processSectionLookahead(); //called when section lookahead GL stuff is rendered
    void processOverlapCount(); //called to calculate overlap stats

    void TimedMessageBox(int timeout, QString s1, QString s2);

    void on_qml_created(QObject *object, const QUrl &url);

    // Qt 6.8: Simplified - removed complex property binding slots

    //settings dialog callbacks
    void on_settings_reload();
    void on_settings_save();
    void on_language_changed(); // Dynamic language switching

    //vehicle callbacks
    void vehicle_saveas(QString vehicle_name);
    //void vehicle_load(int index);
    void vehicle_load(QString vehicle_name);
    void vehicle_delete(QString vehicle_name);
    void vehicle_update_list();


    //field callbacks
    void field_update_list();
    void invalidateFieldListCache();
    void field_close();
    void field_open(QString field_name);
    void field_new(QString field_name);
    void field_new_from(QString existing, QString field_name, int flags);
    void field_new_from_KML(QString field_name, QString file_name);
    void field_delete(QString field_name);
    void field_load_json(QString field_name);
    void FindLatLon(QString filename);
    void LoadKMLBoundary(QString filename);
    void field_new_from_server(QString field_name, QString json_data);
    void LoadGeoJsonBoundary(const QJsonArray &points);

    //modules ui callback
    // Note: modulesSend238/251/252 are Q_INVOKABLE versions for QML

    //boundary UI for recording new boundary
    void boundary_new_from_KML(QString filename);

    void headland_save();
    void headlines_save();
    void headlines_load();

    //headland creation

    void resetDirection();
    //right column
    void contourPriority(bool isRight);
    //bottom row

    void snapSideways(double distance);
    void snapToPivot();

    //displaybuttons.qml
    void turnOffBoundAlarm();

    void centerOgl();

    void deleteAppliedArea();

    /***************************
     * from OpenGL.Designer.cs *
     ***************************/
    //void openGLControl_Resize();
    void onGLControl_clicked(const QVariant &event);
    void onGLControl_dragged(int startX, int startY, int mouseX, int mouseY);

    void oglBack_Paint();

    /***
     * UDPCOMM.Designer.cs
     * formgps_udpcomm.cpp
     ***/
    // void ReceiveFromAgIO(); // ❌ REMOVED - AgIOService Workers handle all UDP communication

    /*******************
     * simulator       *
     * formgps_sim.cpp *
     *******************/
    void onSimNewPosition(double vtgSpeed,
                     double headingTrue,
                     double latitude,
                     double longitude, double hdop,
                     double altitude,
                     double satellitesTracked);

    // Phase 6.0.24: GPS timer callback for real GPS mode (40 Hz fixed rate)
    void onGPSTimerTimeout();

    /*
     * misc
     */
    void FileSaveEverythingBeforeClosingField(bool saveVehicle = true);
    void FileSaveTracks();

    /* formgps_classcallbacks.cpp */
    void onStoppedDriving();

signals:
    void do_processSectionLookahead();
    void do_processOverlapCount();

    // Emitted when the tram-line display is toggled (bottom bar button)
    void tramDisplayChanged();

    // Emitted when either manual tram override is toggled or cleared
    void tramManualChanged();

    // Emitted after a map click pick: >0 selects the flag, 0 deselects.
    void flagPicked(int flagNumber, double latitude, double longitude);

    // Async field load started/finished (drives the QML loading overlay)
    void fieldOpeningChanged();

private:
    // OLD translator removed - now using m_translator

    // PHASE 6.0.33: Two-buffer pattern for position stability
    // Separates RAW GPS position (immutable) from CORRECTED position (computed)
    // Prevents cascade corrections when timer calls UpdateFixPosition() between GPS packets
    Vec2 m_rawGpsPosition;          // RAW GPS position (8 Hz updates, never corrected)
    QMutex m_rawGpsPositionMutex;   // Thread-safe access (onNmeaDataReady writes, UpdateFixPosition reads)

    // ===== Q_PROPERTY MEMBER VARIABLES =====
    // 69 members for optimized properties

};

#endif // FORMGPS_H
