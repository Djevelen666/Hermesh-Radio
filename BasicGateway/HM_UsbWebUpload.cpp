#include "HM_UsbWebUpload.h"
#include <ctype.h>

static int digit(char c) {
  if(c>='0'&&c<='9')return c-'0';
  if(c>='a'&&c<='f')return c-'a'+10;
  if(c>='A'&&c<='F')return c-'A'+10;
  return -1;
}
void HMUsbWebUpload::start(fs::FS& fs,const String& command) {
  char name[16]={0},hex[65]={0},extra=0;unsigned long length=0;
  if(sscanf(command.c_str(),"webfile %15s %lu %64s %c",name,&length,hex,&extra)!=3 ||
     (strcmp(name,"index.html") && strcmp(name,"style.css") && strcmp(name,"app.js") && strcmp(name,"qrcode.js")) ||
     !length || length>262144 || strlen(hex)!=64) {Serial.println(F("WEB FAILED"));return;}
  for(int i=0;i<32;i++) {int a=digit(hex[2*i]),b=digit(hex[2*i+1]);if(a<0||b<0){Serial.println(F("WEB FAILED"));return;}expected[i]=(a<<4)|b;}
  storage=&fs;destination=String("/")+name;
  mbedtls_md_init(&hash);
  const mbedtls_md_info_t* info=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if(!info || mbedtls_md_setup(&hash,info,0) || mbedtls_md_starts(&hash)) {mbedtls_md_free(&hash);Serial.println(F("WEB FAILED"));return;}
  file=fs.open("/hm_web_upload.tmp","w");
  if(!file){mbedtls_md_free(&hash);Serial.println(F("WEB FAILED"));return;}
  remaining=length;used=0;blockCount=0;lastByte=millis();receiving=true;Serial.println(F("WEB READY"));
}
void HMUsbWebUpload::accept(uint8_t byte) {
  if(!receiving)return;
  lastByte=millis();buffer[used++]=byte;--remaining;
  if(used==sizeof(buffer) || !remaining) {
    if(file.write(buffer,used)!=used || mbedtls_md_update(&hash,buffer,used)) {finish(false);return;}
    used=0;
  }
  if(!remaining)finish(true);
  else if(++blockCount==64){blockCount=0;Serial.println(F("WEB CHUNK"));}
}
void HMUsbWebUpload::finish(bool success) {
  uint8_t digest[32]={0};
  if(success && mbedtls_md_finish(&hash,digest))success=false;
  uint8_t diff=0;for(int i=0;i<32;i++)diff|=digest[i]^expected[i];
  success=success && !diff;mbedtls_md_free(&hash);file.flush();file.close();
  const char* tmp="/hm_web_upload.tmp";
  if(success) {
    String backup=destination+".bak";
    if(storage->exists(backup))storage->remove(backup);
    bool had=storage->exists(destination);
    if(had && !storage->rename(destination,backup))success=false;
    if(success && !storage->rename(tmp,destination)) {success=false;if(had)storage->rename(backup,destination);}
    if(success && had)storage->remove(backup);
  }
  if(!success)storage->remove(tmp);
  receiving=false;remaining=used=0;Serial.println(success?F("WEB OK"):F("WEB FAILED"));
}
void HMUsbWebUpload::poll() {
  if(receiving && (uint32_t)(millis()-lastByte)>15000UL)finish(false);
}
