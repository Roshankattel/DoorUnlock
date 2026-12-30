"""Exercise the actual JSON envelope and OTA code with a memory-backed flash double."""
from pathlib import Path
import subprocess,tempfile
src=Path('src/main.cpp').read_text()
def section(a,b):
    return src[src.index(a):src.index(b,src.index(a))]
code=r'''
#include <cassert>
#include <string>
#include <vector>
using String=std::string;
#include "Settings.h"
bool reboot=false,active=false,cloudUpdate=false;
Settings pending;
size_t received=0,total=0,otaAt=0;
unsigned millis(){return 0;}
void restartSoon(){reboot=true;}
const int U_FLASH=0;
struct Chip{size_t getFreeSketchSpace(){return 4096;}} ESP;
struct Flash{
 std::vector<uint8_t> bytes;
 size_t expected=0;
 bool committed=false;
 bool begin(size_t n,int){bytes.clear();expected=n;return true;}
 size_t write(uint8_t* p,size_t n){bytes.insert(bytes.end(),p,p+n);return n;}
 bool end(bool){return committed=expected==bytes.size();}
} Update;
''' +section('int unpack(', 'String pathFor(')+r'''
int dispatch(const String &m,JsonObject p,JsonVariant r,bool remote){
 if(m=="Wifi.Unlock"){
   if(active||total)return 409;
   r.to<JsonObject>()["success"]=true;active=true;return 0;
 }
 return ota(m,p,r,remote);
}
''' + section('String process(', 'bool hotspotPeer(')+r'''
int main(){
 int status=0;
 auto rpc=[&](String m,String params,int expected){
   String request=R"({"id":72,"method":")"+m+R"(","params":)"+params+"}";
   String answer=process("",&request[0],request.size(),true,status);
   DynamicJsonDocument check(1024);assert(!deserializeJson(check,answer));
   assert(check["id"]==72&&status==expected&&check.containsKey(expected==200?"result":"error"));
   return answer;
 };
 assert(rpc("Wifi.Unlock","{}",200).find("success")!=String::npos);
 rpc("OTA.Begin",R"({"size":1024})",409);active=false;
 rpc("OTA.Begin",R"({"size":1024})",200);
 rpc("Wifi.Unlock","{}",409);
 rpc("OTA.Write",R"({"data":"6Q=="})",200);
 rpc("OTA.End","{}",409);
 rpc("OTA.Abort","{}",200);
 assert(!Update.committed);
 rpc("OTA.Begin",R"({"size":1024})",200);
 rpc("OTA.Write",R"({"data":"6Q=="})",200);
 rpc("OTA.Write",R"({"offset":0,"data":"AAAA"})",409);
 rpc("OTA.Write",R"({"offset":1,"data":")"+String(1364,'A')+R"("})",200);
 assert(Update.bytes.size()==1023);
 rpc("OTA.End","{}",200);
 assert(Update.committed&&reboot&&Update.bytes[0]==0xe9&&Update.bytes.size()==1024);
}
'''
with tempfile.TemporaryDirectory() as d:
    f=Path(d)/'ota.cpp'
    f.write_text(code)
    subprocess.run(['g++','-std=c++17','-Iinclude','-Ilib/ArduinoJson-6.21.5/src',str(f),'-o',d+'/ota'],check=True)
    subprocess.run([d+'/ota'],check=True)
print('Protocol and simulated update passed')
