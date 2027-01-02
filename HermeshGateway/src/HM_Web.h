#pragma once
#include <Arduino.h>
#include <FS.h>
#include <WebServer.h>
#include "HM_Gateway.h"
#include "HM_WebAccess.h"
#include "HM_DailyReport.h"
#include "HM_UpdateManager.h"
#include "HM_Connexoon.h"
#include "HM_Camera.h"
#ifdef HERMESH_TLS_MIGRATION
#define HERMESH_GATEWAY_VERSION "0.1.13"
#else
#define HERMESH_GATEWAY_VERSION "0.1.40"
#endif
#define HERMESH_WEB_VERSION "0.1.54"
class HMWeb {
public:
  bool begin(HMGateway& gateway,fs::FS& filesystem,bool radioReady=true,HMUpdateManager* updates=nullptr);
  void handleClient(); void setRadioReady(bool ready){_radioReady=ready;} void log(const String& message);
  bool rotateAdminFromUsb(String& newToken) { return _access.rotateAdminFromUsb(newToken); }
  bool requestConnexoonCapabilityDiagnostic() { return _connexoon.requestCapabilityDiagnostic(); }
  bool consumeCameraStreamKey(const String& key,HMCamera::StreamTarget& target) {
    return _cameraReady && _camera.consumeStreamKey(key,target);
  }
  bool cameraStreamAllowed(uint32_t revision) { return _cameraReady && _camera.streamAllowed(revision); }
private:
  WebServer _server{8080}; HMWebAccess _access;
  HMGateway* _gateway=nullptr; fs::FS* _fs=nullptr; HMUpdateManager* _updates=nullptr; bool _radioReady=false;
  String _gatewayName="Hermesh", _theme="dark", _tempUnit="C";
  String _accent="blue", _density="comfortable", _corners="soft", _cardStyle="filled";
  String _background="solid";
  uint8_t _transparency=0;
  bool _otaUploadStarted=false,_otaUploadOk=false,_otaUploadFinished=false,_otaRestartPending=false;
  uint32_t _otaRestartAt=0,_otaWrittenBytes=0,_otaTargetBytes=0;
  String _otaError;
  HMDailyReport _daily;
  HMConnexoon _connexoon;
  HMCamera _camera;
  bool _cameraReady=false;
  String _installationId, _resetToken;
  uint32_t _resetConfirmedAt=0, _resetRestartAt=0, _resetNextRevoke=0;
  bool _resetPending=false;
  void sendDailyReport();
  void prepareInstallReset();
  void confirmInstallReset();
  void pollInstallReset();
  void loadSettings(); void sendSettings(); void saveSettings();
  static constexpr uint8_t LOG_CAPACITY=80; String _logs[LOG_CAPACITY]; uint8_t _logStart=0,_logCount=0;
  void sendStatus(); void sendSystemInfo(); void sendNodes(); void sendPending(); void sendLogs(); void startPairSearch(); void cancelPairSearch(); void approve(); void reject(); void setOutput(); void configureIO(); void configureI2C(); void setFavorite(); void removeNode();
  void setName(); void setOutputMode();
  void setAhtInterval(); void setSensorName();
  void scanI2C();
  void sendClimateHistory();
  void sendThermostatHistory();
  void sendThermostatModeHistory();
  void sendAutomation(); void saveAutomationGroup(); void deleteAutomationGroup(); void runAutomationGroup();
  void saveAutomationRule(); void deleteAutomationRule(); void enableAutomationRule();
  void sendThermostats(); void saveThermostat(); void setThermostatTarget();
  void enableThermostat(); void deleteThermostat();
  void setThermostatWoodSelection();
  void sendDashboardLayout(); void saveDashboardLayout();
};
