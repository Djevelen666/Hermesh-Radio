#define HM_STACK_DIAGNOSTICS
#include <SPI.h>
#include <HM_RadioConfig.h>
#include <HM_Node.h>
#include <ctype.h>
#if defined(ARDUINO_ARCH_AVR)
#include <avr/wdt.h>
// De watchdog blijft na een AVR-reset actief totdat hij vroeg wordt uitgezet.
uint8_t resetFlags __attribute__((section(".noinit")));
void disableWatchdogEarly() __attribute__((naked,used,section(".init3")));
void disableWatchdogEarly() { resetFlags=MCUSR;MCUSR=0;wdt_disable(); }
#endif

// Voorlopige ATmega328P-pinnen; controleer tegen de node-PCB.
static const uint8_t LORA_SS=10, LORA_RESET=9, LORA_DIO0=2;
HMNode node;
void handleSerialCommand();

#if defined(ARDUINO_ARCH_AVR) && defined(HM_STACK_DIAGNOSTICS)
extern unsigned char __heap_start;
extern void* __brkval;
static uint8_t* stackBottom() { return __brkval ? (uint8_t*)__brkval : &__heap_start; }
static void markStack() {
  uint8_t* p=stackBottom(); uint8_t* end=(uint8_t*)(SP-64);
  while(p<end) *p++=0xA5;
}
static unsigned stackMargin() {
  uint8_t* p=stackBottom(); unsigned n=0;
  while(p<(uint8_t*)RAMEND && *p==0xA5) {++p;++n;}
  return n;
}
#endif

void setup() {
#if defined(ARDUINO_ARCH_AVR) && defined(HM_STACK_DIAGNOSTICS)
  markStack();
#endif
  // D3 blijft vrij voor de radioverbinding; de vier Node-uitgangen starten LOW.
  const uint8_t earlySafeOutputs[] = {4, 5, 6, 7};
  for (uint8_t i = 0; i < 4; ++i) {
    digitalWrite(earlySafeOutputs[i], LOW);
    pinMode(earlySafeOutputs[i], OUTPUT);
    digitalWrite(earlySafeOutputs[i], LOW);
  }
  Serial.begin(115200);
  while (!Serial) {}
  Serial.println(F("Hermesh Node v0.1.2 boot"));
#if defined(ARDUINO_ARCH_AVR)
  Serial.print(F("Reset flags="));Serial.println(resetFlags,HEX);
#endif
  Serial.println(F("Radio: wacht 1 s"));
  delay(1000);
  while (!HMRadio::begin(LORA_SS, LORA_RESET, LORA_DIO0)) {
    Serial.println(F("RFM95 fout; herhaal over 2 s"));
    delay(2000);
  }
  Serial.println(F("RFM95 ready"));
  if (!node.begin()) {
    Serial.println(F("EEPROM fout; stuur status voor details"));
    while (true) {handleSerialCommand();delay(10);}
  }
  Serial.print(F("Node ID: ")); Serial.println(node.nodeId(), HEX);
  Serial.print(F("Paired: ")); Serial.println(node.paired() ? F("yes") : F("no"));
}

static int hexDigit(char c) {
  if(c>='0'&&c<='9')return c-'0';
  if(c>='a'&&c<='f')return c-'a'+10;
  if(c>='A'&&c<='F')return c-'A'+10;
  return -1;
}
static void reportRadioRegisters() {
  Serial.print(F("Node radio ver=")); Serial.print(HMRadio::readRadioRegister(LORA_SS,0x42),HEX);
  Serial.print(F(" op=")); Serial.print(HMRadio::readRadioRegister(LORA_SS,0x01),HEX);
  Serial.print(F(" sync=")); Serial.print(HMRadio::readRadioRegister(LORA_SS,0x39),HEX);
  Serial.print(F(" frf="));
  for(uint8_t reg=0x06;reg<=0x08;reg++){uint8_t v=HMRadio::readRadioRegister(LORA_SS,reg);if(v<16)Serial.print('0');Serial.print(v,HEX);}
  Serial.print(F(" modem=")); Serial.print(HMRadio::readRadioRegister(LORA_SS,0x1D),HEX);
  Serial.print('/'); Serial.print(HMRadio::readRadioRegister(LORA_SS,0x1E),HEX);
  Serial.print(F(" pa=")); Serial.println(HMRadio::readRadioRegister(LORA_SS,0x09),HEX);
}
void handleSerialCommand() {
  static char cmd[76];static uint8_t used=0;
  while(Serial.available()) {
    char c=Serial.read();
    if(c!='\r' && c!='\n') {if(used<sizeof(cmd)-1)cmd[used++]=c;continue;}
    if(!used)continue;
    cmd[used]=0;
    if(used==74 && !strncmp(cmd,"securekey ",10)) {
      uint8_t key[32];bool valid=true;
      for(uint8_t i=0;i<32;i++) {
        int a=hexDigit(cmd[10+2*i]),b=hexDigit(cmd[11+2*i]);
        if(a<0||b<0){valid=false;break;}key[i]=(a<<4)|b;
      }
      bool ok=valid && node.provisionKey(key);memset(key,0,sizeof(key));
      memset(cmd,0,sizeof(cmd));used=0;
      Serial.println(ok?F("KEY OK"):F("KEY FOUT"));
#if defined(ARDUINO_ARCH_AVR)
      if(ok){Serial.flush();wdt_enable(WDTO_15MS);while(true){}}
#endif
    } else if(used>=19 && used<=21 && !strncmp(cmd,"repairid ",9) && cmd[17]==' ') {
      HMNodeStorage::Record stored;EEPROM.get(0,stored);
      bool valid=true;uint32_t id=0;
      for(uint8_t i=9;i<17;i++){int v=hexDigit(cmd[i]);if(v<0){valid=false;break;}id=(id<<4)|(uint8_t)v;}
      int address=atoi(cmd+18);
      bool ok=valid && id && address>0 && address<255 && stored.magic==0x4842 &&
              stored.checksum!=HMNodeStorage::checksum(stored);
      if(ok){HMNodeStorage::Record repaired{};repaired.nodeId=id;repaired.address=address;repaired.paired=1;ok=HMNodeStorage::save(repaired);}
      Serial.println(ok?F("REPAIRID OK"):F("REPAIRID FOUT"));
#if defined(ARDUINO_ARCH_AVR)
      if(ok){Serial.flush();wdt_enable(WDTO_15MS);while(true){}}
#endif
    } else if(!strcasecmp(cmd,"resetpair")) {
      Serial.println(node.resetPairing()?F("Pairing gewist"):F("EEPROM fout"));
    } else if(!strcasecmp(cmd,"status")) {
      Serial.print(F("Node ID="));Serial.print(node.nodeId(),HEX);
      Serial.print(F(" paired="));Serial.println(node.paired());
      HMNodeStorage::Record stored;EEPROM.get(0,stored);
      Serial.print(F("EEP M="));Serial.print(stored.magic,HEX);
      Serial.print(F(" id="));Serial.print(stored.nodeId,HEX);
      Serial.print(F(" crc="));Serial.println(stored.checksum==HMNodeStorage::checksum(stored));
    } else if(!strcasecmp(cmd,"radio")) reportRadioRegisters();
    else if(!strcasecmp(cmd,"radioreset")) {
      bool ok=HMRadio::begin(LORA_SS,LORA_RESET,LORA_DIO0);
      Serial.println(ok?F("RF restart OK"):F("RF restart fout"));
    } else if(!strcasecmp(cmd,"help")) Serial.println(F("resetpair, status, radio, radioreset, help"));
    else Serial.println(F("Onbekend; stuur help"));
    memset(cmd,0,sizeof(cmd));used=0;
  }
}

void loop() {
  handleSerialCommand();
  node.poll();
  static uint32_t lastLog=0;
  if (millis()-lastLog>10000UL) {
    lastLog=millis();
    Serial.print(F("Node ID=")); Serial.print(node.nodeId(),HEX);
    Serial.print(F(" address=")); Serial.print(node.address());
    Serial.print(F(" paired=")); Serial.println(node.paired());
    Serial.print(F("RF sec="));Serial.print(node.securityState());
    Serial.print(F(" op="));Serial.print(HMRadio::readRadioRegister(LORA_SS,0x01),HEX);
    Serial.print(F(" crc="));Serial.print(HMRadio::radioState().rxCrcErrors);
    Serial.print(F(" rx="));Serial.println(HMRadio::radioState().rxPackets);
#if defined(ARDUINO_ARCH_AVR) && defined(HM_STACK_DIAGNOSTICS)
    Serial.print(F("Stack margin=")); Serial.println(stackMargin());
#endif
  }
}
