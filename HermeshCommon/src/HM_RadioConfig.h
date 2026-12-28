#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <LoRa.h>

namespace HMRadio {
static constexpr long FREQUENCY_HZ = 868E6;
static constexpr uint8_t SPREADING_FACTOR = 7;
static constexpr long BANDWIDTH_HZ = 125E3;
static constexpr uint8_t CODING_RATE = 5; // 4/5
static constexpr uint16_t PREAMBLE_LENGTH = 8;
static constexpr uint8_t SYNC_WORD = 0xF3;
static constexpr int TX_POWER_DBM = 14; // verify regional/sub-band limits before deployment
#if defined(ARDUINO_ARCH_AVR)
// Langere bedrading op de Uno kan bij 1 MHz onbetrouwbare SPI-lezingen geven.
static constexpr uint32_t SPI_HZ = 125000UL;
#else
static constexpr uint32_t SPI_HZ = 1000000UL;
#endif

struct RadioState {
  int ss=-1, reset=-1, dio0=-1;
  uint8_t failures=0;
  uint16_t rxCrcErrors=0, rxPackets=0;
};
inline RadioState& radioState() {
  static RadioState state;
  return state;
}

// SX127x registertoegang voor een begrensde controle van TX_DONE.
inline uint8_t readRadioRegister(int ss, uint8_t reg) {
  SPI.beginTransaction(SPISettings(SPI_HZ, MSBFIRST, SPI_MODE0));
  digitalWrite(ss, LOW);
  SPI.transfer(reg & 0x7F);
  uint8_t value=SPI.transfer(0);
  digitalWrite(ss, HIGH);
  SPI.endTransaction();
  return value;
}
inline void writeRadioRegister(int ss, uint8_t reg, uint8_t value) {
  SPI.beginTransaction(SPISettings(SPI_HZ, MSBFIRST, SPI_MODE0));
  digitalWrite(ss, LOW);
  SPI.transfer(reg | 0x80);
  SPI.transfer(value);
  digitalWrite(ss, HIGH);
  SPI.endTransaction();
}
inline bool radioVersionOk(int ss) {
  for(uint8_t i=0;i<3;i++) {
    if(readRadioRegister(ss,0x42)==0x12)return true;
    delayMicroseconds(80);
  }
  return false;
}
#if defined(ARDUINO_ARCH_AVR)
// De Uno kan bij een mislukte SPI read-modify-write een andere bandbreedte
// achterlaten. Controleer de werkelijk ingestelde modemregisters.
inline bool modemConfigOk(int ss) {
  return readRadioRegister(ss,0x1D)==0x72 &&
         (readRadioRegister(ss,0x1E)&0xFC)==0x74;
}
inline bool linkConfigOk(int ss) {
  return readRadioRegister(ss,0x06)==0xD9 && readRadioRegister(ss,0x07)==0 &&
         readRadioRegister(ss,0x08)==0 && readRadioRegister(ss,0x39)==SYNC_WORD;
}
inline bool stableRegisterMismatch(int ss,uint8_t reg,uint8_t expected) {
  uint8_t first=readRadioRegister(ss,reg);
  if(first==expected)return false;
  delay(1);
  if(readRadioRegister(ss,reg)!=first)return false;
  delay(1);
  return readRadioRegister(ss,reg)==first;
}
inline bool linkConfigConfirmedBad(int ss) {
  return stableRegisterMismatch(ss,0x06,0xD9) || stableRegisterMismatch(ss,0x07,0) ||
         stableRegisterMismatch(ss,0x08,0) || stableRegisterMismatch(ss,0x39,SYNC_WORD);
}
inline bool restoreModemConfig(int ss) {
  LoRa.idle();
  for(uint8_t i=0;i<3;i++) {
    writeRadioRegister(ss,0x1D,0x72); // 125 kHz, 4/5, expliciete header
    writeRadioRegister(ss,0x1E,0x74); // SF7, CRC aan
    if(modemConfigOk(ss))return true;
    delay(2);
  }
  return false;
}
#endif
inline void resumeReceive(int ss) {
#if defined(ARDUINO_ARCH_AVR)
  // LoRa.receive() wijzigt 0x1D via read-modify-write. Gebruik de bekende
  // expliciete headerinstelling om een foutieve SPI-lezing niet terug te schrijven.
  LoRa.idle();
  writeRadioRegister(ss,0x1D,0x72);
  writeRadioRegister(ss,0x40,0x00);
  writeRadioRegister(ss,0x01,0x85);
#else
  LoRa.receive();
#endif
}

inline bool preparePacket(int ss) {
#if defined(ARDUINO_ARCH_AVR)
  return LoRa.beginPacket() && (modemConfigOk(ss) || restoreModemConfig(ss));
#else
  return LoRa.beginPacket();
#endif
}
inline bool writeAndStartPacket(int ss,const uint8_t* data,size_t length) {
#if defined(ARDUINO_ARCH_AVR)
  if(length>255)return false;
  writeRadioRegister(ss,0x0D,0);
  for(size_t i=0;i<length;i++)writeRadioRegister(ss,0x00,data[i]);
  writeRadioRegister(ss,0x22,(uint8_t)length);
  writeRadioRegister(ss,0x01,0x83);
  return true;
#else
  return LoRa.write(data,length)==length && LoRa.endPacket(true);
#endif
}

inline bool begin(int ss, int reset, int dio0) {
  RadioState& state=radioState();
  state.ss=ss; state.reset=reset; state.dio0=dio0;
  // Match de bewezen Arduino-Uno testvolgorde expliciet.
#if !defined(ARDUINO_ARCH_AVR)
  Serial.println(F("Radio: SPI-pinnen instellen"));
#endif
  pinMode(SS, OUTPUT);
  digitalWrite(SS, HIGH);
  pinMode(ss, OUTPUT);
  digitalWrite(ss, HIGH);
  pinMode(reset, OUTPUT);
  digitalWrite(reset, HIGH);
  pinMode(dio0, INPUT);

#if !defined(ARDUINO_ARCH_AVR)
  Serial.println(F("Radio: SPI starten"));
#endif
  SPI.begin();

#if !defined(ARDUINO_ARCH_AVR)
  Serial.println(F("Radio: RFM95 resetten"));
#endif
  digitalWrite(reset, LOW);
  delay(20);
  digitalWrite(reset, HIGH);
  delay(20);

#if !defined(ARDUINO_ARCH_AVR)
  Serial.println(F("Radio: LoRa-pinnen instellen"));
#endif
  LoRa.setPins(ss, reset, dio0);
  // Gebruik dezelfde SPI-klok voor de LoRa-library en registercontroles.
  LoRa.setSPIFrequency(SPI_HZ);

#if !defined(ARDUINO_ARCH_AVR)
  Serial.println(F("Radio: LoRa.begin(868 MHz)"));
#endif
  if (!LoRa.begin(FREQUENCY_HZ)) {
    Serial.println(F("Radio: LoRa.begin mislukt"));
    return false;
  }

#if !defined(ARDUINO_ARCH_AVR)
  Serial.println(F("Radio: radio-instellingen configureren"));
#endif
  LoRa.setSpreadingFactor(SPREADING_FACTOR);
  LoRa.setSignalBandwidth(BANDWIDTH_HZ);
  LoRa.setCodingRate4(CODING_RATE);
  LoRa.setPreambleLength(PREAMBLE_LENGTH);
  LoRa.setSyncWord(SYNC_WORD);
  LoRa.enableCrc();
  LoRa.disableInvertIQ();
  LoRa.setTxPower(TX_POWER_DBM);
#if defined(ARDUINO_ARCH_AVR)
  if(!modemConfigOk(ss) && !restoreModemConfig(ss))return false;
  if(!linkConfigOk(ss)) {
    LoRa.idle();
    writeRadioRegister(ss,0x06,0xD9);writeRadioRegister(ss,0x07,0);writeRadioRegister(ss,0x08,0);
    writeRadioRegister(ss,0x39,SYNC_WORD);
    if(!linkConfigOk(ss))return false;
  }
#endif
  resumeReceive(ss);
#if !defined(ARDUINO_ARCH_AVR)
  Serial.println(F("Radio: initialisatie geslaagd"));
#endif
  state.failures=0;
  return true;
}

// LoRa.endPacket() zonder async kan in library 0.8.0 onbeperkt wachten.
// Behoud synchrone pakketvolgorde, met een tijdslimiet en radioherstel.
inline bool sendPacket(const uint8_t* data, size_t length) {
  RadioState& state=radioState();
  if(state.ss<0 || !data || !length) return false;
  static uint32_t lastRecovery=0;
  if(state.failures>=3 && (uint32_t)(millis()-lastRecovery)>=10000UL) {
    lastRecovery=millis();
    Serial.println(F("Radio: herinitialisatie na verzendfouten"));
    if(!begin(state.ss,state.reset,state.dio0)) return false;
  }
  bool ok=false;uint8_t reason=1;
  if(radioVersionOk(state.ss)) {
    LoRa.idle();
    reason=2;
    if(preparePacket(state.ss)) {
      writeRadioRegister(state.ss,0x12,0x08);
      reason=3;
      if(writeAndStartPacket(state.ss,data,length)) {
        reason=4;
        uint32_t started=millis();
        bool transmitting=false;
        while((uint32_t)(millis()-started)<1000UL) {
          uint8_t mode=readRadioRegister(state.ss,0x01)&0x07;
          if(mode==0x03) transmitting=true;
          uint8_t irq=readRadioRegister(state.ss,0x12);
          // Een zwevende MISO kan FF teruggeven. Dat is geen TxDone.
          if(irq!=0xff && radioVersionOk(state.ss) &&
             ((transmitting && mode==0x01) || (irq&0x08))) {
            ok=true; break;
          }
          delay(2);
        }
        if(!ok) {
          Serial.print(F("Radio TX timeout IRQ="));Serial.print(readRadioRegister(state.ss,0x12),HEX);
          Serial.print(F(" OP="));Serial.print(readRadioRegister(state.ss,0x01),HEX);
          Serial.print(F(" VER="));Serial.println(readRadioRegister(state.ss,0x42),HEX);
        }
      }
      LoRa.idle();
      writeRadioRegister(state.ss,0x12,0x08);
    }
    LoRa.idle();
  }
  // Blijf na elk pakket continu luisteren, ook na een verzendfout.
  resumeReceive(state.ss);
  if(ok) state.failures=0;
  else {
    if(state.failures<3) ++state.failures;
    Serial.print(F("Radio TX fout "));Serial.println(reason);
  }
  return ok;
}

inline int receivePacket(uint8_t* data,size_t capacity) {
  RadioState& state=radioState();
  if(state.ss<0 || !data)return 0;
  // Controleer ook de ontvangstmodus. Een mislukte SPI-schrijfactie kan de
  // radio in standby laten staan terwijl de software nog ontvangst verwacht.
  static uint32_t lastCheck=0,lastRecovery=0,lastPoll=0;
  static uint8_t badChecks=0;
#if defined(ARDUINO_ARCH_AVR)
  static uint8_t badConfigChecks=0;
  static uint32_t lastConfigCheck=0;
#endif
  uint32_t now=millis();
  if((uint32_t)(now-lastCheck)>=1000UL) {
    lastCheck=now;
    bool configFault=false;
    uint8_t version=readRadioRegister(state.ss,0x42);
    uint8_t mode=readRadioRegister(state.ss,0x01);
    if(version!=0x12 && radioVersionOk(state.ss)) {
      version=0x12;mode=readRadioRegister(state.ss,0x01);
    }
    if(version==0x12 && (mode&0x87)!=0x85) {
      resumeReceive(state.ss);
      mode=readRadioRegister(state.ss,0x01);
    }
#if defined(ARDUINO_ARCH_AVR)
    if((uint32_t)(now-lastConfigCheck)>=5000UL) {
      lastConfigCheck=now;
      if(version==0x12 && linkConfigConfirmedBad(state.ss)) {
        if(badConfigChecks<3)++badConfigChecks;
        if(badConfigChecks>=3) {configFault=true;badChecks=2;badConfigChecks=0;}
      } else badConfigChecks=0;
    }
    if(version==0x12 && !modemConfigOk(state.ss) && !modemConfigOk(state.ss)) {
      uint8_t c1=readRadioRegister(state.ss,0x1D),c2=readRadioRegister(state.ss,0x1E);
      bool restored=restoreModemConfig(state.ss);
      resumeReceive(state.ss);
      if(!restored)version=0;
      Serial.print(restored ? F("Radio: modeminstellingen hersteld ") : F("Radio: modemherstel mislukt "));
      Serial.print(c1,HEX);Serial.print('/');Serial.println(c2,HEX);
    }
#endif
    if(configFault || version!=0x12 || (mode&0x87)!=0x85) {
      if(badChecks<3)++badChecks;
    } else badChecks=0;
    if(badChecks>=3 &&
       (uint32_t)(now-lastRecovery)>=5000UL) {
      lastRecovery=now;
      Serial.print(configFault ? F("Radio: linkinstellingen herstellen, versie=") : F("Radio: SPI of ontvangstmodus herstellen, versie="));
      Serial.print(version,HEX);Serial.print(F(" mode="));Serial.println(mode,HEX);
      begin(state.ss,state.reset,state.dio0);
      badChecks=0;
    }
  }
  if((uint32_t)(now-lastPoll)<2UL)return 0;
  lastPoll=now;
  uint8_t flags=readRadioRegister(state.ss,0x12);
  if(flags==0xff)return 0; // Ongeldige SPI-lezing niet als pakket interpreteren.
  if(!(flags&0x40))return 0;
#if defined(ARDUINO_ARCH_AVR)
  uint8_t confirm=readRadioRegister(state.ss,0x12);
  if(confirm==0xff || (confirm&0x60)!=(flags&0x60))return 0;
#endif
  if(!radioVersionOk(state.ss))return 0;
  LoRa.idle();
  writeRadioRegister(state.ss,0x12,flags);
  int count=readRadioRegister(state.ss,0x13);
  if(flags&0x20) {
    ++state.rxCrcErrors;
#if defined(HM_RADIO_DIAGNOSTICS)
    Serial.println(F("Radio RX CRC fout"));
#endif
    resumeReceive(state.ss);return 0;
  }
  if(count<=0 || (size_t)count>capacity) {resumeReceive(state.ss);return 0;}
  writeRadioRegister(state.ss,0x0D,readRadioRegister(state.ss,0x10));
  for(int i=0;i<count;i++)data[i]=readRadioRegister(state.ss,0x00);
  ++state.rxPackets;
  resumeReceive(state.ss);
  return count;
}
}
