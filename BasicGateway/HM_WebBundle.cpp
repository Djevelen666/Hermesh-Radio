#include "HM_WebBundle.h"
#include "HM_WebAssets.h"
#include <HM_Web.h>

namespace {
constexpr size_t assetCount=sizeof(hmWebAssets)/sizeof(hmWebAssets[0]);
constexpr char markerPath[]="/hm_web_bundle_version";

int versionOrder(const char* installed,const char* bundled) {
  unsigned int a[3]={},b[3]={};char tail=0;
  if(sscanf(installed,"%u.%u.%u%c",&a[0],&a[1],&a[2],&tail)!=3 ||
     sscanf(bundled,"%u.%u.%u%c",&b[0],&b[1],&b[2],&tail)!=3) return -1;
  for(int i=0;i<3;i++) if(a[i]!=b[i]) return a[i]>b[i]?1:-1;
  return 0;
}

bool allAssetsExist(fs::FS& fs) {
  for(const auto& asset:hmWebAssets) if(!fs.exists(asset.name)) return false;
  return true;
}

bool alreadyCurrent(fs::FS& fs) {
  File marker=fs.open(markerPath,"r");
  if(marker) {
    String version=marker.readStringUntil('\n');version.trim();marker.close();
    if(version==HM_WEB_BUNDLE_VERSION) {
      bool complete=true;
      for(const auto& asset:hmWebAssets) {
        File file=fs.open(asset.name,"r");
        complete=complete && file && file.size()==asset.length;
        if(file) file.close();
      }
      if(complete) return true;
    }
  }
  // Een handmatig geüploade, nieuwere webrelease mag niet worden teruggezet.
  File app=fs.open("/app.js","r");
  if(!app || !allAssetsExist(fs)) return false;
  char prefix[160]={};app.readBytes(prefix,sizeof(prefix)-1);app.close();
  const char* start=strstr(prefix,"const WEB_UI_VERSION = '");
  if(!start) return false;
  start+=strlen("const WEB_UI_VERSION = '");
  const char* end=strchr(start,'\'');
  if(!end || end-start>19) return false;
  char version[20];
  memcpy(version,start,end-start);version[end-start]=0;
  return versionOrder(version,HM_WEB_BUNDLE_VERSION)>0;
}

void clearStaged(fs::FS& fs) {
  for(const auto& asset:hmWebAssets) {
    String staged=String(asset.name)+".hmnew";
    if(fs.exists(staged.c_str())) fs.remove(staged.c_str());
  }
}

bool restoreBackups(fs::FS& fs) {
  for(const auto& asset:hmWebAssets) {
    String backup=String(asset.name)+".hmbak";
    if(!fs.exists(backup.c_str())) continue;
    if(fs.exists(asset.name) && !fs.remove(asset.name)) return false;
    if(!fs.rename(backup.c_str(),asset.name)) return false;
  }
  return true;
}
}

bool installHermeshWebBundle(fs::FS& fs) {
  if(strcmp(HM_WEB_BUNDLE_VERSION,HERMESH_WEB_VERSION)!=0) return false;
  if(alreadyCurrent(fs)) return true;
  if(!restoreBackups(fs)) return false;
  clearStaged(fs);
  for(const auto& asset:hmWebAssets) {
    String staged=String(asset.name)+".hmnew";
    File file=fs.open(staged.c_str(),"w");
    if(!file) {clearStaged(fs);return false;}
    size_t written=0;
    while(written<asset.length) {
      size_t count=min((size_t)1024,asset.length-written);
      size_t n=file.write(asset.bytes+written,count);
      if(n!=count) break;
      written+=n;
    }
    file.flush();file.close();
    if(written!=asset.length) {clearStaged(fs);return false;}
  }

  bool backedUp[assetCount]={},promoted[assetCount]={};
  bool ok=true;
  for(size_t i=0;i<assetCount && ok;i++) {
    const auto& asset=hmWebAssets[i];
    String backup=String(asset.name)+".hmbak";
    if(fs.exists(backup.c_str())) fs.remove(backup.c_str());
    if(fs.exists(asset.name)) {
      ok=fs.rename(asset.name,backup.c_str());
      backedUp[i]=ok;
    }
  }
  for(size_t i=0;i<assetCount && ok;i++) {
    const auto& asset=hmWebAssets[i];
    String staged=String(asset.name)+".hmnew";
    ok=fs.rename(staged.c_str(),asset.name);
    promoted[i]=ok;
  }
  if(ok) {
    File marker=fs.open(markerPath,"w");
    ok=marker && marker.print(HM_WEB_BUNDLE_VERSION)==strlen(HM_WEB_BUNDLE_VERSION);
    if(marker) {marker.flush();marker.close();}
  }
  if(!ok) {
    for(size_t i=assetCount;i>0;i--) {
      const auto& asset=hmWebAssets[i-1];
      String backup=String(asset.name)+".hmbak";
      if(promoted[i-1]) fs.remove(asset.name);
      if(backedUp[i-1]) fs.rename(backup.c_str(),asset.name);
    }
    clearStaged(fs);
    return false;
  }
  for(const auto& asset:hmWebAssets) {
    String backup=String(asset.name)+".hmbak";
    if(fs.exists(backup.c_str())) fs.remove(backup.c_str());
  }
  Serial.printf("Webinterface %s uit OTA-firmware geïnstalleerd\n",HM_WEB_BUNDLE_VERSION);
  return true;
}
