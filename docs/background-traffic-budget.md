# Optional shared background budget

Pure C++ helper in components/communication_net_protocol/background_traffic_budget.h. Not connected to current light-state publishers, transport drivers or command runtime. Existing device behavior and pinned references remain unchanged.

One BackgroundTrafficBudget instance must be owned by the node-wide runtime and shared by background producers. Peer indices must use the same configured slot map. Nonzero owner IDs identify producers; the adapter must validate them and the peer map. This helper does not authenticate messages.

The runtime supplies the aggregate foreground-demand mask (commands, replies, operational state). Unknown initial demand and invalid masks fail closed. acquire charges node and peer quotas, even when the subsequent transport start fails. There is at most one active background ticket. Token/peer/owner must match to release; timeouts and foreground arrivals do not implicitly release a real transport still in flight. The adapter must cancel between safe transport boundaries and report terminal completion. Foreground commands must not be routed through this low-priority budget.

This budget is not an independent additional allowance alongside StateTrafficScheduler. Integration must give background producers a shared outer gate and preserve existing limits, authentication and cancellation semantics. Existing direct-peer tests do not prove mesh forwarding priority or real command latency.

Native tests reside in the sibling NSPanel repository tests/weather_traffic_test.cpp and compile the actual header directly. Run tools/testar-modelo-meteorologico.py --suite traffic with an available compiler. Results include shared producer quotas, protected foreground demand, ten simulated consumers, failure/retry bounds and consumer restarts. ESP32 integration/stack/radio validation remains pending; no deployment is part of this commit.
