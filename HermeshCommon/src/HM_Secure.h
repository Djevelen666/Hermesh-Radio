#pragma once
#include "HM_Protocol.h"

namespace HMSecure {
// Hello en challenge gebruiken de bestaande CRC-framing plus een HMAC.
static const uint8_t HELLO=17, CHALLENGE=18, READY=19, READY_ACK=20;
static const size_t WIRE_MAX=12+4+Hermesh::MAX_PAYLOAD+16;
struct Session {
  uint8_t txKey[32]={0}, rxKey[32]={0}, prefix[8]={0};
  uint32_t tx=0, rx=0;
  bool ready=false;
  void clear();
};
void mac(const uint8_t key[32],const uint8_t* data,size_t n,uint8_t out[32]);
void signHello(Hermesh::Frame& f,const uint8_t key[32],uint8_t dataLength);
bool verifyHello(const Hermesh::Frame& f,const uint8_t key[32],uint8_t dataLength);
void derive(Session& s,const uint8_t key[32],uint32_t nodeId,
            const uint8_t context[16],bool nodeSide);
bool seal(Session& s,const Hermesh::Frame& f,uint8_t* out,size_t cap,size_t& n);
bool open(Session& s,const uint8_t* raw,size_t n,Hermesh::Frame& f);
}
