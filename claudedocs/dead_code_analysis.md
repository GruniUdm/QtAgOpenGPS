# Анализ мёртвого кода QtAgOpenGPS (2026-10-27)

Метод: скрипты по исходникам без комментариев (C++/QML/JS), с учётом CMake
(закомментированные строки не считаются), qmldir, `#include "*.cpp"`, вызовов из QML
(`Имя.метод`, `onSignal`) и `SIGNAL()/SLOT()`/`invokeMethod` (по словам в строках).
Кандидат = имя встречается только в объявлении и определении.
Ограничения: вызовы по динамически собранным строкам не видны; переопределения
виртуальных методов без `override` могут дать ложные срабатывания (отмечены).

## 1. Файлы, которые не собираются
- gltest.cpp, glwidget.cpp/.h, testlists.cpp, testnmea.cpp — старые тесты
- rhihelpers.cpp/.h, rhiresources.cpp/.h — закомментированы в CMakeLists.txt (стр. 182-183)
- Бэкапы: formgps_position.cpp.orig, main.cpp.orig, scenegraph/layersnode.cpp.orig,
  classes/pgnparser.cpp.orig, qml/agio/PortMenu.qml.orig, i18n/qml_ru.ts.bak

(живые, хоть их и нет в CMake: classes/agioservice_udp.cpp, settingsmanager_implementations.cpp,
settingsmanager_initialize.cpp — подключаются через #include "*.cpp")

## 2. Собираются, но не используются (классы целиком)
- classes/serialworker.cpp/.h (SerialWorker) — заменён DeviceManager, экземпляр нигде не создаётся
- classes/headachedesigner.cpp/.h (HeadacheDesigner)
- models/fieldsmodel.cpp/.h (FieldsModel)
- models/toolssectionbuttonsmodel.cpp/.h (ToolsSectionsButtonsModel)
- scenegraph/linenode.cpp/.h (LineNode)
- scenegraph/trackproperties.cpp/.h (TrackProperties, QML_ELEMENT, в QML не используется)
- scenegraph/roundpointmaterial.cpp/.h (RoundPointMaterial) — только #include в vehiclenode.cpp
- aogrenderer.cpp/.h — QML передаёт в Backend.aogRenderer FieldViewItem, а не AOGRendererInSG

## 3. QML-файлы без ссылок
- qml/AgIOTest.qml
- qml/AgIOTestWindow.qml
- qml/agio/AgIOTestWindow.qml
- qml/agio/AgIOTheme.qml
- qml/App.qml
- qml/MainWindowTest.qml
- qml/components/MoveableDialog.qml
- qml/components/ShortcutCustomized.qml
- qml/components/TestSectionButtons.qml
- qml/interfaces/RecordedPathInterface.qml
- qml/tracks/TrackNew.qml
- qml/wizards/Camera.qml
- qml/tests/*.qml (6 файлов), qml/Interface/* (моки), qml/Settings/MockSettings.qml — каталоги не входят в CMake
- qml/Utils.qml — дубликат qml/singletons/Utils.qml (используется синглтон); qml/qmldir — для LOCAL_QML
- qml/interfaces/RecordedPathInterface.qml — затенён C++-синглтоном RecordedPathInterface

## 4. Функции без вызовов (C++)
Ложные срабатывания (переопределения): AOGRenderer::createFramebufferObject, AOGRendererInSG::createRenderer.
```
backend/blockage.cpp:92  Blockage::zeroDisplay  (refs=2)
backend/blockage.cpp:96  Blockage::startTimeout  (refs=2)
backend/blockage.cpp:99  Blockage::stopTimeout  (refs=2)
backend/blockage.cpp:102  Blockage::on_timeout  (refs=2)
backend/layerservice.cpp:88  LayerService::deleteLayer  (refs=2)
backend/layerservice.cpp:163  LayerService::addTriangleToDefault  (refs=2)
backend/layerservice.cpp:180  LayerService::totalTriangleCount  (refs=2)
backend/layerservice.cpp:242  LayerService::setLayerName  (refs=2)
backend/ploughcontrol.cpp:221  PloughControl::resetCalibration  (refs=2)
backend/ploughcontrol.cpp:327  PloughControl::setSectionOn  (refs=2)
backend/ploughcontrol.cpp:425  PloughControl::initializeSettings  (refs=2)
backend/ratecontrol.cpp:224  RateControl::rate_pwm_auto  (refs=2)
backend/ratecontrol.cpp:784  RateControl::getProductDataByIndex  (refs=2)
backend/recordedpath.cpp:603  RecordedPath::DrawRecordedLine  (refs=2)
backend/recordedpath.cpp:626  RecordedPath::DrawDubins  (refs=2)
backend/recordedpathinterface.cpp:152  RecordedPathInterface::recPathPick  (refs=2)
backend/screenbrightness.cpp:35  ScreenBrightness::getBrightness  (refs=2)
backend/serverimportservice.cpp:346  ServerImportService::clearSavedCredentials  (refs=2)
backend/siminterface.cpp:200  SimInterface::reverse  (refs=2)
backend/steerconfig.cpp:86  SteerConfig::startAutoTune  (refs=2)
backend/steerconfig.cpp:103  SteerConfig::stopAutoTune  (refs=2)
backend/steerconfig.cpp:112  SteerConfig::startPwmAutoTune  (refs=2)
backend/steerconfig.cpp:138  SteerConfig::stopPwmAutoTune  (refs=2)
backend/steerconfig.cpp:470  SteerConfig::getRecommendedWASOffsetAdjustment  (refs=2)
backend/tool.cpp:76  Tool::addSection  (refs=2)
backend/tool.cpp:93  Tool::removeSection  (refs=2)
backend/tool.cpp:107  Tool::removeSectionAt  (refs=2)
backend/tool.cpp:121  Tool::clearAllSections  (refs=2)
backend/tool.cpp:133  Tool::getSection  (refs=2)
backend/yield.cpp:947  Yield::getYieldPolygonsLocal  (refs=2)
classes/agioservice.cpp:646  AgIOService::setGga  (refs=2)
classes/agioservice.cpp:650  AgIOService::setVtg  (refs=2)
classes/agioservice.cpp:654  AgIOService::setRmc  (refs=2)
classes/agioservice.cpp:658  AgIOService::setPanda  (refs=2)
classes/agioservice.cpp:662  AgIOService::setPaogi  (refs=2)
classes/agioservice.cpp:666  AgIOService::setHdt  (refs=2)
classes/agioservice.cpp:670  AgIOService::setAvr  (refs=2)
classes/agioservice.cpp:674  AgIOService::setHpd  (refs=2)
classes/agioservice.cpp:678  AgIOService::setSxt  (refs=2)
classes/agioservice.cpp:907  AgIOService::disconnectBluetooth  (refs=2)
classes/agioservice.cpp:1222  AgIOService::startPeriodicModuleScanning  (refs=2)
classes/agioservice.cpp:1358  AgIOService::onBluetoothStatusChanged  (refs=2)
classes/agioservice.cpp:1385  AgIOService::onUdpStatusChanged  (refs=2)
classes/agioservice.cpp:1671  AgIOService::detectModuleType  (refs=2)
classes/agioservice.cpp:1749  AgIOService::btnSendSubnet_clicked  (refs=2)
classes/agioservice.cpp:2263  AgIOService::updateNTRIPStatus  (refs=2)
classes/agioservice.cpp:2322  AgIOService::onModuleDiscovered  (refs=2)
classes/agioservice.cpp:2360  AgIOService::onModuleTimeout  (refs=2)
classes/agioservice.cpp:2384  AgIOService::onNetworkScanCompleted  (refs=2)
classes/agioservice.cpp:2390  AgIOService::onPgnDataReceived  (refs=2)
classes/agioservice.cpp:2416  AgIOService::onModuleSubnetDiscovered  (refs=2)
classes/agioservice.cpp:2503  AgIOService::onSerialPortConnected  (refs=2)
classes/agioservice.cpp:2591  AgIOService::onSerialPortDataReceived  (refs=2)
classes/agioservice.cpp:2599  AgIOService::onUDPModuleIMUStatusChanged  (refs=2)
classes/agioservice.cpp:2617  AgIOService::onUDPModuleSteerStatusChanged  (refs=2)
classes/agioservice.cpp:2632  AgIOService::onUDPModuleMachineStatusChanged  (refs=2)
classes/agioservice.cpp:2647  AgIOService::onUDPModuleHeartbeatUpdate  (refs=2)
classes/agioservice.cpp:2659  AgIOService::onUDPNMEABroadcastSent  (refs=2)
classes/agioservice.cpp:2668  AgIOService::onUDPModuleHistoryUpdated  (refs=2)
classes/agioservice.cpp:2677  AgIOService::onUDPNMEARelayed  (refs=2)
classes/agioservice.cpp:2686  AgIOService::onUDPLocalAOGIPConfigured  (refs=2)
classes/agioservice.cpp:2745  AgIOService::onGPS2DataReceived  (refs=2)
classes/agioservice.cpp:2757  AgIOService::onGPS2StatusChanged  (refs=2)
classes/agioservice_udp.cpp:205  AgIOService::sendRawMessage  (refs=2)
classes/agioservice_udp.cpp:238  AgIOService::sendModuleData  (refs=2)
classes/agioservice_udp.cpp:730  AgIOService::updateReceiveRate  (refs=2)
classes/agioservice_udp.cpp:823  AgIOService::scanSubnet  (refs=2)
classes/agioservice_udp.cpp:930  AgIOService::sendScanRequest  (refs=2)
classes/agioservice_udp.cpp:991  AgIOService::handlePGNProtocol  (refs=2)
classes/agioservice_udp.cpp:1066  AgIOService::validateModuleConnection  (refs=2)
classes/agioservice_udp.cpp:1075  AgIOService::manageModuleTimeouts  (refs=2)
classes/agioservice_udp.cpp:1159  AgIOService::sendPgnToDiscoveredSubnet  (refs=2)
classes/agioservice_udp.cpp:1327  AgIOService::getLocalSubnet  (refs=2)
classes/agioservice_udp.cpp:1459  AgIOService::configureLocalAOGIP  (refs=2)
classes/agioservice_udp.cpp:1475  AgIOService::enableNMEAToUDPRelay  (refs=2)
classes/agioservice_udp.cpp:1527  AgIOService::updateModuleStatusSlot  (refs=2)
classes/agioservice_udp.cpp:1545  AgIOService::processModuleHeartbeat  (refs=2)
classes/agioservice_udp.cpp:1901  AgIOService::checkSubnetMismatch  (refs=2)
classes/agioservice_udp.cpp:1973  AgIOService::isModuleConnected  (refs=2)
classes/agioservice_udp.cpp:1993  AgIOService::getHelloCount  (refs=2)
classes/agioservice_udp.cpp:2013  AgIOService::resetTrafficCounters  (refs=2)
classes/agioservice_udp.cpp:2041  AgIOService::pauseAllUDPTraffic  (refs=2)
classes/agioservice_udp.cpp:2070  AgIOService::resumeAllUDPTraffic  (refs=2)
classes/androidserial/androidserialport.cpp:171  AndroidSerialPort::bytesAvailable  (refs=2)
classes/androidserial/androidserialport.cpp:246  AndroidSerialPort::callJniStartReadThread  (refs=2)
classes/androidserial/androidserialport.cpp:258  AndroidSerialPort::callJniStopReadThread  (refs=2)
classes/bluetoothscanner.cpp:73  BluetoothScanner::clearDevices  (refs=2)
classes/cabcurve.cpp:40  CABCurve::waitForBuildFinished  (refs=2)
classes/cabcurve.cpp:1697  CABCurve::PointOnLine  (refs=2)
classes/cahrs.cpp:27  CAHRS::changeImuHeading  (refs=2)
classes/cahrs.cpp:32  CAHRS::changeImuRoll  (refs=2)
classes/cboundary.cpp:187  CBoundary::loadBoundary  (refs=2)
classes/ccontour.cpp:677  CContour::BuildFenceContours  (refs=2)
classes/cnmea.cpp:120  CNMEA::GetLocalToWSG84_KML  (refs=2)
classes/ctool.cpp:985  CTool::DrawPatchesBack  (refs=2)
classes/ctool.cpp:2049  CTool::DoRemoteSwitches  (refs=2)
classes/ctrack.cpp:505  CTrack::getHowManyPathsAway  (refs=2)
classes/ctrack.cpp:554  CTrack::getCurrentName  (refs=2)
classes/ctrack.cpp:679  CTrack::getTrackNudge  (refs=2)
classes/ctrack.cpp:1043  CTrack::smoothABSmoothMore  (refs=2)
classes/ctrack.cpp:1054  CTrack::smoothABSmoothLess  (refs=2)
classes/devicefactory.cpp:79  DeviceFactory::availableBaudRates  (refs=2)
classes/ntripworker.cpp:669  NTRIPWorker::configurePacketSize  (refs=2)
classes/ntripworker.cpp:709  NTRIPWorker::setRoutingTargets  (refs=2)
classes/pgnparser.cpp:963  PGNParser::parsePGN127  (refs=2)
classes/pgnparser.cpp:989  PGNParser::parsePGN128  (refs=2)
classes/pgnparser.cpp:1042  PGNParser::parsePGN129  (refs=2)
classes/serialworker.cpp:204  SerialWorker::isPortAvailable  (refs=2)
classes/serialworker.cpp:606  SerialWorker::openGPS2Port  (refs=2)
classes/serialworker.cpp:618  SerialWorker::openRadioPort  (refs=2)
classes/serialworker.cpp:623  SerialWorker::openRTCMPort  (refs=2)
classes/serialworker.cpp:633  SerialWorker::closeGPS2Port  (refs=2)
classes/serialworker.cpp:638  SerialWorker::closeMachinePort  (refs=2)
classes/serialworker.cpp:643  SerialWorker::closeRadioPort  (refs=2)
classes/serialworker.cpp:648  SerialWorker::closeRTCMPort  (refs=2)
classes/serialworker.cpp:653  SerialWorker::closeToolPort  (refs=2)
classes/serialworker.cpp:679  SerialWorker::getActivePortTypes  (refs=2)
classes/serialworker.cpp:698  SerialWorker::writeToGPS2  (refs=2)
classes/serialworker.cpp:705  SerialWorker::writeToMachine  (refs=2)
classes/serialworker.cpp:710  SerialWorker::writeToRadio  (refs=2)
classes/serialworker.cpp:715  SerialWorker::writeToRTCM  (refs=2)
classes/serialworker.cpp:720  SerialWorker::writeToTool  (refs=2)
classes/serialworker.cpp:783  SerialWorker::configureGPS2Port  (refs=2)
classes/serialworker.cpp:790  SerialWorker::configureMachinePort  (refs=2)
classes/serialworker.cpp:795  SerialWorker::configureRadioPort  (refs=2)
classes/serialworker.cpp:800  SerialWorker::configureRTCMPort  (refs=2)
classes/serialworker.cpp:805  SerialWorker::configureToolPort  (refs=2)
classes/serialworker.cpp:824  SerialWorker::onGPS2DataReady  (refs=2)
classes/serialworker.cpp:836  SerialWorker::onRadioDataReady  (refs=2)
classes/serialworker.cpp:841  SerialWorker::onRTCMDataReady  (refs=2)
classes/serialworker.cpp:846  SerialWorker::onToolDataReady  (refs=2)
classes/settingsmanager.cpp:271  SettingsManager::clearActiveVehicleProfile  (refs=2)
classes/settingsmanager_implementations.cpp:472  SettingsManager::bindablerelay_pinConfig  (refs=1)
classes/settingsmanager_implementations.cpp:486  SettingsManager::bindabletool_zones  (refs=1)
classes/settingsmanager_implementations.cpp:500  SettingsManager::bindablerate_confProduct0  (refs=1)
classes/settingsmanager_implementations.cpp:514  SettingsManager::bindablerate_confProduct1  (refs=1)
classes/settingsmanager_implementations.cpp:528  SettingsManager::bindablerate_confProduct2  (refs=1)
classes/settingsmanager_implementations.cpp:542  SettingsManager::bindablerate_confProduct3  (refs=1)
classes/settingsmanager_implementations.cpp:556  SettingsManager::bindableyield_confCrop0  (refs=1)
classes/settingsmanager_implementations.cpp:570  SettingsManager::bindableyield_confCrop1  (refs=1)
classes/settingsmanager_implementations.cpp:584  SettingsManager::bindableyield_confCrop2  (refs=1)
classes/settingsmanager_implementations.cpp:598  SettingsManager::bindableyield_confCrop3  (refs=1)
classes/vehiclebrands.cpp:187  VehicleBrands::tractorResourcePath  (refs=2)
classes/vehiclebrands.cpp:196  VehicleBrands::harvesterResourcePath  (refs=2)
classes/vehiclebrands.cpp:237  VehicleBrands::articulatedRearRelativePath  (refs=2)
classes/vehiclebrands.cpp:253  VehicleBrands::currentBrand  (refs=2)
formgps.cpp:621  FormGPS::SwapDirection  (refs=2)
formgps.cpp:927  FormGPS::testAgIOConfiguration  (refs=2)
formgps_opengl.cpp:885  FormGPS::openGLControlBack_Initialized  (refs=2)
formgps_opengl.cpp:890  FormGPS::oglZoom_Paint  (refs=2)
formgps_position.cpp:1955  FormGPS::onParsedDataReady  (refs=2)
formgps_saveopen.cpp:53  FormGPS::ExportFieldAs_ISOXMLv3  (refs=2)
formgps_saveopen.cpp:58  FormGPS::ExportFieldAs_ISOXMLv4  (refs=2)
formgps_saveopen.cpp:2033  FormGPS::FileCreateFlags  (refs=2)
formgps_saveopen.cpp:2282  FormGPS::FileSaveBackPic  (refs=2)
formgps_saveopen.cpp:2796  FormGPS::FileSaveSingleFlagKML2  (refs=2)
formgps_saveopen.cpp:2859  FormGPS::FileSaveSingleFlagKML  (refs=2)
formgps_saveopen.cpp:2918  FormGPS::FileMakeKMLFromCurrentPosition  (refs=2)
formgps_saveopen.cpp:3068  FormGPS::FileUpdateAllFieldsKML  (refs=2)
formgps_sim.cpp:14  FormGPS::simConnectSlots  (refs=2)
formgps_ui.cpp:436  FormGPS::fieldDelete  (refs=2)
formgps_ui.cpp:446  FormGPS::onBtnTramlines_clicked  (refs=2)
formgps_ui.cpp:690  FormGPS::swapABLineHeading  (refs=2)
formgps_ui.cpp:701  FormGPS::deleteABLine  (refs=2)
formgps_ui.cpp:718  FormGPS::changeABLineName  (refs=2)
formgps_ui_field.cpp:93  FormGPS::toggleTramLeftManual  (refs=2)
formgps_ui_field.cpp:102  FormGPS::toggleTramRightManual  (refs=2)
formgps_ui_field.cpp:642  FormGPS::field_saveas  (refs=2)
models/blockagemodel.cpp:125  BlockageModel::addRow  (refs=2)
models/fieldsmodel.cpp:64  FieldsModel::setFields  (refs=2)
models/fieldsmodel.cpp:71  FieldsModel::addField  (refs=2)
models/fieldsmodel.cpp:78  FieldsModel::removeField  (refs=2)
models/fieldsmodel.cpp:95  FieldsModel::fieldAt  (refs=2)
models/fieldsmodel.cpp:102  FieldsModel::watchDirectory  (refs=2)
models/flagmodel.cpp:59  FlagModel::setFlags  (refs=2)
models/ploughmodel.cpp:126  PloughModel::getPloughId  (refs=2)
models/ploughmodel.cpp:134  PloughModel::setPloughs  (refs=2)
models/ploughmodel.cpp:142  PloughModel::addPlough  (refs=2)
models/ploughmodel.cpp:325  PloughModel::updateCommand  (refs=2)
models/ploughmodel.cpp:348  PloughModel::ploughAt  (refs=2)
models/rcmodel.cpp:86  RCModel::getProductId  (refs=2)
models/rcmodel.cpp:94  RCModel::setProducts  (refs=2)
models/sectionbuttonsmodel.cpp:73  SectionButtonsModel::setButtonStates  (refs=2)
models/toolssectionbuttonsmodel.cpp:42  ToolsSectionsButtonsModel::setToolsSections  (refs=2)
models/toolssectionbuttonsmodel.cpp:66  ToolsSectionsButtonsModel::addSectionsModel  (refs=2)
models/toolssectionbuttonsmodel.cpp:107  ToolsSectionsButtonsModel::sectionsModelAt  (refs=2)
models/toolswithsectionsmodel.cpp:95  ToolsWithSectionsModel::toolIndexAt  (refs=2)
rhiresources.cpp:125  RhiResources::initializeWithoutPipelines  (refs=2)
rhiresources.cpp:156  RhiResources::ensurePipelines  (refs=2)
scenegraph/boundariesproperties.cpp:110  BoundariesProperties::removeOuter  (refs=2)
scenegraph/boundariesproperties.cpp:123  BoundariesProperties::removeOuterAt  (refs=2)
scenegraph/boundariesproperties.cpp:169  BoundariesProperties::removeInner  (refs=2)
scenegraph/boundariesproperties.cpp:182  BoundariesProperties::removeInnerAt  (refs=2)
scenegraph/dotsnode.cpp:22  DotsNode::addDots  (refs=2)
scenegraph/fieldviewitem.cpp:670  FieldViewItem::markCoverageDirty  (refs=2)
scenegraph/fieldviewitem.cpp:676  FieldViewItem::markGuidanceDirty  (refs=2)
scenegraph/fieldviewitem.cpp:694  FieldViewItem::markAllDirty  (refs=2)
scenegraph/layersproperties.cpp:130  LayersProperties::layerBoundingBox  (refs=2)
scenegraph/linenode.cpp:112  LineNode::rebuildLine  (refs=2)
scenegraph/textnode.cpp:152  TextNode::textWidth  (refs=2)
scenegraph/texturefactory.cpp:51  TextureFactory::isLoaded  (refs=2)
scenegraph/texturefactory.cpp:118  TextureFactory::setWindow  (refs=2)
```

## 5. Сигналы: не испускаются, не подключены, нет обработчиков в QML
```
backend/fieldinterface.h exportFieldZip
backend/fieldinterface.h importFieldZip
backend/ploughcontrol.h sendPloughCommand
backend/ploughcontrol.h sendSettingsCommand
backend/recordedpath.h setSimStepDistance
backend/recordedpath.h startDriving
backend/recordedpath.h stopDriving
backend/serverimportservice.h fieldImportReady
classes/agioservice.h blockageConnectionChanged
classes/agioservice.h blockageStatusChanged
classes/agioservice.h dualHeadingChanged
classes/agioservice.h gpsConnectionChanged
classes/agioservice.h gpsHzChanged
classes/agioservice.h imuConnectionChanged
classes/agioservice.h imuStatusChanged
classes/agioservice.h machineConnectionChanged
classes/agioservice.h machineStatusChanged
classes/agioservice.h moduleStatusChanged
classes/agioservice.h nowHzChanged
classes/agioservice.h portBaudRateChanged
classes/agioservice.h portNameChanged
classes/agioservice.h rateControlConnectionChanged
classes/agioservice.h rateControlDataReceived
classes/agioservice.h rateControlStatusChanged
classes/agioservice.h requestStartGPS
classes/agioservice.h serialPortClosed
classes/agioservice.h serialPortOpened
classes/agioservice.h steerConnectionChanged
classes/agioservice.h steerStatusChanged
classes/agioservice.h vehicleXChanged
classes/agioservice.h vehicleYChanged
classes/agioservice.h yawrateChanged
classes/cabline.h stopAutosteer
classes/ctool.h SetHydPosition
classes/headachedesigner.h designChanged
classes/headachedesigner.h viewChanged
classes/settingsmanager.h abGroupChanged
classes/settingsmanager.h agioGroupChanged
classes/settingsmanager.h ardMacGroupChanged
classes/settingsmanager.h ardSteerGroupChanged
classes/settingsmanager.h arduinoGroupChanged
classes/settingsmanager.h bluetoothGroupChanged
classes/settingsmanager.h bndGroupChanged
classes/settingsmanager.h brandGroupChanged
classes/settingsmanager.h cam_camLinkChanged
classes/settingsmanager.h ethernetGroupChanged
classes/settingsmanager.h fGroupChanged
classes/settingsmanager.h gnssGroupChanged
classes/settingsmanager.h gpsGroupChanged
classes/settingsmanager.h imuGroupChanged
classes/settingsmanager.h jobMenuGroupChanged
classes/settingsmanager.h keyGroupChanged
classes/settingsmanager.h nmeaGroupChanged
classes/settingsmanager.h ntripGroupChanged
classes/settingsmanager.h ploughGroupChanged
classes/settingsmanager.h portGroupChanged
classes/settingsmanager.h seedGroupChanged
classes/settingsmanager.h serialGroupChanged
classes/settingsmanager.h serverImportGroupChanged
classes/settingsmanager.h simGroupChanged
classes/settingsmanager.h soundGroupChanged
classes/settingsmanager.h tramGroupChanged
classes/settingsmanager.h udpGroupChanged
classes/settingsmanager.h windowGroupChanged
classes/settingsmanager.h youturnGroupChanged
```

## 6. Живой, но бесполезный код (требует проверки)
- formgps_position.cpp:1208 — на Linux/macOS (USE_INDIRECT_RENDERING в rendering.h) на каждом фиксе
  вызывается FormGPS::oglMain_Paint(): старая OpenGL-сцена рисуется в offscreen FBO, который больше
  никто не показывает (экран рисует FieldViewItem). oglBack_Paint() при этом живой — управление секциями.
- formgps_ui.cpp:686-706 — setup_gl_callbacks ставит initCallback/paintCallback на FieldViewItem
  (свойств нет, ничего не делают) и делает static_cast<AOGRendererInSG*>(FieldViewItem)->setMirrorVertically(true)
  — неопределённое поведение (неверный тип). Также connect по SIGNAL(clicked(QVariant))/dragged — у
  FieldViewItem таких сигналов может не быть (будет предупреждение в логе).

## 7. Закомментированный код
Не меньше ~670 строк закомментированного кода (оценка снизу). Больше всего: formgps_opengl.cpp (75),
formgps_position.cpp (62), backend/recordedpath.cpp (25), formgps.cpp, classes/ctool.cpp, classes/ccontour.cpp.

## Выполнено (2026-10-27)
Всё удалённое перенесено в /home/dim/qtaog/dead_code_removed_2026-10-27/ (с сохранением путей),
снимки исходников до шага 4: step4_before/src.tar, step4b_before/src.tar.
1. Убран вызов oglMain_Paint() на каждом фиксе и static_cast к AOGRendererInSG (UB).
   connect(clicked) оставлен: clicked/dragged — QML-сигналы fieldView в MainWindow.qml.
2. Бэкапы и несобираемые файлы перенесены, ссылки из CMake убраны.
3. Классы SerialWorker, HeadacheDesigner, FieldsModel, ToolsSectionsButtonsModel, LineNode,
   TrackProperties, RoundPointMaterial (+ шейдеры roundpoint.*) и 17 QML-файлов перенесены.
   Оставлены для Qt Design Studio / LOCAL_QML: qml/App.qml, qml/Interface, qml/Settings, qml/qmldir, qml/Utils.qml.
4. Удалён старый OpenGL-рендер (aogrenderer, rendering.h, oglMain_Paint и все Draw*-методы классов,
   мёртвая часть glutils, GLSL .vsh/.fsh), затем 164 метода без вызовов (до стабилизации каскада)
   и 45 сигналов без emit/connect/обработчиков.
   Не тронуто: сгенерированный код SettingsManager (generate_settings.py), Android-only код.
Итог: C++ 81 433 -> 70 252 строк, QML 40 754 -> 39 382 строк.
