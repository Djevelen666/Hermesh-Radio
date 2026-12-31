#include "HM_WebAccess.h"
#include <WiFi.h>
#include <esp_random.h>
#include <mbedtls/md.h>
#include <ctype.h>

static const char* ACCESS_FILE="/hm_web_access.cfg";
static const char LOGIN_PAGE[] PROGMEM=R"HTML(
<!doctype html><html lang="nl"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hermesh aanmelden</title>
<style>body{font:16px system-ui;background:#101820;color:#e8eef2;max-width:420px;margin:12vh auto;padding:16px}input,button{box-sizing:border-box;font:inherit;padding:12px;width:100%;margin:8px 0;border-radius:8px}button{background:#2459a6;color:white;border:0}p{color:#cbd5e1}a{color:#9bc4ff}.invite-pending #login,.invite-pending .login-help{display:none}html:not(.invite-pending) .invite-only{display:none}</style>
<script>if(new URLSearchParams(location.hash.slice(1)).get('invite'))document.documentElement.classList.add('invite-pending');</script>
<h1 class="login-help">Hermesh aanmelden</h1><h1 class="invite-only">Hermesh koppelen</h1><p class="login-help">Gebruik je persoonlijke toegangscode of open een uitnodiging.</p>
<p class="invite-only" role="status">Uitnodiging verwerken… Je toestel wordt gekoppeld.</p>
<form id="login"><label>Toegangscode<input id="token" type="password" required autocomplete="current-password"></label>
<button>Open dashboard</button></form><p class="login-help"><a href="hermesh://scan-invite">Uitnodiging scannen met de Hermesh-app</a></p><p id="result" role="status"></p>
<script>
async function signIn(token){const r=await fetch('/api/login',{method:'POST',headers:{'X-Hermesh-Request':'1','Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({token})});if(!r.ok)throw Error(r.status===429?'Probeer het later opnieuw.':'Toegang geweigerd.');location.replace('/');}
document.getElementById('login').addEventListener('submit',async e=>{
 e.preventDefault();const result=document.getElementById('result');
 try {await signIn(document.getElementById('token').value);
 }catch(err){result.textContent=err.message||'Verbinding mislukt.';}
});
async function acceptInvite(code){const result=document.getElementById('result');try{const r=await fetch('/api/access/redeem',{method:'POST',headers:{'X-Hermesh-Request':'1','Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({code,name:'Nieuwe browser'})});if(!r.ok)throw Error('Uitnodiging is verlopen, al gebruikt of ongeldig.');const data=await r.json();await signIn(data.token);}catch(err){document.documentElement.classList.remove('invite-pending');result.textContent=err.message||'Uitnodiging accepteren mislukt.';}}
const invite=new URLSearchParams(location.hash.slice(1)).get('invite');if(invite){history.replaceState(null,'',location.pathname);acceptInvite(invite);}
</script></html>)HTML";
static const char CLAIM_PAGE[] PROGMEM=R"HTML(
<!doctype html><html lang="nl"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hermesh eerste beheerder</title>
<style>body{font:16px system-ui;background:#101820;color:#e8eef2;max-width:420px;margin:12vh auto;padding:16px}input,button{box-sizing:border-box;font:inherit;padding:12px;width:100%;margin:8px 0;border-radius:8px}button{background:#2459a6;color:white;border:0}p{color:#cbd5e1}a{color:#9bc4ff}</style>
<h1>Eerste beheerder instellen</h1><p>De eerste app of browser die deze claim uitvoert, krijgt beheerderstoegang. Doe dit op je eigen netwerk en voordat je anderen toegang geeft.</p>
<form id="claim"><button>Dit toestel beheerder maken</button></form><p><a href="/login">Ik heb al een beheerderscode</a></p><p id="result" role="status"></p>
<script>document.getElementById('claim').addEventListener('submit',async e=>{e.preventDefault();const out=document.getElementById('result');try{const r=await fetch('/api/claim',{method:'POST',headers:{'X-Hermesh-Request':'1','Content-Type':'application/x-www-form-urlencoded'},body:''});if(!r.ok)throw Error(r.status===429?'Probeer het over 30 seconden opnieuw.':'Beheerderclaim is niet meer beschikbaar.');const d=await r.json();const login=await fetch('/api/login',{method:'POST',headers:{'X-Hermesh-Request':'1','Content-Type':'application/x-www-form-urlencoded'},body:new URLSearchParams({token:d.token})});if(!login.ok)throw Error('Beheerder aangemaakt; aanmelden mislukt. Open /login.');location.replace('/');}catch(err){out.textContent=err.message||'Claim mislukt.';}});</script></html>)HTML";
static bool hex64(const String& s) {
  if(s.length()!=64)return false;
  for(size_t i=0;i<64;i++) if(!isxdigit((unsigned char)s[i]))return false;
  return true;
}
static String hashToken(const String& token) {
  unsigned char digest[32];
  const mbedtls_md_info_t* md=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if(!md || mbedtls_md(md,(const unsigned char*)token.c_str(),token.length(),digest)!=0)return "";
  const char* hex="0123456789abcdef"; char out[65];
  for(int i=0;i<32;i++){out[i*2]=hex[digest[i]>>4];out[i*2+1]=hex[digest[i]&15];}
  out[64]=0; memset(digest,0,sizeof(digest)); return String(out);
}
static bool equalHash(const char* a,const char* b) {
  if(strlen(a)!=64 || strlen(b)!=64)return false;
  unsigned char diff=0; for(int i=0;i<64;i++)diff|=a[i]^b[i]; return diff==0;
}
bool HMWebAccess::save() {
  if(!fs)return false;
  File f=fs->open("/hm_web_access.tmp","w"); if(!f)return false;
  if(ownerClaimed) f.println("O|1");
  for(int i=0;i<8;i++) if(entries[i].active) f.printf("%d|%s|%s\n",i,entries[i].name,entries[i].hash);
  f.flush(); f.close();
  // Bewaar een herstelkopie als hernoemen mislukt.
  if(fs->exists("/hm_web_access.bak"))fs->remove("/hm_web_access.bak");
  if(fs->exists(ACCESS_FILE) && !fs->rename(ACCESS_FILE,"/hm_web_access.bak"))return false;
  if(!fs->rename("/hm_web_access.tmp",ACCESS_FILE)) {
    if(fs->exists("/hm_web_access.bak"))fs->rename("/hm_web_access.bak",ACCESS_FILE);
    return false;
  }
  fs->remove("/hm_web_access.bak"); return true;
}
bool HMWebAccess::begin(fs::FS& filesystem) {
  fs=&filesystem;
  if(!fs->exists(ACCESS_FILE) && fs->exists("/hm_web_access.bak"))fs->rename("/hm_web_access.bak",ACCESS_FILE);
  if(!fs->exists(ACCESS_FILE)) {
    claimAvailable=true;
    Serial.println(F("Webtoegang: wacht op claim van eerste beheerder"));
    return true;
  }
  File f=fs->open(ACCESS_FILE,"r"); if(!f)return false;
  while(f.available()) {
    String line=f.readStringUntil('\n'); line.trim();
    if(line=="O|1") {
      ownerClaimed=true;
      continue;
    }
    int a=line.indexOf('|'), b=line.indexOf('|',a+1);
    if(a<1 || b<a+2)continue;
    int idx=line.substring(0,a).toInt(); String name=line.substring(a+1,b), hash=line.substring(b+1);
    if(idx<0 || idx>=8 || name.length()>24 || !hex64(hash))continue;
    name.toCharArray(entries[idx].name,sizeof(entries[idx].name));
    hash.toCharArray(entries[idx].hash,sizeof(entries[idx].hash)); entries[idx].active=true;
  }
  f.close();
  if(ownerClaimed && !entries[0].active) ownerClaimed=false;
  claimAvailable=!ownerClaimed;
  return claimAvailable || entries[0].active;
}

bool HMWebAccess::rotateAdminFromUsb(String& newToken) {
  newToken="";
  if(!fs) return false;
  uint8_t bytes[32];
  esp_fill_random(bytes,sizeof(bytes));
  const char* hex="0123456789abcdef";
  char token[65];
  for(int i=0;i<32;i++) { token[2*i]=hex[bytes[i]>>4]; token[2*i+1]=hex[bytes[i]&15]; }
  token[64]=0;
  memset(bytes,0,sizeof(bytes));
  String hash=hashToken(token);
  if(!hex64(hash)) { memset(token,0,sizeof(token)); return false; }
  const Entry previous=entries[0];
  const bool previousOwner=ownerClaimed, previousClaim=claimAvailable;
  strlcpy(entries[0].name,"Beheerder",sizeof(entries[0].name));
  hash.toCharArray(entries[0].hash,sizeof(entries[0].hash));
  entries[0].active=true;
  ownerClaimed=true;
  claimAvailable=false;
  if(!save()) {
    entries[0]=previous;
    ownerClaimed=previousOwner;
    claimAvailable=previousClaim;
    memset(token,0,sizeof(token));
    return false;
  }
  newToken=token;
  memset(token,0,sizeof(token));
  return true;
}
int HMWebAccess::identify(WebServer& s) {
  String cookie=s.header("Cookie"); int pos=0;
  while(pos<(int)cookie.length()) {
    int end=cookie.indexOf(';',pos); if(end<0)end=cookie.length();
    String part=cookie.substring(pos,end); part.trim();
    if(part.startsWith("__Host-Hermesh=")) {
      String token=part.substring(15); if(!hex64(token))return -1;
      String hash=hashToken(token);
      for(int i=0;i<8;i++)if(entries[i].active && equalHash(hash.c_str(),entries[i].hash))return i;
      return -1;
    }
    pos=end+1;
  }
  return -1;
}
bool HMWebAccess::sameOrigin(WebServer& s) {
  String host=s.hostHeader();
  if(host!=WiFi.localIP().toString() && host!="smithome.local")return false;
  return s.header("X-Hermesh-Request")=="1" && s.header("Origin")==String("https://")+host;
}
bool HMWebAccess::permitted(WebServer& s,bool admin) {
  // De backend kan door de TLS-proxy worden bereikt via loopback.
  if(s.client().remoteIP()!=IPAddress(127,0,0,1))return false;
  if(s.method()==HTTP_POST && !sameOrigin(s))return false;
  int id=identify(s); return id>=0 && (!admin || id==0);
}
bool HMWebAccess::gate(WebServer& s,Middleware::Callback next) {
  s.sendHeader("Cache-Control","no-store");
  s.sendHeader("X-Content-Type-Options","nosniff");
  s.sendHeader("X-Frame-Options","DENY");
  s.sendHeader("Strict-Transport-Security","max-age=31536000");
  if(s.client().remoteIP()!=IPAddress(127,0,0,1)) {s.send(403,"text/plain","Forbidden");return true;}
  if(s.method()==HTTP_POST && !sameOrigin(s)) {s.send(403,"text/plain","Forbidden");return true;}
  // Deze bestanden bevatten alleen frontendcode. Laat een verlopen sessie de
  // pagina opmaken en de gebruiker via /api/status naar /login sturen.
  if(s.method()==HTTP_GET && (s.uri()=="/style.css" || s.uri()=="/app.js" || s.uri()=="/qrcode.js")) return next();
  if(claimAvailable && s.uri()=="/" && s.method()==HTTP_GET && identify(s)<0) {s.sendHeader("Location","/claim");s.send(303,"text/plain","");return true;}
  if((s.uri()=="/login" && s.method()==HTTP_GET) || (s.uri()=="/join" && s.method()==HTTP_GET) ||
     (s.uri()=="/api/login" && s.method()==HTTP_POST) ||
     (claimAvailable && s.uri()=="/claim" && s.method()==HTTP_GET) ||
     (claimAvailable && s.uri()=="/api/claim" && s.method()==HTTP_POST) ||
     (s.uri()=="/api/access/redeem" && s.method()==HTTP_POST)) return next();
  bool admin=s.uri()=="/update" || s.uri().startsWith("/api/web/") ||
    s.uri().startsWith("/api/ota") || s.uri().startsWith("/api/access") ||
    s.uri()=="/api/camera/config" || s.uri()=="/api/camera/remove" ||
    s.uri()=="/api/connexoon/config" ||
    s.uri().startsWith("/api/install/reset/") ||
    (s.uri().startsWith("/api/update/") && s.method()==HTTP_POST);
  if(!permitted(s,admin)) {
    if(s.method()==HTTP_GET && s.uri()=="/") {s.sendHeader("Location","/login");s.send(303,"text/plain","");}
    else s.send(401,"application/json","{\"error\":\"Aanmelden vereist\"}");
    return true;
  }
  return next();
}
void HMWebAccess::routes(WebServer& s) {
  s.on("/login",HTTP_GET,[&s](){s.send_P(200,"text/html; charset=utf-8",LOGIN_PAGE);});
  s.on("/join",HTTP_GET,[&s](){s.send_P(200,"text/html; charset=utf-8",LOGIN_PAGE);});
  s.on("/claim",HTTP_GET,[this,&s](){
    if(!claimAvailable){s.sendHeader("Location","/login");s.send(303,"text/plain","");return;}
    s.send_P(200,"text/html; charset=utf-8",CLAIM_PAGE);
  });
  s.on("/api/claim",HTTP_POST,[this,&s](){ claim(s); });
  s.on("/api/login",HTTP_POST,[this,&s](){
    uint32_t now=millis();
    if(blockedUntil && (int32_t)(blockedUntil-now)>0) {s.send(429,"text/plain","Wait");return;}
    String token=s.arg("token"), hash=hex64(token)?hashToken(token):"";
    bool ok=false; for(int i=0;i<8;i++)if(entries[i].active && equalHash(hash.c_str(),entries[i].hash))ok=true;
    if(!ok) {
      if(++failures>=5){failures=0;blockedUntil=now+30000UL;}
      s.send(401,"text/plain","Denied");return;
    }
    failures=0; blockedUntil=0;
    s.sendHeader("Set-Cookie","__Host-Hermesh="+token+"; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=2592000");
    s.send(200,"text/plain","OK");
  });
  s.on("/api/logout",HTTP_POST,[&s](){
    s.sendHeader("Set-Cookie","__Host-Hermesh=; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=0");
    s.send(200,"application/json","{\"ok\":true}");
  });
  s.on("/api/access",HTTP_GET,[this,&s](){
    String json="{\"devices\":["; bool first=true;
    for(int i=0;i<8;i++)if(entries[i].active) {
      if(!first)json+=",";first=false;
      json+="{\"id\":"+String(i)+",\"name\":\""+entries[i].name+"\"}";
    }
    s.send(200,"application/json",json+"]}");
  });
  s.on("/api/access/create",HTTP_POST,[this,&s](){
    String name=s.arg("name");name.trim();
    if(!name.length()||name.length()>24){s.send(400,"text/plain","Invalid name");return;}
    for(size_t i=0;i<name.length();i++)if(!isalnum((unsigned char)name[i]) && name[i]!=' ' && name[i]!='-' && name[i]!='_') {s.send(400,"text/plain","Invalid name");return;}
    int slot=-1;for(int i=1;i<8;i++)if(!entries[i].active){slot=i;break;}
    if(slot<0){s.send(409,"text/plain","Vol");return;}
    uint8_t bytes[32];esp_fill_random(bytes,sizeof(bytes)); const char* hex="0123456789abcdef";char token[65];
    for(int i=0;i<32;i++){token[2*i]=hex[bytes[i]>>4];token[2*i+1]=hex[bytes[i]&15];}token[64]=0;memset(bytes,0,sizeof(bytes));
    String hash=hashToken(token);if(!hex64(hash)){s.send(500,"text/plain","Hash failed");return;}
    name.toCharArray(entries[slot].name,sizeof(entries[slot].name));hash.toCharArray(entries[slot].hash,sizeof(entries[slot].hash));entries[slot].active=true;
    if(!save()){entries[slot]=Entry();s.send(500,"text/plain","Save failed");return;}
    s.send(200,"application/json",String("{\"token\":\"")+token+"\"}");memset(token,0,sizeof(token));
  });
  s.on("/api/access/invite",HTTP_POST,[this,&s](){ createInvite(s); });
  s.on("/api/access/invite/status",HTTP_POST,[this,&s](){
    String code=s.arg("code");
    if(code.length()!=24){s.send(400,"application/json","{\"error\":\"Invalid code\"}");return;}
    for(size_t i=0;i<code.length();i++) if(!isxdigit((unsigned char)code[i])) {
      s.send(400,"application/json","{\"error\":\"Invalid code\"}");return;
    }
    String hash=hashToken(code); bool pending=false; const uint32_t now=millis();
    if(hex64(hash)) for(int i=0;i<7;i++) {
      if(invites[i].active && (int32_t)(now-invites[i].expiresAt)>=0) invites[i]=Invite();
      if(invites[i].active && equalHash(hash.c_str(),invites[i].hash)) pending=true;
    }
    s.send(200,"application/json",pending?"{\"pending\":true}":"{\"pending\":false}");
  });
  s.on("/api/access/redeem",HTTP_POST,[this,&s](){ redeemInvite(s); });
  s.on("/api/access/revoke",HTTP_POST,[this,&s](){
    String text=s.arg("id");if(text.length()!=1 || text[0]<'1' || text[0]>'7'){s.send(400,"text/plain","Invalid id");return;}
    int id=text[0]-'0';Entry old=entries[id];entries[id]=Entry();
    if(!save()){entries[id]=old;s.send(500,"text/plain","Save failed");return;}
    s.send(200,"application/json","{\"ok\":true}");
  });
}
void HMWebAccess::claim(WebServer& s) {
  if(!claimAvailable) {s.send(409,"application/json","{\"error\":\"Claim niet beschikbaar\"}");return;}
  uint32_t now=millis();
  if(blockedUntil && (int32_t)(blockedUntil-now)>0) {s.send(429,"text/plain","Wait");return;}
  uint8_t bytes[32]; esp_fill_random(bytes,sizeof(bytes)); const char* hex="0123456789abcdef"; char token[65];
  for(int i=0;i<32;i++){token[2*i]=hex[bytes[i]>>4];token[2*i+1]=hex[bytes[i]&15];}
  token[64]=0; memset(bytes,0,sizeof(bytes));
  String tokenHash=hashToken(token);
  if(!hex64(tokenHash)) {memset(token,0,sizeof(token));s.send(500,"text/plain","Hash failed");return;}
  Entry old=entries[0]; strlcpy(entries[0].name,"Beheerder",sizeof(entries[0].name));
  tokenHash.toCharArray(entries[0].hash,sizeof(entries[0].hash)); entries[0].active=true;
  bool oldClaim=claimAvailable,oldOwner=ownerClaimed;
  claimAvailable=false; ownerClaimed=true;
  if(!save()) {entries[0]=old;claimAvailable=oldClaim;ownerClaimed=oldOwner;memset(token,0,sizeof(token));s.send(500,"text/plain","Save failed");return;}
  failures=0; blockedUntil=0;
  s.send(200,"application/json",String("{\"token\":\"")+token+"\"}"); memset(token,0,sizeof(token));
}
void HMWebAccess::createInvite(WebServer& s) {
  String name=s.arg("name"); name.trim();
  if(!name.length()||name.length()>24){s.send(400,"text/plain","Invalid name");return;}
  for(size_t i=0;i<name.length();i++) if(!isalnum((unsigned char)name[i]) && name[i]!=' ' && name[i]!='-' && name[i]!='_') {s.send(400,"text/plain","Invalid name");return;}
  int slot=-1;
  for(int i=0;i<7;i++) {
    if(invites[i].active && (int32_t)(millis()-invites[i].expiresAt)>=0) invites[i]=Invite();
    if(!invites[i].active && slot<0) slot=i;
  }
  if(slot<0){s.send(409,"text/plain","Te veel open uitnodigingen");return;}
  uint8_t bytes[12]; esp_fill_random(bytes,sizeof(bytes)); const char* hex="0123456789abcdef"; char code[25];
  for(int i=0;i<12;i++){code[2*i]=hex[bytes[i]>>4];code[2*i+1]=hex[bytes[i]&15];}
  code[24]=0; memset(bytes,0,sizeof(bytes));
  String hash=hashToken(code); if(!hex64(hash)){memset(code,0,sizeof(code));s.send(500,"text/plain","Hash failed");return;}
  Invite& invite=invites[slot]; name.toCharArray(invite.name,sizeof(invite.name));
  hash.toCharArray(invite.hash,sizeof(invite.hash)); invite.expiresAt=millis()+900000UL; invite.active=true;
  s.send(200,"application/json",String("{\"code\":\"")+code+"\",\"expiresIn\":900}"); memset(code,0,sizeof(code));
}
void HMWebAccess::redeemInvite(WebServer& s) {
  uint32_t now=millis();
  if(blockedUntil && (int32_t)(blockedUntil-now)>0) {s.send(429,"text/plain","Wait");return;}
  String code=s.arg("code"), hash=code.length()==24 ? hashToken(code) : "";
  int inviteSlot=-1;
  if(hex64(hash)) for(int i=0;i<7;i++) {
    if(invites[i].active && (int32_t)(now-invites[i].expiresAt)>=0) invites[i]=Invite();
    else if(invites[i].active && equalHash(hash.c_str(),invites[i].hash)) inviteSlot=i;
  }
  if(inviteSlot<0) {
    if(++failures>=5){failures=0;blockedUntil=now+30000UL;}
    s.send(401,"text/plain","Denied");return;
  }
  int device=-1; for(int i=1;i<8;i++)if(!entries[i].active){device=i;break;}
  if(device<0){s.send(409,"text/plain","Vol");return;}
  uint8_t bytes[32]; esp_fill_random(bytes,sizeof(bytes)); const char* hex="0123456789abcdef"; char token[65];
  for(int i=0;i<32;i++){token[2*i]=hex[bytes[i]>>4];token[2*i+1]=hex[bytes[i]&15];}
  token[64]=0;memset(bytes,0,sizeof(bytes));
  String tokenHash=hashToken(token); if(!hex64(tokenHash)){memset(token,0,sizeof(token));s.send(500,"text/plain","Hash failed");return;}
  Invite oldInvite=invites[inviteSlot]; Entry oldEntry=entries[device];
  strlcpy(entries[device].name,oldInvite.name,sizeof(entries[device].name)); tokenHash.toCharArray(entries[device].hash,sizeof(entries[device].hash)); entries[device].active=true;
  invites[inviteSlot]=Invite();
  if(!save()) {entries[device]=oldEntry;invites[inviteSlot]=oldInvite;memset(token,0,sizeof(token));s.send(500,"text/plain","Save failed");return;}
  failures=0; blockedUntil=0;
  s.send(200,"application/json",String("{\"token\":\"")+token+"\",\"id\":"+String(device)+"}");memset(token,0,sizeof(token));
}
