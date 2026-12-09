#pragma once
#include <stddef.h>

namespace esphome::communication_net_protocol::outbound {
// Configuration-time, exact grants. Strings must outlive the service (generated
// configuration literals do). No heap, wildcard, peer or weather dependency.
class StatePolicyGrants {
 public:
  bool add(const char *destination, const char *resource, const char *policy) {
    if (!name_(destination,63) || !name_(policy,31) || !resource_(resource) || count_==4) return false;
    for(size_t i=0;i<count_;++i)
      if(equal_(entries_[i].destination,destination) && equal_(entries_[i].resource,resource)) return false;
    entries_[count_++]={destination,resource,policy};return true;
  }
  bool allows(const char *destination,const char *resource,const char *policy) const {
    if(!destination || !resource || !policy)return false;
    for(size_t i=0;i<count_;++i) {
      const auto &e=entries_[i];
      if(equal_(e.destination,destination) && equal_(e.resource,resource) && equal_(e.policy,policy))return true;
    }
    return false;
  }
 private:
  static bool equal_(const char *a,const char *b){for(;*a && *a==*b;++a,++b){}return *a==*b;}
  static bool letter_(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-';}
  static bool name_(const char *v,size_t max){if(!v||!*v)return false;size_t n=0;for(;*v;++v)if(++n>max||!letter_(*v))return false;return true;}
  static bool resource_(const char *v){
    if(!v)return false;
    const char *prefix="state/";
    for(size_t i=0;i<6;++i)if(!v[i]||v[i]!=prefix[i])return false;
    size_t n=6;if(!v[n])return false;
    for(;v[n];++n)if(n>=63 || !(letter_(v[n])||v[n]=='/'||v[n]=='.'))return false;
    return true;
  }
  struct Entry{const char *destination,*resource,*policy;};
  Entry entries_[4]{};size_t count_{0};
};
}  // namespace esphome::communication_net_protocol::outbound
