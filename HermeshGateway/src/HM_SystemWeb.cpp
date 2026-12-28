#include "HM_Web.h"
#include "HM_InstallReset.h"

void HMWeb::sendDailyReport() {
  const uint32_t latest=_daily.latest();
  String json="{\"latest\":"+String(latest)+",\"installationId\":\""+_installationId+"\"";
  if(_server.hasArg("summary")) {
    _server.send(200,"application/json",json+"}");
    return;
  }
  uint32_t end=latest;
  if(_server.hasArg("end")) {
    const String key=_server.arg("end");
    char* invalid=nullptr;
    const unsigned long parsed=strtoul(key.c_str(),&invalid,10);
    if(key.length()!=10 || key[0]<'1' || key[0]>'4' || *invalid) {
      _server.send(400,"application/json","{\"error\":\"Ongeldige rapportdatum\"}");
      return;
    }
    end=parsed;
  }
  File report=end?_daily.open(end):File{};
  json+=",\"available\":"+_daily.available()+",\"report\":";
  json+=report?report.readString():"null";
  _server.send(200,"application/json",json+"}");
}

void HMWeb::prepareInstallReset() {
  if(!_access.permitted(_server,true) || !_fs || _resetPending || _otaUploadStarted || _otaRestartPending) {
    _server.send(403,"application/json","{\"error\":\"Reset niet beschikbaar\"}");
    return;
  }
  _resetToken=HMInstall::newToken();
  _resetConfirmedAt=millis();
  _server.send(200,"application/json","{\"token\":\""+_resetToken+"\",\"waitSeconds\":5}");
}

void HMWeb::confirmInstallReset() {
  const uint32_t elapsed=millis()-_resetConfirmedAt;
  if(!_access.permitted(_server,true) || !_fs || _resetPending || _otaUploadStarted || _otaRestartPending ||
     _resetToken.length()!=32 || _server.arg("token")!=_resetToken || elapsed<5000 || elapsed>120000) {
    _server.send(409,"application/json","{\"error\":\"Bevestiging ongeldig of verlopen. Begin opnieuw.\"}");
    return;
  }
  _resetToken="";
  if(!HMInstall::armReset(*_fs)) {
    _server.send(500,"application/json","{\"error\":\"De reset kon niet worden voorbereid\"}");
    return;
  }
  _resetPending=true;
  _resetNextRevoke=millis()+1500;
  _resetRestartAt=millis()+20000;
  _server.send(200,"application/json","{\"ok\":true}");
}

void HMWeb::pollInstallReset() {
  const uint32_t now=millis();
  if((int32_t)(now-_resetRestartAt)>=0) ESP.restart();
  if(!_gateway || (int32_t)(now-_resetNextRevoke)<0) return;
  _resetNextRevoke=now+250;
  bool awaitingReply=false;
  for(uint8_t i=0;i<64;i++) {
    HMGateway::NodeRecord node;
    if(!_gateway->getNode(i,node)) break;
    if(!node.lastSeen || now-node.lastSeen>=HMGateway::NODE_OFFLINE_MS) continue;
    if(node.paired && !node.revoked) {
      _gateway->revokeNode(node.nodeId);
      return;
    }
    if(node.revoked) awaitingReply=true;
  }
  if(!awaitingReply) ESP.restart();
}
