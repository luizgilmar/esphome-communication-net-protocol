#ifndef WEATHER_TEST_DLL
#include <stdio.h>
#endif
#include "../components/communication_net_protocol/background_result_dispatch.h"
#include "../components/communication_net_protocol/background_result_channel.h"
#include "../components/communication_net_protocol/state_traffic_scheduler.h"
using namespace esphome::communication_net_protocol;
static unsigned checks=0;
#define CHECK(x) do {++checks;if(!(x))return __LINE__;} while(false)
using Dispatch=BackgroundResultDispatch<4,2>;
struct FakeResult {uint64_t transaction_id{0};};
struct FakeBackend {
  bool enabled{true},idle{true},admit{true},active{false},ready{false},success{false};
  uint64_t transaction{0};unsigned starts{0},takes{0};
  bool runtime_enabled() const {return enabled;}
  bool can_start_command() const {return idle && !active;}
  bool background_result_active() const {return active;}
  bool start_background_result(size_t,const FakeResult &result) {
    ++starts;if(!admit)return false;transaction=result.transaction_id;active=true;return true;
  }
  bool take_background_result_completion(uint64_t &tx,bool &ok) {
    ++takes;if(!ready)return false;tx=transaction;ok=success;ready=false;return true;
  }
};
int test_channel() {
  BackgroundResultChannel<FakeBackend,FakeResult,size_t,4,2> channel;
  FakeBackend radio;FakeResult result;uint64_t tx=0;bool ok=false;
  CHECK(!channel.start(1,0,result,0));
  CHECK(!channel.configure(nullptr,20,50));
  CHECK(!channel.configure(&radio,0,50));
  CHECK(channel.configure(&radio,20,50) && !channel.configure(&radio,20,50));
  CHECK(!channel.start(1,0,result,0));
  channel.poll(0);
  radio.enabled=false;CHECK(!channel.start(1,0,result,0) && radio.starts==0);radio.enabled=true;
  radio.idle=false;CHECK(!channel.start(1,0,result,0) && radio.starts==0);radio.idle=true;
  radio.admit=false;CHECK(!channel.start(1,0,result,0) && radio.starts==1);
  CHECK(!channel.take(1,tx,ok)); // Failed admission reported synchronously only.
  radio.admit=true;
  CHECK(!channel.start(2,1,result,19));
  CHECK(channel.start(2,1,result,20) && radio.starts==2);
  const auto second=result.transaction_id;
  channel.poll(COMMAND_PENDING);
  CHECK(!channel.start(1,0,result,100000) && !channel.take(2,tx,ok));
  radio.active=false;radio.ready=true;radio.success=true;
  channel.poll(COMMAND_PENDING);
  CHECK(!channel.take(1,tx,ok));
  CHECK(channel.take(2,tx,ok) && tx==second && ok);
  CHECK(!channel.start(1,0,result,100000));
  channel.poll(0);CHECK(channel.start(1,0,result,100000));
  const auto lost=result.transaction_id;
  radio.active=false; // Disabled/cancelled backend with missing completion.
  channel.poll(0);
  CHECK(channel.take(1,tx,ok) && tx==lost && !ok);
  CHECK(channel.start(2,2,result,100020));
  const auto live=result.transaction_id;
  radio.transaction=lost;radio.ready=true;radio.success=true; // Stale completion while another owner is active.
  channel.poll(0);CHECK(!channel.take(1,tx,ok) && !channel.take(2,tx,ok));
  CHECK(!channel.start(1,3,result,200000));
  radio.active=false;radio.transaction=live;radio.ready=true;
  channel.poll(0);CHECK(channel.take(2,tx,ok) && tx==live && ok);
  return 0;
}
int test_operational_priority() {
  using Priority=BackgroundResultDispatch<4,2,1>;
  Priority priority({20,50});Priority::Ticket data,operational;uint64_t tx=0;bool ok=false;
  CHECK(priority.set_foreground(0) && priority.begin(2,0,0,data));
  CHECK(!priority.ready(1,0,1000)); // Never preempt a physically owned transmission.
  CHECK(!priority.begin(1,0,1000,operational));
  CHECK(priority.complete(data.transaction,true) && priority.take(2,tx,ok));
  CHECK(priority.set_foreground(OPERATIONAL_STATE_PENDING));
  CHECK(priority.ready(1,0,1) && priority.begin(1,0,1,operational)); // No inherited weather delay.
  CHECK(priority.complete(operational.transaction,true) && priority.take(1,tx,ok));
  CHECK(!priority.ready(2,1,1000)); // Pending operational state blocks weather even when quota elapsed.
  CHECK(priority.set_foreground(COMMAND_PENDING));
  CHECK(!priority.ready(1,0,1000) && !priority.ready(2,0,1000));
  CHECK(priority.set_foreground(REPLY_PENDING));CHECK(!priority.ready(1,0,1000));
  CHECK(!priority.set_foreground(128) && !priority.ready(1,0,1000));
  CHECK(priority.set_foreground(0));
  CHECK(!priority.ready(2,0,50) && priority.ready(2,0,51));
  CHECK(priority.begin(2,0,51,data));
  CHECK(priority.complete(data.transaction,true) && priority.take(2,tx,ok));
  // Default dispatcher remains quota-bound for all owners unless explicitly opted in.
  Dispatch legacy({20,50});Dispatch::Ticket ticket;
  CHECK(legacy.set_foreground(0) && legacy.begin(2,0,0,ticket));
  CHECK(legacy.complete(ticket.transaction,true) && legacy.take(2,tx,ok));
  CHECK(!legacy.ready(1,0,1));

  StateTrafficScheduler<4,2> scheduler({10,20,20,100,0});StateTrafficScheduler<4,2>::Ticket scheduled;
  CHECK(!scheduler.pending() && scheduler.set_enabled(0,true));
  CHECK(scheduler.mark_latest(0,0) && scheduler.pending());
  CHECK(scheduler.take(1,true,scheduled) && scheduler.pending());
  CHECK(scheduler.mark_latest(0,0));
  CHECK(scheduler.complete(scheduled,true,2,0) && scheduler.pending());
  CHECK(!scheduler.take(20,true,scheduled) && scheduler.take(21,true,scheduled));
  CHECK(scheduler.set_enabled(0,false) && scheduler.pending()); // Wire still owned.
  CHECK(scheduler.complete(scheduled,true,22,0) && !scheduler.pending());

  BackgroundResultChannel<FakeBackend,FakeResult,size_t,4,2,1> channel;FakeBackend radio;FakeResult result;
  StateTrafficScheduler<4,1> updates({10,20,20,100,0});StateTrafficScheduler<4,1>::Ticket update;
  CHECK(channel.configure(&radio,20,50) && updates.set_enabled(0,true));
  unsigned operations=0,weather=0;
  for(uint32_t now=0;now<601;++now) {
    if(now<500 && now%40==0)CHECK(updates.mark_latest(0,0));
    channel.set_foreground(updates.pending()?OPERATIONAL_STATE_PENDING:0);
    if(updates.take(now,true,update)) {
      CHECK(channel.ready(1,0,now) && channel.start(1,0,result,now));
      radio.active=false;radio.ready=true;radio.success=true;channel.poll(OPERATIONAL_STATE_PENDING);
      CHECK(channel.take(1,tx,ok) && ok && updates.complete(update,true,now,0));++operations;
    }
    channel.set_foreground(updates.pending()?OPERATIONAL_STATE_PENDING:0);
    if(channel.ready(2,0,now)) {
      CHECK(now>=530 && channel.start(2,0,result,now));
      radio.active=false;radio.ready=true;radio.success=true;channel.poll(0);
      CHECK(channel.take(2,tx,ok) && ok);++weather;
    }
  }
  CHECK(operations==13 && weather>0);
  return 0;
}
int run_checks() {
  checks=0;Dispatch d({20,50});Dispatch::Ticket a,b;
  uint64_t tx=123;bool success=false;
  CHECK(!d.begin(1,0,0,a)); // Fail closed before foreground report.
  CHECK(d.set_foreground(0));
  CHECK(!d.begin(0,0,0,a) && !d.begin(3,0,0,a) && !d.begin(1,4,0,a));
  CHECK(d.begin(1,0,0,a) && d.active());
  CHECK((a.transaction>>63)==1 && a.transaction==d.active_transaction());
  CHECK(!d.begin(2,1,1000,b)); // Elapsed time never releases an in-flight slot.
  CHECK(!d.take(2,tx,success) && tx==123 && !success);
  CHECK(!d.complete(a.transaction+1,true) && d.active());
  CHECK(d.set_foreground(COMMAND_PENDING) && d.active());
  CHECK(d.complete(a.transaction,true) && !d.active());
  CHECK(!d.complete(a.transaction,true));
  CHECK(!d.begin(2,1,1000,b));
  CHECK(d.set_foreground(0));
  CHECK(!d.begin(1,1,1000,b)); // Unread owner mailbox must not be overwritten.
  CHECK(d.begin(2,1,1000,b) && b.transaction!=a.transaction);
  CHECK(!d.take(2,tx,success));
  CHECK(d.take(1,tx,success) && tx==a.transaction && success);
  CHECK(!d.take(1,tx,success));
  CHECK(d.complete(b.transaction,false));
  CHECK(d.take(2,tx,success) && tx==b.transaction && !success);
  CHECK(!d.begin(1,0,1019,a)); // Shared node quota across owners.
  CHECK(d.begin(1,0,1020,a));
  const auto previous=a.transaction;
  CHECK(d.complete(a.transaction,true) && d.take(1,tx,success));
  CHECK(!d.begin(2,0,1040,b)); // Shared per-peer quota across owners.
  CHECK(d.begin(2,0,1070,b));
  CHECK(!d.complete(previous,true) && d.active());
  CHECK(d.complete(b.transaction,true) && d.take(2,tx,success));
  CHECK(!d.set_foreground(128));
  CHECK(!d.begin(1,2,2000,a));
  CHECK(d.set_foreground(0));
  for(uint32_t n=0;n<1000;++n) {
    const uint16_t owner=uint16_t(n%2+1);const size_t peer=n%4;
    CHECK(d.begin(owner,peer,3000+n*100,a));
    CHECK(!d.take(uint16_t(3-owner),tx,success));
    CHECK(!d.complete(previous,true));
    CHECK(d.complete(a.transaction,(n%2)==0));
    CHECK(d.take(owner,tx,success) && tx==a.transaction && success==((n%2)==0));
  }
  Dispatch wrap({20,50});CHECK(wrap.set_foreground(0));
  CHECK(wrap.begin(1,0,0xfffffff0UL,a));
  CHECK(wrap.complete(a.transaction,true) && wrap.take(1,tx,success));
  CHECK(!wrap.begin(2,0,0,b));
  CHECK(wrap.begin(2,0,0x30,b));
  CHECK(wrap.complete(b.transaction,true) && wrap.take(2,tx,success));
  const int channel_line=test_channel();if(channel_line)return channel_line;
  const int priority_line=test_operational_priority();if(priority_line)return priority_line;
  return 0;
}
#ifdef WEATHER_TEST_DLL
extern "C" {
__declspec(dllexport) int weather_run(const uint8_t *,size_t) {return run_checks();}
__declspec(dllexport) unsigned weather_checks() {return checks;}
__declspec(dllexport) unsigned weather_packet_size() {return sizeof(Dispatch);}
__declspec(dllexport) unsigned weather_cache_size() {return sizeof(Dispatch::Ticket);}
void *memcpy(void *target,const void *source,size_t size) {
  auto *out=static_cast<volatile uint8_t *>(target);const auto *in=static_cast<const volatile uint8_t *>(source);
  for(size_t i=0;i<size;++i)out[i]=in[i];return target;
}
void *memset(void *target,int value,size_t size) {
  auto *out=static_cast<volatile uint8_t *>(target);for(size_t i=0;i<size;++i)out[i]=uint8_t(value);return target;
}
}
#else
int main() {const int line=run_checks();printf("line=%d checks=%u\n",line,checks);return line?1:0;}
#endif
