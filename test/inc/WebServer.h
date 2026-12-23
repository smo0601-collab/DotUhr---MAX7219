#pragma once
#include <Arduino.h>
enum HTTPMethod{HTTP_GET,HTTP_POST,HTTP_ANY}; enum{BASIC_AUTH};
enum HTTPUploadStatus{UPLOAD_FILE_START,UPLOAD_FILE_WRITE,UPLOAD_FILE_END,UPLOAD_FILE_ABORTED};
struct HTTPUpload{HTTPUploadStatus status; size_t currentSize; uint8_t buf[2048];};
struct WebServer{ typedef std::function<void()> THandlerFunction; struct R{HTTPMethod m;THandlerFunction h,u;}; std::map<std::string,std::vector<R>> r; THandlerFunction nf;
 std::map<std::string,std::string> args,hdr; int code; std::string body,ctype; std::string user,pass; bool cred=false; HTTPUpload up; int sock=-1;
 WebServer(int){} void on(const char*u,HTTPMethod m,THandlerFunction h,THandlerFunction f=nullptr){r[u].push_back({m,h,f});} void onNotFound(THandlerFunction h){nf=h;}
 void begin(); void handleClient(); void collectHeaders(const char**,size_t){}
 String arg(const char*k){return args.count(k)?String(args[k].c_str()):String();} bool hasArg(const char*k){return args.count(k);} String header(const char*k){return hdr.count(k)?String(hdr[k].c_str()):String();} String hostHeader(){return header("Host");}
 void send(int c,const char*t,const String&b){code=c;ctype=t;body=b.c_str();} void send_P(int c,const char*t,const char*b){code=c;ctype=t;body=b;} void sendHeader(const char*,const String&,bool=false){}
 bool authenticate(const char*u,const char*p){return cred&&user==u&&pass==p;} void requestAuthentication(int,const char*,const char*){code=401;body="";}
 HTTPUpload& upload(){return up;}
 int call(HTTPMethod m,std::string path,std::string b=""){ args.clear(); size_t q=path.find('?'); std::string a=q==std::string::npos?"":path.substr(q+1); path=path.substr(0,q);
  while(a.size()){size_t e=a.find('&');std::string kv=a.substr(0,e);a=e==std::string::npos?"":a.substr(e+1);size_t i=kv.find('=');std::string v=i==std::string::npos?"":kv.substr(i+1),o;for(size_t j=0;j<v.size();j++){if(v[j]=='%'){o+=(char)strtol(v.substr(j+1,2).c_str(),0,16);j+=2;}else o+=v[j]=='+'?' ':v[j];}args[kv.substr(0,i)]=o;}
  if(b.size())args["plain"]=b; code=0; if(r.count(path))for(auto&x:r[path])if(x.m==m||x.m==HTTP_ANY){x.h();return code;} if(nf)nf(); return code;} };
