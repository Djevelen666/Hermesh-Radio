#include "HM_TlsProxy.h"
#include "HM_TlsIdentity.h"
#include "HM_Web.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_tls.h>
#include <mbedtls/base64.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <errno.h>
#include <ctype.h>
#include <string.h>

// TLS beëindigt hier. De bestaande WebServer verwerkt de HTTP-aanvragen
// via loopback, waar ook de toegang voor iedere route wordt gecontroleerd.
static SemaphoreHandle_t tlsSlots=nullptr;
static SemaphoreHandle_t cameraStreamSlot=nullptr;
static HMWeb* activeWeb=nullptr;

static bool tlsWriteAll(esp_tls_t* tls,const uint8_t* bytes,size_t length) {
  while(length) {
    int written=esp_tls_conn_write(tls,bytes,length);
    if(written<=0) return false;
    bytes+=written;length-=written;
  }
  return true;
}
static void tlsError(esp_tls_t* tls,int code,const char* message) {
  String response=String("HTTP/1.1 ")+code+" "+message+
    "\r\nContent-Type: text/plain\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
  tlsWriteAll(tls,(const uint8_t*)response.c_str(),response.length());
}
// Copy an MJPEG stream without decoding or buffering whole frames. This runs
// outside WebServer's loop, which must keep servicing the radio and normal API.
static void relayMjpeg(esp_tls_t* tls,const HMCamera::StreamTarget& target) {
  const int slash=target.url.indexOf('/',7);
  const String authority=target.url.substring(7,slash);
  const int colon=authority.indexOf(':');
  const String host=colon<0?authority:authority.substring(0,colon);
  const uint16_t port=colon<0?80:(uint16_t)authority.substring(colon+1).toInt();
  IPAddress ip;
  if(!ip.fromString(host) || !port) {tlsError(tls,400,"Bad Request");return;}
  WiFiClient camera;
  camera.setTimeout(3000);
  if(!camera.connect(ip,port,3000)) {tlsError(tls,502,"Bad Gateway");return;}
  String request="GET "+target.url.substring(slash)+" HTTP/1.1\r\nHost: "+authority+
    "\r\nAccept: multipart/x-mixed-replace\r\nConnection: close\r\n";
  if(!target.user.isEmpty()) {
    String credentials=target.user+":"+target.password;
    unsigned char encoded[256];size_t encodedLength=0;
    if(mbedtls_base64_encode(encoded,sizeof(encoded),&encodedLength,
       (const unsigned char*)credentials.c_str(),credentials.length())!=0) {
      tlsError(tls,502,"Bad Gateway");return;
    }
    encoded[encodedLength]=0;
    request+="Authorization: Basic "+String((const char*)encoded)+"\r\n";
  }
  request+="\r\n";
  if(camera.print(request)!=request.length()) {tlsError(tls,502,"Bad Gateway");return;}
  String line=camera.readStringUntil('\n');line.trim();
  if(!line.startsWith("HTTP/1.") || line.indexOf(" 200 ")<0) {
    tlsError(tls,502,"Bad Gateway");return;
  }
  String contentType;bool chunked=false,headerEnded=false;size_t headerBytes=line.length();
  for(int i=0;i<32 && headerBytes<4096;++i) {
    line=camera.readStringUntil('\n');headerBytes+=line.length();line.trim();
    if(line.isEmpty()) {headerEnded=true;break;}
    String lower=line;lower.toLowerCase();
    if(lower.startsWith("content-type:")) contentType=line.substring(13);
    if(lower.startsWith("transfer-encoding:") && lower.indexOf("chunked")>=0) chunked=true;
  }
  contentType.trim();
  String lower=contentType;lower.toLowerCase();
  if(!headerEnded || headerBytes>=4096 || !lower.startsWith("multipart/x-mixed-replace") ||
     lower.indexOf("boundary=")<0 || contentType.length()>120) {
    tlsError(tls,415,"Unsupported Media Type");return;
  }
  for(size_t i=0;i<contentType.length();++i) {
    char c=contentType[i];
    if(!(isalnum((unsigned char)c) || c=='/' || c=='-' || c=='_' || c=='.' ||
         c=='=' || c==';' || c==' ' || c=='\"')) {
      tlsError(tls,415,"Unsupported Media Type");return;
    }
  }
  String response="HTTP/1.1 200 OK\r\nContent-Type: "+contentType+
    "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n";
  if(chunked) response+="Transfer-Encoding: chunked\r\n";
  response+="\r\n";
  if(!tlsWriteAll(tls,(const uint8_t*)response.c_str(),response.length())) return;
  uint8_t buffer[1024];uint32_t started=millis(),last=started,lastCheck=0;
  while((uint32_t)(millis()-started)<60000UL) {
    if((uint32_t)(millis()-lastCheck)>=250UL) {
      lastCheck=millis();
      if(!activeWeb->cameraStreamAllowed(target.revision)) break;
    }
    int available=camera.available();
    if(available>0) {
      int count=camera.read(buffer,min(available,(int)sizeof(buffer)));
      if(count<=0 || !tlsWriteAll(tls,buffer,count)) break;
      last=millis();
    } else if(!camera.connected() || (uint32_t)(millis()-last)>7000UL) break;
    else delay(5);
  }
  camera.stop();
}
static bool handleCameraStream(esp_tls_t* tls,const uint8_t* first,int length) {
  constexpr char prefix[]="GET /api/camera/live?key=";
  if(length<(int)sizeof(prefix)-1 || memcmp(first,prefix,sizeof(prefix)-1)!=0) return false;
  const char* key=(const char*)first+sizeof(prefix)-1;
  const char* end=(const char*)memchr(key,' ',length-(key-(const char*)first));
  if(!end || end-key!=32) {tlsError(tls,403,"Forbidden");return true;}
  String token;
  for(const char* p=key;p<end;++p) {
    if(!isxdigit((unsigned char)*p)) {tlsError(tls,403,"Forbidden");return true;}
    token+=*p;
  }
  HMCamera::StreamTarget target;
  if(!activeWeb || !activeWeb->consumeCameraStreamKey(token,target)) {
    tlsError(tls,403,"Forbidden");return true;
  }
  if(xSemaphoreTake(cameraStreamSlot,0)!=pdTRUE) {tlsError(tls,429,"Too Many Requests");return true;}
  relayMjpeg(tls,target);
  xSemaphoreGive(cameraStreamSlot);
  return true;
}
static void tlsWorker(void* arg) {
  int fd=(int)(intptr_t)arg, local=-1;
  esp_tls_t* tls=esp_tls_init();
  esp_tls_cfg_server_t cfg={};
  cfg.servercert_buf=(const unsigned char*)hermeshTlsCertificate();
  cfg.servercert_bytes=hermeshTlsCertificateSize();
  cfg.serverkey_buf=(const unsigned char*)hermeshTlsPrivateKey();
  cfg.serverkey_bytes=hermeshTlsPrivateKeySize();
  cfg.tls_handshake_timeout_ms=7000;
  int handshake=tls?esp_tls_server_session_create(&cfg,fd,tls):-1;
  if(handshake!=0) {
    static uint32_t lastReport=0;
    uint32_t now=millis();
    if(!lastReport || (uint32_t)(now-lastReport)>5000) {
      lastReport=now;
      Serial.printf("HTTPS: handshake fout %d, vrije heap %u, grootste blok %u",
                    handshake,(unsigned)ESP.getFreeHeap(),(unsigned)ESP.getMaxAllocHeap());
      Serial.println();
    }
  }
  if(handshake==0) {
    // Open de backend pas wanneer de browser echt een aanvraag verstuurt.
    uint8_t buf[1024];int first=0;
    fd_set initial;FD_ZERO(&initial);FD_SET(fd,&initial);timeval firstWait={3,0};
    if(esp_tls_get_bytes_avail(tls)>0 || select(fd+1,&initial,nullptr,nullptr,&firstWait)>0)
      first=esp_tls_conn_read(tls,buf,sizeof(buf));
    const bool cameraStream=first>0 && handleCameraStream(tls,buf,first);
    if(first>0 && !cameraStream)local=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    sockaddr_in dest={}; dest.sin_family=AF_INET;
    dest.sin_port=htons(8080); dest.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(local>=0 && connect(local,(sockaddr*)&dest,sizeof(dest))==0) {
      uint32_t last=millis(); bool ok=true, responseStarted=false;int sent=0;
      while(sent<first) {int w=send(local,buf+sent,first-sent,0);if(w<=0){ok=false;break;}sent+=w;}
      // Sluit een afgehandelde browseraanvraag snel zodat een uitgaande Somfy-TLS-sessie
      // niet tegelijk met de nog openstaande inkomende TLS-buffers geheugen vraagt.
      while(ok && (uint32_t)(millis()-last)<(responseStarted?700UL:15000UL)) {
        fd_set readfds; FD_ZERO(&readfds); FD_SET(fd,&readfds); FD_SET(local,&readfds);
        timeval tv={0,100000};
        int ready=select(max(fd,local)+1,&readfds,nullptr,nullptr,&tv);
        if(ready<0) break;
        if(esp_tls_get_bytes_avail(tls)>0 || (ready>0 && FD_ISSET(fd,&readfds))) {
          int n=esp_tls_conn_read(tls,buf,sizeof(buf));
          if(n<=0) break;
          int sent=0;
          while(sent<n) { int w=send(local,buf+sent,n-sent,0); if(w<=0){ok=false;break;} sent+=w; }
          last=millis();
        }
        if(ready>0 && FD_ISSET(local,&readfds)) {
          int n=recv(local,buf,sizeof(buf),0);
          if(n<=0) break;
          int sent=0;
          while(sent<n) { int w=esp_tls_conn_write(tls,buf+sent,n-sent); if(w<=0){ok=false;break;} sent+=w; }
          responseStarted=true;
          last=millis();
        }
      }
    }
  }
  if(local>=0) close(local);
  // De serverfunctie ruimt de TLS-context op. De geaccepteerde socket
  // blijft eigendom van deze taak en moet ook bij een fout worden gesloten.
  if(tls) esp_tls_server_session_delete(tls);
  close(fd);
  xSemaphoreGive(tlsSlots);
  vTaskDelete(nullptr);
}
static void tlsListener(void*) {
  int listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
  if(listener<0) { vTaskDelete(nullptr); return; }
  int yes=1; setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
  sockaddr_in addr={}; addr.sin_family=AF_INET; addr.sin_port=htons(443); addr.sin_addr.s_addr=htonl(INADDR_ANY);
  if(bind(listener,(sockaddr*)&addr,sizeof(addr)) || listen(listener,8)) {
    close(listener); Serial.println(F("HTTPS: poort 443 niet beschikbaar")); vTaskDelete(nullptr); return;
  }
  Serial.println(F("HTTPS: actief op poort 443"));
  for(;;) {
    int fd=accept(listener,nullptr,nullptr);
    if(fd<0) { delay(50); continue; }
    // Wacht kort op een vrije TLS-verbinding wanneer een browser parallel laadt.
    if(xSemaphoreTake(tlsSlots,pdMS_TO_TICKS(15000))!=pdTRUE) { close(fd); continue; }
    if(xTaskCreate(tlsWorker,"hmTls",8192,(void*)(intptr_t)fd,2,nullptr)!=pdPASS) {
      close(fd); xSemaphoreGive(tlsSlots);
    }
  }
}
bool startHermeshTls(HMWeb& web) {
  activeWeb=&web;
  tlsSlots=xSemaphoreCreateCounting(2,2);
  cameraStreamSlot=xSemaphoreCreateMutex();
  return tlsSlots && cameraStreamSlot &&
         xTaskCreate(tlsListener,"hmHttps",4096,nullptr,2,nullptr)==pdPASS;
}
