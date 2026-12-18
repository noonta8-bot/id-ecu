#pragma once
#include <Arduino.h>
#include <map>
#include <string>
struct Preferences { std::map<std::string,uint32_t> m; std::map<std::string,std::string> sm;
  bool begin(const char*, bool){return true;}
  bool getBool(const char*k, bool d){auto i=m.find(k);return i==m.end()?d:i->second!=0;}
  uint32_t getUInt(const char*k, uint32_t d){auto i=m.find(k);return i==m.end()?d:i->second;}
  void putString(const char*k,const char*v){sm[k]=v;} size_t getString(const char*k,char*o,size_t n){auto i=sm.find(k);if(i==sm.end()){return 0;}strncpy(o,i->second.c_str(),n-1);o[n-1]=0;return strlen(o);} void putBool(const char*k,bool v){m[k]=v;} void putUInt(const char*k,uint32_t v){m[k]=v;} };
