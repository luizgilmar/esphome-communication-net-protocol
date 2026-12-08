#pragma once
#include "background_traffic_budget.h"

namespace esphome::communication_net_protocol {
// Single transport owner, separate completion mailbox per declared producer.
// A link completion is NOT proof of application-level state acceptance.
template<size_t Peers,size_t Owners,uint16_t OperationalOwner=0> class BackgroundResultDispatch {
  static_assert(Owners>0 && Owners<=8,"bounded producer capacity required");
  static_assert(OperationalOwner<=Owners,"operational owner must be a declared producer");
 public:
  struct Ticket {uint64_t transaction{0};typename BackgroundTrafficBudget<Peers>::Ticket budget;};
  explicit BackgroundResultDispatch(BackgroundTrafficLimits limits):budget_(limits) {}
  bool set_foreground(uint8_t mask) {return budget_.set_foreground(mask);}
  bool ready(uint16_t owner,size_t peer,uint32_t now) const {
    return owner && owner<=Owners && !boxes_[owner-1].ready && budget_.ready(peer,owner,now,OperationalOwner && owner==OperationalOwner);
  }
  bool begin(uint16_t owner,size_t peer,uint32_t now,Ticket &out) {
    if(!ready(owner,peer,now))return false;
    typename BackgroundTrafficBudget<Peers>::Ticket permit;
    const bool granted=OperationalOwner && owner==OperationalOwner ? budget_.acquire_operational(peer,owner,now,permit) : budget_.acquire(peer,owner,now,permit);
    if(!granted)return false;
    if(permit.token>0x7fffffffffffffffULL) {budget_.release(permit);return false;}
    active_={permit.token|(uint64_t(1)<<63),permit};out=active_;return true;
  }
  bool complete(uint64_t transaction,bool success) {
    if(!budget_.active() || transaction!=active_.transaction || !budget_.release(active_.budget))return false;
    auto &box=boxes_[active_.budget.owner-1];
    box.transaction=transaction;box.success=success;box.ready=true;
    active_={};return true;
  }
  bool take(uint16_t owner,uint64_t &transaction,bool &success) {
    if(!owner || owner>Owners || !boxes_[owner-1].ready)return false;
    const auto box=boxes_[owner-1];boxes_[owner-1]={};transaction=box.transaction;success=box.success;return true;
  }
  bool active() const {return budget_.active();}
  uint64_t active_transaction() const {return active_.transaction;}
 private:
  struct Completion {uint64_t transaction{0};bool success{false},ready{false};};
  BackgroundTrafficBudget<Peers> budget_;
  Completion boxes_[Owners]{};
  Ticket active_{};
};
}  // namespace esphome::communication_net_protocol
