#include "HM_NodeStorage.h"
#include <HM_Protocol.h>
#include <HM_AhtConfig.h>
#include <string.h>
#if defined(ARDUINO_ARCH_AVR)
#include <avr/eeprom.h>
#endif

namespace HMNodeStorage {
// Gebruik op AVR de directe blokroutine voor samengestelde EEPROM-records.
template<typename T> static void store(int offset,const T& value) {
#if defined(ARDUINO_ARCH_AVR)
  eeprom_update_block(&value,(void*)(uintptr_t)offset,sizeof(T));
#else
  EEPROM.put(offset,value);
#endif
}
static constexpr uint16_t RECORD_MAGIC = 0x484E;
static constexpr uint16_t CONFIG_MAGIC = 0x4843;
static constexpr int CONFIG_OFFSET = 32;
struct StoredConfig { uint16_t magic; Config config; uint16_t crc; };
uint16_t checksum(const Record& r) {
  uint8_t bytes[8] = {(uint8_t)r.magic,(uint8_t)(r.magic>>8), (uint8_t)r.nodeId,(uint8_t)(r.nodeId>>8),(uint8_t)(r.nodeId>>16),(uint8_t)(r.nodeId>>24),r.address,r.paired};
  return Hermesh::crc16(bytes, sizeof(bytes));
}
static uint16_t configCrc(const StoredConfig& s) {
  return Hermesh::crc16((const uint8_t*)&s.config, sizeof(s.config));
}
bool load(Record& r) {
  EEPROM.get(0, r);
  if (r.magic != RECORD_MAGIC || r.nodeId == 0 || r.paired > 1 || r.checksum != checksum(r)) return false;
  if (r.paired && (r.address == 0 || r.address == 255)) return false;
  return true;
}
bool save(const Record& in) {
  Record r = in; r.magic = RECORD_MAGIC; r.checksum = checksum(r);
  uint16_t invalid=0;store(0,invalid);
  store(2,r.nodeId);store(6,r.address);store(7,r.paired);store(8,r.checksum);store(0,r.magic);
  Record verify; EEPROM.get(0, verify);
  return verify.magic == r.magic && verify.nodeId == r.nodeId && verify.address == r.address && verify.paired == r.paired && verify.checksum == r.checksum;
}
void defaultConfig(Config& c) {
  memset(&c, 0, sizeof(c)); c.enabledMask = 0; c.i2cEnabled = 0;
  const char* names[IO_COUNT] = {"A0","A1","A2","A3","D4","D7","D5","D6"};
  for (uint8_t i=0;i<IO_COUNT;++i) strncpy(c.names[i], names[i], NAME_LENGTH);
}
bool loadConfig(Config& c) {
  uint16_t magic=0,crc=0;
  EEPROM.get(CONFIG_OFFSET,magic);
  EEPROM.get(CONFIG_OFFSET+2,c);
  EEPROM.get(CONFIG_OFFSET+2+sizeof(c),crc);
  if (magic != CONFIG_MAGIC || c.i2cEnabled > 1 || crc != Hermesh::crc16((const uint8_t*)&c,sizeof(c))) {
    defaultConfig(c); return false;
  }
  for(uint8_t i=0;i<IO_COUNT;++i) c.names[i][NAME_LENGTH]=0;
  return true;
}
bool saveConfig(Config& c) {
  c.i2cEnabled=c.i2cEnabled?1:0;
  for(uint8_t i=0;i<IO_COUNT;++i) c.names[i][NAME_LENGTH]=0;
  const uint16_t expected=Hermesh::crc16((const uint8_t*)&c,sizeof(c));
  uint16_t invalid=0;
  store(CONFIG_OFFSET,invalid);
  store(CONFIG_OFFSET+2,c);
  store(CONFIG_OFFSET+2+sizeof(c),expected);
  store(CONFIG_OFFSET,CONFIG_MAGIC);
  uint16_t magic=0,crc=0;
  EEPROM.get(CONFIG_OFFSET,magic);
  EEPROM.get(CONFIG_OFFSET+2+sizeof(c),crc);
  if(magic!=CONFIG_MAGIC || crc!=expected)return false;
  const uint8_t* bytes=(const uint8_t*)&c;
  for(size_t i=0;i<sizeof(c);++i) if(EEPROM.read(CONFIG_OFFSET+2+i)!=bytes[i])return false;
  return true;
}
// Afzonderlijke EEPROM-regio. Een bootnummer wordt pas gebruikt na verificatie.
static const int KEY_OFFSET=200, BOOT_A=256, BOOT_B=272;
// Los record na de sleutel- en bootrecords bewaart het meetinterval.
static const int AHT_OFFSET=304;
struct AhtRecord { uint16_t magic, seconds, inverse; };
static const uint16_t AHT_MAGIC=0x4841;
uint16_t loadAhtInterval() {
  AhtRecord r; EEPROM.get(AHT_OFFSET,r);
  if(r.magic!=AHT_MAGIC || r.inverse!=(uint16_t)~r.seconds || !Hermesh::validAhtInterval(r.seconds))
    return Hermesh::AHT_INTERVAL_DEFAULT;
  return r.seconds;
}
bool saveAhtInterval(uint16_t seconds) {
  if(!Hermesh::validAhtInterval(seconds) || EEPROM.length()<AHT_OFFSET+(int)sizeof(AhtRecord)) return false;
  uint16_t invalid=0; store(AHT_OFFSET,invalid);
  store(AHT_OFFSET+2,seconds);
  uint16_t inverse=(uint16_t)~seconds; store(AHT_OFFSET+4,inverse);
  store(AHT_OFFSET,AHT_MAGIC);
  AhtRecord check; EEPROM.get(AHT_OFFSET,check);
  return check.magic==AHT_MAGIC && check.seconds==seconds && check.inverse==inverse;
}
static const uint16_t KEY_MAGIC=0x4853, BOOT_MAGIC=0x4842;
struct KeyRecord {uint16_t magic;uint8_t key[32];uint16_t crc;};
struct BootRecord {uint16_t magic;uint32_t value, inverse;};
static bool readBoot(int offset,BootRecord& r) {
  EEPROM.get(offset,r);return r.magic==BOOT_MAGIC && r.inverse==~r.value;
}
static bool writeBoot(int offset,uint32_t value) {
  uint16_t invalid=0;store(offset,invalid);
  BootRecord r;r.magic=BOOT_MAGIC;r.value=value;r.inverse=~value;
  store(offset+sizeof(r.magic),r.value);
  store(offset+sizeof(r.magic)+sizeof(r.value),r.inverse);
  store(offset,r.magic);
  BootRecord v;return readBoot(offset,v)&&v.value==value;
}
bool loadKey(uint8_t key[32]) {
  KeyRecord r;EEPROM.get(KEY_OFFSET,r);
  bool ok=r.magic==KEY_MAGIC && r.crc==Hermesh::crc16(r.key,32);
  if(ok)memcpy(key,r.key,32);
  memset(&r,0,sizeof(r));return ok;
}
bool provisionKey(const uint8_t key[32]) {
  uint8_t old[32];bool same=loadKey(old)&&memcmp(old,key,32)==0;memset(old,0,sizeof(old));
  if(same || EEPROM.length()<BOOT_B+(int)sizeof(BootRecord))return false;
  uint16_t invalid=0;store(KEY_OFFSET,invalid);store(BOOT_A,invalid);store(BOOT_B,invalid);
  if(!writeBoot(BOOT_A,0))return false;
  KeyRecord r;r.magic=KEY_MAGIC;memcpy(r.key,key,32);r.crc=Hermesh::crc16(key,32);
  store(KEY_OFFSET+2,r.key);store(KEY_OFFSET+34,r.crc);store(KEY_OFFSET,r.magic);
  memset(&r,0,sizeof(r));uint8_t check[32];bool ok=loadKey(check)&&memcmp(check,key,32)==0;
  memset(check,0,sizeof(check));return ok;
}
bool advanceBoot(uint32_t& boot) {
  BootRecord a,b;bool av=readBoot(BOOT_A,a),bv=readBoot(BOOT_B,b);
  if(!av&&!bv)return false;
  uint32_t highest=av&&bv?(a.value>b.value?a.value:b.value):(av?a.value:b.value);
  if(highest==0xffffffffUL)return false;
  int target=(!av || (bv&&a.value<=b.value))?BOOT_A:BOOT_B;
  boot=highest+1;return writeBoot(target,boot);
}
bool clearKey() {
  if(EEPROM.length()<BOOT_B+(int)sizeof(BootRecord))return false;
  // Maak de sleutel eerst ongeldig; onderbreking tijdens wissen kan hem dan
  // niet opnieuw bruikbaar maken. Node-ID en IO-configuratie blijven staan.
  uint16_t invalid=0;
  store(KEY_OFFSET,invalid);
  store(BOOT_A,invalid);
  store(BOOT_B,invalid);
  uint8_t blank[32]={0};
  store(KEY_OFFSET+2,blank);
  store(KEY_OFFSET+34,invalid);
  KeyRecord check;EEPROM.get(KEY_OFFSET,check);
  bool ok=check.magic!=KEY_MAGIC && memcmp(check.key,blank,sizeof(blank))==0;
  memset(&check,0,sizeof(check));
  return ok;
}
}
