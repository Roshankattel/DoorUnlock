"""Exercise the firmware's actual portal gate with simulated HTTP connections."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
src=Path("src/main.cpp").read_text()
gate=src[src.index("bool hotspotPeer("):src.index("void serve()")]
mock=r'''
#include <array>
#include <string>
#include <cassert>
using String=std::string;
using IPAddress=std::array<int,4>;
const IPAddress apIP={192,168,4,1};
const int HTTP_GET=1,HTTP_POST=2;
bool apReady=true;
bool online(){return true;}
struct Wifi {IPAddress localIP(){return {10,0,0,4};}} WiFi;
struct Http {
 IPAddress local=apIP,remote={192,168,4,5};
 String host="192.168.4.1",path="/",location;
 int verb=HTTP_GET,code=0;
 Http& client(){return *this;}
 IPAddress localIP(){return local;}
 IPAddress remoteIP(){return remote;}
 String hostHeader(){return host;}
 String uri(){return path;}
 int method(){return verb;}
 void send(int n,String a="",String b=""){code=n;}
 void sendHeader(String k,String v){if(k=="Location")location=v;}
} http;
'''
cases=r'''
int main(){
 assert(portalRequest());
 for(auto path:{"/generate_204","/hotspot-detect.html","/connecttest.txt","/"}){
   http.path=path;http.host="connectivity.example";
   assert(!portalRequest()&&http.code==302&&http.location=="http://192.168.4.1/");
 }
 http.verb=HTTP_POST;http.path="/rpc/Wifi.Unlock";
 assert(!portalRequest()&&http.code==403);
 http.host="192.168.4.1";assert(portalRequest());
 http.local=WiFi.localIP();assert(!portalRequest()&&http.code==403);
 http.local=apIP;http.remote={10,0,0,5};assert(!portalRequest()&&http.code==403);
}
'''
with TemporaryDirectory() as d:
    f=Path(d)/'redirect.cpp'
    f.write_text(mock+gate+cases)
    subprocess.run(['g++','-std=c++17',str(f),'-o',d+'/redirect'],check=True)
    subprocess.run([d+'/redirect'],check=True)
print("Portal redirects and interface checks passed")
