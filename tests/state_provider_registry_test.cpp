#ifndef WEATHER_TEST_DLL
#include <stdio.h>
#endif
#include "../components/communication_net_protocol/state_provider_registry.h"
using namespace esphome::communication_net_protocol;
static unsigned checks=0;
#define CHECK(value) do{++checks;if(!(value))return __LINE__;}while(false)
class Provider final:public StateSnapshotProvider {
 public:
  unsigned calls{0},mode{0};
#ifdef USE_COMMUNICATION_NET_PROVIDER_CONTROLS
  unsigned controls{0};StateControlContext context{};
  bool control_state(const StateControlContext &value,const char *command,ProvidedState &out)override {
    ++controls;context=value;
    if(command[0]!='s')return false;
    out.size=1;out.data[0]=99;return out.set_schema("control/v1");
  }
#endif
  bool read_state(uint32_t,ProvidedState &out)override{
    ++calls;if(mode==1)return false;
    out.size=mode==2?257:1;out.data[0]=42;
    if(mode==3)return true;
    return out.set_schema("demo/v1");
  }
};
int run_checks(const uint8_t*,size_t){
  checks=0;Provider a,b;StateProviderRegistry<2,2> q({100,500});ProvidedState out;
  CHECK(a.state_version()==0);
  CHECK(!q.add(nullptr,&a) && !q.add("state/a",nullptr));
  CHECK(!q.add("state/snapshot",&a) && !q.add("state/observation/v1",&a));
  CHECK(!q.add("light/toggle",&a) && !q.add("state/",&a));
  CHECK(!q.add("state/bad key",&a) && !q.add("state/#",&a));
  char long_name[64];for(auto &c:long_name)c='x';CHECK(!q.add(long_name,&a));
  char name[]="state/a";CHECK(q.add(name,&a));name[6]='x';
  CHECK(q.handles("state/a") && !q.handles("state/x"));
  CHECK(!q.add("state/a",&b) && q.add("state/b",&b) && !q.add("state/c",&a));
  CHECK(!q.configure({1,1}));
  out.set_schema("kept/v1");out.data[0]=7;out.size=1;
  CHECK(q.query("state/missing","get",true,0,true,true,0,out)==StateQueryResult::NOT_FOUND);
  CHECK(q.query("state/a","get",true,0,false,true,0,out)==StateQueryResult::UNAUTHORIZED);
  CHECK(q.query("state/a","get",true,2,true,true,0,out)==StateQueryResult::UNAUTHORIZED);
  CHECK(q.query("state/a","set",true,0,true,true,0,out)==StateQueryResult::INVALID_REQUEST);
  CHECK(q.query("state/a","get",false,0,true,true,0,out)==StateQueryResult::INVALID_REQUEST);
  CHECK(q.query("state/a","get",true,0,true,false,0,out)==StateQueryResult::BUSY);
  CHECK(!a.calls && out.data[0]==7 && out.schema[0]=='k');
  CHECK(q.query("state/a","get",true,0,true,true,0,out)==StateQueryResult::READY);
  CHECK(a.calls==1 && out.size==1 && out.data[0]==42 && out.schema[0]=='d');
  CHECK(q.query("state/b","get",true,1,true,true,99,out)==StateQueryResult::BUSY && !b.calls);
  CHECK(q.query("state/b","get",true,1,true,true,100,out)==StateQueryResult::READY && b.calls==1);
  CHECK(q.query("state/a","get",true,0,true,true,200,out)==StateQueryResult::BUSY);
  CHECK(q.query("state/a","get",true,0,true,true,500,out)==StateQueryResult::READY);
  a.mode=1;out.data[0]=9;
  CHECK(q.query("state/a","get",true,0,true,true,1000,out)==StateQueryResult::UNAVAILABLE && out.data[0]==9);
  CHECK(q.query("state/a","get",true,0,true,true,1100,out)==StateQueryResult::BUSY);
  a.mode=2;CHECK(q.query("state/a","get",true,0,true,true,1500,out)==StateQueryResult::INVALID_STATE && out.data[0]==9);
  a.mode=3;CHECK(q.query("state/a","get",true,0,true,true,2000,out)==StateQueryResult::INVALID_STATE && out.data[0]==9);
  StateProviderRegistry<1,2> wrap({100,500});a.mode=0;CHECK(wrap.add("state/a",&a));
  CHECK(wrap.query("state/a","get",true,0,true,true,UINT32_MAX-50,out)==StateQueryResult::READY);
  CHECK(wrap.query("state/a","get",true,1,true,true,48,out)==StateQueryResult::BUSY);
  CHECK(wrap.query("state/a","get",true,1,true,true,49,out)==StateQueryResult::READY);
  CHECK(wrap.query("state/a","get",true,0,true,true,449,out)==StateQueryResult::READY);
  StateProviderRegistry<1,1> invalid({0,0});CHECK(!invalid.add("state/a",&a));
  ProvidedState state;CHECK(!state.valid() && !state.set_schema(""));
  char schema[32];for(auto &c:schema)c='x';CHECK(!state.set_schema(schema));
  CHECK(!state.set_schema("bad schema") && state.set_schema("valid/v1"));
  state.size=257;CHECK(!state.valid());state.size=1;CHECK(state.valid());
  for(auto &c:state.schema)c='x';CHECK(!state.valid());
  // Repeated unauthorized/foreground-blocked input never calls a provider.
  const auto before=a.calls;
  for(unsigned i=0;i<3000;++i){
    CHECK(q.query("state/a","get",true,0,false,true,i,out)==StateQueryResult::UNAUTHORIZED);
    CHECK(q.query("state/a","get",true,0,true,false,i,out)==StateQueryResult::BUSY);
  }
  CHECK(a.calls==before);
#ifdef USE_COMMUNICATION_NET_PROVIDER_CONTROLS
  StateProviderRegistry<2,2> control({100,500});Provider c,d;
  CHECK(control.add("state/controlled",&c,true) && control.add("state/read_only",&d));
  CHECK(control.query("state/read_only","subscribe",true,0,true,true,0,out,7,1)==StateQueryResult::INVALID_REQUEST);
  CHECK(control.query("state/controlled","subscribe",true,0,true,true,0,out,0,1)==StateQueryResult::INVALID_REQUEST);
  CHECK(control.query("state/controlled","subscribe",true,0,true,true,0,out,7,0)==StateQueryResult::INVALID_REQUEST);
  CHECK(control.query("state/controlled","subscribe",false,0,true,true,0,out,7,1)==StateQueryResult::INVALID_REQUEST);
  CHECK(control.query("state/controlled","subscribe",true,0,true,false,0,out,7,1)==StateQueryResult::BUSY);
  char invalid_command[48];for(auto &ch:invalid_command)ch='s';
  CHECK(control.query("state/controlled",invalid_command,true,0,true,true,0,out,7,1)==StateQueryResult::INVALID_REQUEST);
  for(unsigned i=0;i<3000;++i)CHECK(control.query("state/controlled","subscribe",true,0,false,true,i,out,7,1)==StateQueryResult::UNAUTHORIZED);
  CHECK(c.controls==0 && d.controls==0);
  CHECK(control.query("state/controlled","subscribe",true,0,true,true,0,out,7,13)==StateQueryResult::READY);
  CHECK(c.controls==1 && c.context.peer==0 && c.context.session==7 && c.context.sequence==13 && c.context.now==0 && out.data[0]==99);
  CHECK(control.query("state/controlled","subscribe",true,0,true,true,499,out,7,14)==StateQueryResult::BUSY && c.controls==1);
  CHECK(control.query("state/controlled","subscribe",true,0,true,true,500,out,7,14)==StateQueryResult::READY && c.controls==2);
  CHECK(control.query("state/controlled","other",true,0,true,true,1000,out,7,15)==StateQueryResult::INVALID_REQUEST);
  CHECK(control.query("state/controlled","get",true,0,true,true,1500,out)==StateQueryResult::READY && c.calls==1);
#endif
  return 0;
}
#ifdef WEATHER_TEST_DLL
extern "C"{
__declspec(dllexport) int weather_run(const uint8_t *data,size_t size){return run_checks(data,size);}
__declspec(dllexport) unsigned weather_checks(){return checks;}
__declspec(dllexport) unsigned weather_packet_size(){return sizeof(StateProviderRegistry<4,8>);}
__declspec(dllexport) unsigned weather_cache_size(){return sizeof(ProvidedState);}
void *memcpy(void *target,const void *source,size_t size){auto *o=static_cast<volatile uint8_t*>(target);auto *i=static_cast<const volatile uint8_t*>(source);for(size_t n=0;n<size;++n)o[n]=i[n];return target;}
void *memset(void *target,int v,size_t size){auto *o=static_cast<volatile uint8_t*>(target);for(size_t n=0;n<size;++n)o[n]=uint8_t(v);return target;}
}
#else
int main(){const int line=run_checks(nullptr,0);printf("%s line=%d checks=%u\n",line?"FAIL":"PASS",line,checks);return line?1:0;}
#endif
