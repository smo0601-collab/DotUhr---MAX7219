#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <Preferences.h>
#include <WebServer.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <fcntl.h>
uint32_t simMs=0; int simPin[32],simAdc=0,simTone=0,simTones=0,simRestarts=0; bool simReal=false; SerialT Serial; EspT ESP; SPIClass SPI; TwoWire Wire; WiFiT WiFi; MDNST MDNS; UpdateT Update; std::string simNvs,simBody; std::map<std::string,std::string> simNv2; int simHttp=200,simHttpCalls=0; void(*simNtp)(struct timeval*)=nullptr;
static double base=0; static uint64_t total=0; static uint32_t lastM=0; static uint64_t t0=0;
static uint64_t rms(){timeval t;gettimeofday(&t,0);return t.tv_sec*1000ull+t.tv_usec/1000;}
uint32_t millis(){ if(simReal){if(!t0)t0=rms();simMs=rms()-t0;} total+=(uint32_t)(simMs-lastM); lastM=simMs; return simMs;}
void delay(uint32_t d){ if(simReal)usleep(d*1000); else simMs+=d; millis();}
extern "C" time_t __wrap_time(time_t*p){millis();time_t v=(time_t)(base+total/1000.0);if(p)*p=v;return v;}
extern "C" int __wrap_settimeofday(const timeval*tv,const void*){millis();base=tv->tv_sec+tv->tv_usec/1e6-total/1000.0;return 0;}
bool getLocalTime(struct tm*t,uint32_t){time_t n=__wrap_time(0);localtime_r(&n,t);return t->tm_year>116;}
void WebServer::begin(){ if(!simReal)return; sock=socket(AF_INET,SOCK_STREAM,0);int o=1;setsockopt(sock,SOL_SOCKET,SO_REUSEADDR,&o,4);sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(8080);a.sin_addr.s_addr=htonl(0x7f000001);bind(sock,(sockaddr*)&a,sizeof a);listen(sock,16);fcntl(sock,F_SETFL,O_NONBLOCK);}
void WebServer::handleClient(){ if(sock<0)return; int c=accept(sock,0,0); if(c<0)return; timeval tv{0,300000};setsockopt(c,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
 std::string q;char b[65536];size_t he;while((he=q.find("\r\n\r\n"))==std::string::npos){int n=recv(c,b,sizeof b,0);if(n<=0){close(c);return;}q.append(b,n);}
 hdr.clear(); size_t p=q.find("\r\n")+2; while(p<he+2){size_t e=q.find("\r\n",p);std::string l=q.substr(p,e-p);size_t i=l.find(": ");if(i!=std::string::npos){std::string k=l.substr(0,i);if(k=="origin")k="Origin";if(k=="host")k="Host";hdr[k]=l.substr(i+2);}p=e+2;}
 size_t cl=hdr.count("Content-Length")?atoi(hdr["Content-Length"].c_str()):0;while(q.size()<he+4+cl){int n=recv(c,b,sizeof b,0);if(n<=0)break;q.append(b,n);}
 std::string m=q.substr(0,q.find(' ')),u=q.substr(m.size()+1);u=u.substr(0,u.find(' ')); cred=true;user="admin";pass=""; call(m=="POST"?HTTP_POST:HTTP_GET,u,q.substr(he+4));
 std::string r="HTTP/1.1 "+std::to_string(code)+" X\r\nContent-Type: "+ctype+"; charset=utf-8\r\nContent-Length: "+std::to_string(body.size())+"\r\nConnection: close\r\n\r\n"+body; for(size_t s=0;s<r.size();){int n=::send(c,r.data()+s,r.size()-s,0);if(n<=0)break;s+=n;} close(c);}
