#include "HM_ClimateHistory.h"
#include <time.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <vector>

static_assert(sizeof(HMClimateHistory::Point)==8,"Unexpected climate record size");

uint32_t HMClimateHistory::currentTime() {
  time_t now=time(nullptr);
  return now>=1700000000LL && (uint64_t)now<=UINT32_MAX ? (uint32_t)now : 0;
}

void HMClimateHistory::pathFor(char* path,size_t capacity,uint32_t id,uint32_t day) {
  snprintf(path,capacity,"/hc_%08lX_%lu.bin",(unsigned long)id,(unsigned long)day);
}

void HMClimateHistory::cleanup(uint32_t day) {
  if(!_fs || _cleanupDay==day) return;
  File root=_fs->open("/","r");
  if(!root || !root.isDirectory()) return;
  std::vector<String> expired;
  for(File f=root.openNextFile();f;f=root.openNextFile()) {
    String name=f.name();
    f.close();
    const char* base=strrchr(name.c_str(),'/');
    base=base?base+1:name.c_str();
    if(strncmp(base,"hc_",3)!=0 || strlen(base)<17 || base[11]!='_') continue;
    bool hex=true;
    for(int i=3;i<11;++i) if(!isxdigit((unsigned char)base[i])) hex=false;
    if(!hex || !isdigit((unsigned char)base[12])) continue;
    char* end=nullptr;
    unsigned long fileDay=strtoul(base+12,&end,10);
    if(strcmp(end,".bin")==0 && fileDay+1UL<day) expired.push_back(String("/")+base);
  }
  root.close();
  for(const String& path:expired) _fs->remove(path.c_str());
  _cleanupDay=day;
}

void HMClimateHistory::record(uint32_t id,int16_t temperature10,uint16_t humidity10,
                              uint16_t intervalSeconds,uint32_t& lastBucket,uint16_t ageSeconds) {
  uint32_t now=currentTime();
  if(!_fs || !now || ageSeconds>now-1700000000UL || temperature10< -400 || temperature10>850 || humidity10>1000) return;
  now-=ageSeconds;
  if(!Hermesh::validAhtInterval(intervalSeconds)) intervalSeconds=Hermesh::AHT_INTERVAL_DEFAULT;
  uint32_t bucket=now/intervalSeconds;
  if(lastBucket>=bucket) return;
  uint32_t day=now/86400UL;
  cleanup(day);
  char path[32]; pathFor(path,sizeof(path),id,day);
  bool exists=_fs->exists(path);
  File f=_fs->open(path,exists?"r+":"w");
  if(!f) return;
  size_t end=(f.size()/sizeof(Point))*sizeof(Point);
  // Na herstart geen tweede punt in hetzelfde tijdvak schrijven.
  if(end && !lastBucket) {
    Point previous;
    if(f.seek(end-sizeof(Point)) && f.read((uint8_t*)&previous,sizeof(previous))==sizeof(previous)) {
      uint32_t previousBucket=previous.timestamp/intervalSeconds;
      if(previousBucket>=bucket && previous.timestamp>=1700000000UL) {
        lastBucket=previousBucket; f.close(); return;
      }
    }
  }
  Point point{now,temperature10,humidity10};
  if(f.seek(end) && f.write((const uint8_t*)&point,sizeof(point))==sizeof(point)) lastBucket=bucket;
  f.close();
}

size_t HMClimateHistory::read(uint32_t id,uint32_t since,uint32_t until,Point* out,size_t capacity) {
  if(!_fs || !out || !capacity || since>until || until-since>86400UL) return 0;
  size_t count=0;
  size_t lastBucket=capacity;
  for(uint32_t day=since/86400UL;day<=until/86400UL;++day) {
    char path[32]; pathFor(path,sizeof(path),id,day);
    File f=_fs->open(path,"r");
    if(!f) continue;
    Point point;
    while(f.read((uint8_t*)&point,sizeof(point))==sizeof(point)) {
      if(point.timestamp>=since && point.timestamp<=until &&
         point.temperature10>=-400 && point.temperature10<=850 && point.humidity10<=1000) {
        // Neem een echt meetpunt per tijdvak. Zo blijft de hele gekozen periode
        // zichtbaar zonder duizenden punten tegelijk in het geheugen te laden.
        size_t bucket=(uint64_t)(point.timestamp-since)*capacity/(until-since+1UL);
        if(count && bucket<lastBucket) continue;
        if(count && bucket==lastBucket) out[count-1]=point;
        else if(count<capacity) { out[count++]=point; lastBucket=bucket; }
      }
    }
    f.close();
  }
  return count;
}
