#include <stdint.h>
#include "../components/communication_net_protocol/outbound_state_policy_grants.h"
#ifndef WEATHER_TEST_DLL
#include <stdio.h>
#endif
using esphome::communication_net_protocol::outbound::StatePolicyGrants;
unsigned checks=0;
#define CHECK(x) do{++checks;if(!(x))return __LINE__;}while(false)
int run_checks(const uint8_t *,size_t) {
  StatePolicyGrants grants;
  CHECK(!grants.allows("hub","state/sample/v2","radio"));
  CHECK(grants.add("hub","state/sample/v2","radio"));
  CHECK(grants.allows("hub","state/sample/v2","radio"));
  CHECK(!grants.allows("other","state/sample/v2","radio"));
  CHECK(!grants.allows("hub","state/sample/v2","auto"));
  CHECK(!grants.allows("hub","state/sample/v2/other","radio"));
  CHECK(!grants.add("hub","state/sample/v2","other"));
  const char *bad[]{"", "relay/1", "state/", "state/*", "state/a b", "state/a\n", "state/a#"};
  for(const char *resource:bad)CHECK(!grants.add("hub",resource,"radio"));
  CHECK(!grants.add(nullptr,"state/x","radio"));
  CHECK(!grants.add("hub",nullptr,"radio"));
  CHECK(!grants.add("hub","state/x",nullptr));
  CHECK(!grants.allows(nullptr,"state/sample/v2","radio"));
  CHECK(!grants.allows("hub",nullptr,"radio"));
  CHECK(!grants.allows("hub","state/sample/v2",nullptr));
  char resource[65]{};for(size_t n=0;n<64;++n)resource[n]='a';
  const char prefix[]{'s','t','a','t','e','/'};for(size_t n=0;n<6;++n)resource[n]=prefix[n];
  CHECK(!grants.add("hub",resource,"radio"));
  resource[63]=0;CHECK(grants.add("hub",resource,"radio"));
  CHECK(grants.add("second","state/sample/v2","radio"));
  CHECK(grants.add("hub","state/another","radio"));
  CHECK(!grants.add("hub","state/fifth","radio"));
  for(unsigned n=0;n<3000;++n) {
    CHECK(grants.allows("hub","state/sample/v2","radio"));
    CHECK(!grants.allows("hub","state/sample/v20","radio"));
    CHECK(!grants.allows("second","state/another","radio"));
  }
  return 0;
}
#ifdef WEATHER_TEST_DLL
extern "C" {
__declspec(dllexport) int weather_run(const uint8_t *v,size_t n){return run_checks(v,n);}
__declspec(dllexport) unsigned weather_checks(){return checks;}
__declspec(dllexport) unsigned weather_packet_size(){return sizeof(StatePolicyGrants);}
__declspec(dllexport) unsigned weather_cache_size(){return 4;}
void *memcpy(void *to,const void *from,size_t n){auto *o=(volatile uint8_t*)to;auto *i=(const volatile uint8_t*)from;for(size_t j=0;j<n;++j)o[j]=i[j];return to;}
void *memset(void *to,int v,size_t n){auto *o=(volatile uint8_t*)to;for(size_t j=0;j<n;++j)o[j]=uint8_t(v);return to;}
}
#else
int main(){int line=run_checks(nullptr,0);printf("line=%d checks=%u\n",line,checks);return line?1:0;}
#endif
