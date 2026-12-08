#pragma once
#include "background_result_dispatch.h"
namespace esphome::communication_net_protocol {
// Backend contract: same synchronous admission/completion API as the existing
// radio endpoint. Tested with a fake backend, no device or SDK needed.
template<class Backend,class Result,class Peer,size_t Peers,size_t Owners,uint16_t OperationalOwner=0> class BackgroundResultChannel {
 public:
  bool configure(Backend *backend,uint32_t node,uint32_t peer) {
    if(backend_ || !backend || !BackgroundTrafficLimits{node,peer}.valid())return false;
    backend_=backend;dispatch_=Dispatch({node,peer});return true;
  }
  void poll(uint8_t foreground) {
    dispatch_.set_foreground(foreground);
    if(!backend_)return;
    uint64_t transaction=0;bool success=false;
    if(backend_->take_background_result_completion(transaction,success))dispatch_.complete(transaction,success);
    // Loss of backend ownership is terminal. Elapsed time alone is never used
    // to release ownership; cancellation remains the backend's responsibility.
    if(dispatch_.active() && !backend_->background_result_active())
      dispatch_.complete(dispatch_.active_transaction(),false);
  }
  bool set_foreground(uint8_t foreground) {return dispatch_.set_foreground(foreground);}
  bool ready(uint16_t owner,Peer peer,uint32_t now) const {
    return backend_ && backend_->runtime_enabled() && backend_->can_start_command() && dispatch_.ready(owner,peer,now);
  }
  bool start(uint16_t owner,Peer peer,Result &result,uint32_t now) {
    if(!ready(owner,peer,now))return false;
    typename Dispatch::Ticket ticket;
    if(!dispatch_.begin(owner,peer,now,ticket))return false;
    result.transaction_id=ticket.transaction;
    if(backend_->start_background_result(peer,result))return true;
    dispatch_.complete(ticket.transaction,false);
    uint64_t discarded=0;bool failed=false;dispatch_.take(owner,discarded,failed);
    return false;
  }
  bool take(uint16_t owner,uint64_t &transaction,bool &success) {return dispatch_.take(owner,transaction,success);}
 private:
  using Dispatch=BackgroundResultDispatch<Peers,Owners,OperationalOwner>;
  Dispatch dispatch_{{2000,5000}};
  Backend *backend_{nullptr};
};
}  // namespace esphome::communication_net_protocol
