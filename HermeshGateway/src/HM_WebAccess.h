#pragma once
#include <WebServer.h>
#include <FS.h>

class HMWebAccess {
public:
  bool begin(fs::FS& fs);
  bool gate(WebServer& server, Middleware::Callback next);
  bool permitted(WebServer& server, bool admin=false);
  int authenticatedDevice(WebServer& server) { return identify(server); }
  bool activeDevice(uint8_t id) const { return id<8 && entries[id].active; }
  void routes(WebServer& server);
  // Physical USB recovery: rotate only the owner credential, keeping all
  // other browsers and installation data intact.
  bool rotateAdminFromUsb(String& newToken);
private:
  struct Entry { char name[25]={0}; char hash[65]={0}; bool active=false; };
  struct Invite { char name[25]={0}; char hash[65]={0}; uint32_t expiresAt=0; bool active=false; };
  Entry entries[8];
  Invite invites[7];
  fs::FS* fs=nullptr;
  uint8_t failures=0;
  uint32_t blockedUntil=0;
  bool claimAvailable=false, ownerClaimed=false;
  bool save();
  int identify(WebServer& server);
  bool sameOrigin(WebServer& server);
  void claim(WebServer& server);
  void createInvite(WebServer& server);
  void redeemInvite(WebServer& server);
};
