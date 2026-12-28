#include "HM_Secure.h"
#include <AES.h>
#include <SHA256.h>
#include <string.h>

namespace HMSecure {
#if defined(ARDUINO_ARCH_AVR)
#define HM_NOINLINE __attribute__((noinline))
static SHA256 shaScratch;
#else
#define HM_NOINLINE
#endif
static void put32(uint8_t* p,uint32_t v) {for(int i=0;i<4;i++)p[i]=v>>(8*i);}
static uint32_t get32(const uint8_t* p) {return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void put16(uint8_t* p,uint16_t v) {p[0]=v;p[1]=v>>8;}
static bool equal(const uint8_t* a,const uint8_t* b,size_t n) {
  uint8_t d=0;for(size_t i=0;i<n;i++)d|=a[i]^b[i];return d==0;
}
void Session::clear() {volatile uint8_t* p=(volatile uint8_t*)this;for(size_t i=0;i<sizeof(*this);i++)p[i]=0;}
HM_NOINLINE void mac(const uint8_t key[32],const uint8_t* data,size_t n,uint8_t out[32]) {
#if defined(ARDUINO_ARCH_AVR)
  SHA256& h=shaScratch;h.reset();
#else
  SHA256 h;
#endif
  h.resetHMAC(key,32);h.update(data,n);h.finalizeHMAC(key,32,out,32);h.clear();
}
static void helloMac(const Hermesh::Frame& f,const uint8_t key[32],uint8_t len,uint8_t out[32]) {
  uint8_t data[9];data[0]='H';data[1]='M';data[2]=f.type==Hermesh::MessageType::PAIR_REQUEST?0:(uint8_t)f.type;
  put32(data+3,f.nodeId);data[7]=f.address;data[8]=len;
#if defined(ARDUINO_ARCH_AVR)
  SHA256& h=shaScratch;h.reset();
#else
  SHA256 h;
#endif
  h.resetHMAC(key,32);h.update(data,sizeof(data));h.update(f.payload,len);
  h.finalizeHMAC(key,32,out,16);h.clear();
}
void signHello(Hermesh::Frame& f,const uint8_t key[32],uint8_t len) {
  if(len>16)return;uint8_t tag[16];helloMac(f,key,len,tag);
  memcpy(f.payload+len,tag,16);f.length=len+16;memset(tag,0,sizeof(tag));
}
bool verifyHello(const Hermesh::Frame& f,const uint8_t key[32],uint8_t len) {
  if(len>16 || f.length!=len+16)return false;
  uint8_t tag[16];helloMac(f,key,len,tag);bool ok=equal(tag,f.payload+len,16);memset(tag,0,sizeof(tag));return ok;
}
HM_NOINLINE void derive(Session& s,const uint8_t key[32],uint32_t id,const uint8_t context[16],bool nodeSide) {
  s.clear();uint8_t extended[24];extended[0]='H';extended[1]='M';extended[2]='4';
  put32(extended+3,id);memcpy(extended+7,context,16);
  extended[23]='N';mac(key,extended,24,nodeSide?s.txKey:s.rxKey);
  extended[23]='G';mac(key,extended,24,nodeSide?s.rxKey:s.txKey);
  memcpy(s.prefix,context,8);memset(extended,0,sizeof(extended));
  s.ready=true;
}
// De eerste helft van de afgeleide sleutel is voor AES-CTR, de tweede voor HMAC.
static HM_NOINLINE void crypt(const uint8_t key[16],const uint8_t prefix[8],uint32_t counter,
                              const uint8_t* in,uint8_t* out,uint8_t len) {
  AESTiny128 aes; aes.setKey(key,16);
  uint8_t block[16],stream[16];memcpy(block,prefix,8);put32(block+8,counter);
  uint32_t index=0;
  while(len) {
    put32(block+12,index++);aes.encryptBlock(stream,block);
    uint8_t count=len<16?len:16;
    for(uint8_t i=0;i<count;i++)out[i]=in[i]^stream[i];
    in+=count;out+=count;len-=count;
  }
  aes.clear();memset(block,0,sizeof(block));memset(stream,0,sizeof(stream));
}
static HM_NOINLINE void packetMac(const uint8_t key[16],const uint8_t* data,size_t n,uint8_t tag[32]) {
#if defined(ARDUINO_ARCH_AVR)
  SHA256& h=shaScratch;h.reset();
#else
  SHA256 h;
#endif
  h.resetHMAC(key,16);h.update(data,n);h.finalizeHMAC(key,16,tag,32);h.clear();
}
HM_NOINLINE bool seal(Session& s,const Hermesh::Frame& f,uint8_t* out,size_t cap,size_t& n) {
  n=0;if(!s.ready||f.length>Hermesh::MAX_PAYLOAD||cap<32+f.length||s.tx==0xffffffffUL)return false;
  uint32_t counter=++s.tx;
  put16(out,Hermesh::MAGIC);out[2]=4;out[3]=(uint8_t)f.type;put32(out+4,f.nodeId);
  out[8]=f.address;put16(out+9,f.sequence);out[11]=f.length;put32(out+12,counter);
  crypt(s.txKey,s.prefix,counter,f.payload,out+16,f.length);
  uint8_t tag[32];packetMac(s.txKey+16,out,16+f.length,tag);
  memcpy(out+16+f.length,tag,16);memset(tag,0,sizeof(tag));n=32+f.length;return true;
}
HM_NOINLINE bool open(Session& s,const uint8_t* raw,size_t n,Hermesh::Frame& f) {
  if(!s.ready||n<32||n>WIRE_MAX||raw[0]!=(uint8_t)Hermesh::MAGIC||
     raw[1]!=(uint8_t)(Hermesh::MAGIC>>8)||raw[2]!=4)return false;
  uint8_t len=raw[11];if(len>Hermesh::MAX_PAYLOAD||n!=32+len)return false;
  uint32_t counter=get32(raw+12);if(!counter||counter<=s.rx)return false;
  uint8_t tag[32];packetMac(s.rxKey+16,raw,16+len,tag);
  bool authentic=equal(tag,raw+16+len,16);memset(tag,0,sizeof(tag));
  if(!authentic)return false;
  uint8_t type=raw[3];if(!((type>=1&&type<=16)||type==READY||type==READY_ACK)){memset(f.payload,0,sizeof(f.payload));return false;}
  crypt(s.rxKey,s.prefix,counter,raw+16,f.payload,len);
  s.rx=counter;f.type=(Hermesh::MessageType)type;f.nodeId=get32(raw+4);
  f.address=raw[8];f.sequence=(uint16_t)raw[9]|((uint16_t)raw[10]<<8);f.length=len;
  return true;
}
}
