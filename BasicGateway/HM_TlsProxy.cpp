#include "HM_TlsProxy.h"
#include "HM_TlsIdentity.h"
#include <Arduino.h>
#include <esp_tls.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <errno.h>

// TLS beëindigt hier. De bestaande WebServer verwerkt de HTTP-aanvragen
// via loopback, waar ook de toegang voor iedere route wordt gecontroleerd.
static SemaphoreHandle_t tlsSlots=nullptr;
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
    if(first>0)local=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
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
bool startHermeshTls() {
  tlsSlots=xSemaphoreCreateCounting(1,1);
  return tlsSlots && xTaskCreate(tlsListener,"hmHttps",4096,nullptr,2,nullptr)==pdPASS;
}
