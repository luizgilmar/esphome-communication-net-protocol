#pragma once
#include <stddef.h>
#include <stdint.h>

namespace esphome::communication_net_protocol {
struct ProvidedState {
  char schema[32]{};
  uint8_t data[256]{};
  size_t size{0};
  bool set_schema(const char *value) {
    if (!value) return false;
    size_t n=0;while(n<sizeof(schema) && value[n])++n;
    if(!n || n==sizeof(schema))return false;
    for(size_t i=0;i<n;++i) {
      const unsigned char c=static_cast<unsigned char>(value[i]);
      if(c<33 || c>126)return false;
    }
    for(size_t i=0;i<=n;++i)schema[i]=value[i];return true;
  }
  bool valid() const {
    if(!size || size>sizeof(data))return false;
    size_t n=0;while(n<sizeof(schema) && schema[n]) {
      const unsigned char c=static_cast<unsigned char>(schema[n]);if(c<33 || c>126)return false;++n;
    }
    return n && n<sizeof(schema);
  }
};
class StateSnapshotProvider {
 public:
  virtual bool read_state(uint32_t now_ms,ProvidedState &out)=0;
  // Zero means query-only/unversioned. Future publishers can watch this token
  // without parsing a domain-specific payload or polling the external source.
  virtual uint64_t state_version() const {return 0;}
 protected:
  ~StateSnapshotProvider()=default; // Non-owning interface, never deleted through this pointer.
};
enum class StateQueryResult : uint8_t { READY, NOT_FOUND, UNAUTHORIZED, INVALID_REQUEST, BUSY, UNAVAILABLE, INVALID_STATE };
struct StateQueryLimits {
  uint32_t node_ms{2000},peer_ms{5000};
  bool valid() const {return node_ms && peer_ms && node_ms<0x80000000UL && peer_ms<0x80000000UL;}
};

// Optional read-only extension, with one quota shared across its provider groups.
// Caller supplies an authenticated, session-fenced logical peer slot, not a MAC.
template<size_t Providers=4,size_t Peers=8> class StateProviderRegistry {
  static_assert(Providers>0 && Providers<=16 && Peers>0 && Peers<=64,"bounded state-provider capacities required");
 public:
  explicit StateProviderRegistry(StateQueryLimits limits={}) : limits_(limits) {}
  bool configure(StateQueryLimits limits) {if(count_ || !limits.valid())return false;limits_=limits;return true;}
  bool add(const char *resource,StateSnapshotProvider *provider) {
    if(!limits_.valid() || !provider || !resource_valid(resource) || count_==Providers || find(resource)!=Providers)return false;
    auto &entry=entries_[count_++];entry.provider=provider;
    for(size_t i=0;i<sizeof(entry.resource);++i){entry.resource[i]=resource[i];if(!resource[i])break;}
    return true;
  }
  bool handles(const char *resource) const {return find(resource)!=Providers;}
  static bool resource_valid(const char *value) {
    if(!value)return false;
    static constexpr char prefix[]="state/";
    for(size_t i=0;i<sizeof(prefix)-1;++i)if(value[i]!=prefix[i])return false;
    size_t n=0;while(n<64 && value[n]) {
      const char c=value[n];
      if(!((c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c=='/' || c=='_' || c=='-' || c=='.'))return false;
      ++n;
    }
    if(n<=6 || n==64)return false;
    return !equal_(value,"state/snapshot") && !equal_(value,"state/observation/v1");
  }
  StateQueryResult query(const char *resource,const char *command,bool no_arguments,size_t peer,
                         bool authorized,bool foreground_idle,uint32_t now,ProvidedState &out) {
    const size_t index=find(resource);if(index==Providers)return StateQueryResult::NOT_FOUND;
    if(!authorized || peer>=Peers)return StateQueryResult::UNAUTHORIZED;
    if(!no_arguments || !equal_(command,"get"))return StateQueryResult::INVALID_REQUEST;
    if(!limits_.valid() || !foreground_idle || (sent_ && uint32_t(now-last_)<limits_.node_ms) ||
        (peers_[peer].sent && uint32_t(now-peers_[peer].last)<limits_.peer_ms))return StateQueryResult::BUSY;
    // Even an empty/invalid provider response consumes this query allowance.
    sent_=peers_[peer].sent=true;last_=peers_[peer].last=now;
    ProvidedState candidate;
    if(!entries_[index].provider->read_state(now,candidate))return StateQueryResult::UNAVAILABLE;
    if(!candidate.valid())return StateQueryResult::INVALID_STATE;
    out=candidate;return StateQueryResult::READY;
  }
 private:
  static bool equal_(const char *a,const char *b) {
    if(!a || !b)return false;
    while(*a && *a==*b){++a;++b;}return *a==*b;
  }
  size_t find(const char *resource) const {
    if(!resource_valid_lookup_(resource))return Providers;
    for(size_t i=0;i<count_;++i)if(equal_(resource,entries_[i].resource))return i;
    return Providers;
  }
  static bool resource_valid_lookup_(const char *value) {
    if(!value)return false;size_t n=0;while(n<64 && value[n])++n;return n>0 && n<64;
  }
  struct Entry {char resource[64]{};StateSnapshotProvider *provider{nullptr};};
  struct Peer {uint32_t last{0};bool sent{false};};
  Entry entries_[Providers]{};Peer peers_[Peers]{};
  StateQueryLimits limits_;size_t count_{0};uint32_t last_{0};bool sent_{false};
};
}  // namespace esphome::communication_net_protocol
