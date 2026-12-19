#ifndef VPN_PLUGIN_LINUX_VPN_ENGINE_H_
#define VPN_PLUGIN_LINUX_VPN_ENGINE_H_

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

#include "trusttunnel_transport.h"

namespace vpn_plugin {

// Fired by the transport on the GLib main context; the receiver must marshal
// to the threads it needs if required.
typedef void (*VpnEngineStateCallback)(void* user_data, int state);

// JSON connection telemetry listener, running on the GLib main context.
using ConnectionInfoSink = std::function<void(const std::string& json)>;

// Upper bound for waiting out a backend-side stop in Start().
static constexpr int kDefaultAlreadyRunningWaitTimeoutMs = 3000;

// Linux VPN engine backed by a TrustTunnelTransport. Free of GTK specifics
// for standalone unit testing; the transport is injected, so tests run
// against a mock. The transport is not owned and must outlive the engine.
class LinuxVpnEngine {
 public:
  LinuxVpnEngine(TrustTunnelTransport* transport,
                 VpnEngineStateCallback callback,
                 void* user_data,
                 int already_running_wait_timeout_ms = kDefaultAlreadyRunningWaitTimeoutMs);
  ~LinuxVpnEngine();

  LinuxVpnEngine(const LinuxVpnEngine&) = delete;
  LinuxVpnEngine& operator=(const LinuxVpnEngine&) = delete;

  // Starts a VPN session. On failure returns false and fills the error message.
  // An explicit Start(config) replaces an already running session: the backend
  // is asked to stop it, the teardown is waited out (bounded), and the start
  // is retried once. An ALREADY_RUNNING reply is never resolved by adopting
  // the existing session — that is reserved for GetCurrentState().
  bool Start(const std::string& config, std::string* error_message);
  // Requests the backend to stop the session. Returns false when the backend
  // is unreachable; in that case the cached state is left unchanged.
  bool Stop(std::string* error_message);
  // Returns the current VPN state, synchronizing it with the transport first
  // so the initial request and later refreshes see an adopted session even
  // when Start() was never called from this client.
  int GetCurrentState();
  // Forwards the clear-logs request to the transport.
  void ClearLogs();

  // Registers the sink receiving JSON connection telemetry records.
  // The sink runs on the GLib main context.
  void SetConnectionInfoSink(ConnectionInfoSink sink);

 private:
  // Transport event handlers (called on the GLib main context).
  void OnDaemonState(int state);
  void OnDaemonConnectionInfo(const std::string& json);

  // Polls the transport state until it reports DISCONNECTED or the timeout
  // expires; used to serialize a start behind a still-running stop.
  bool WaitForDaemonDisconnected(int timeout_ms);
  // Applies the transport-reported state unless a newer transport event (a
  // signal delivered while a synchronous call was in flight) has been applied
  // already.
  void ApplyDaemonStateIfUnchanged(uint64_t generation);
  // Publishes DISCONNECTED after a failed start attempt.
  void RollBackToDisconnected();
  // Re-reads the real backend state after a failed replace-start and applies
  // it instead of lying about DISCONNECTED (unless the backend is unreachable
  // or actually disconnected).
  void RollBackToActualState();

  TrustTunnelTransport* const transport_;
  VpnEngineStateCallback callback_;
  void* user_data_;
  ConnectionInfoSink connection_info_sink_;

  std::atomic<int> state_;
  // Bumped on every accepted transport state event (signals and GetState
  // refreshes alike). Atomic: the guards that compare against a snapshot
  // (ApplyDaemonStateIfUnchanged) must observe a consistent generation even
  // if a future refactor moves parts of the flow off the main GLib context.
  std::atomic<uint64_t> state_generation_{0};
  // Upper bound for waiting out a backend-side stop in Start(); injectable so
  // unit tests stay fast.
  int already_running_wait_timeout_ms_;
};

}  // namespace vpn_plugin

#endif  // VPN_PLUGIN_LINUX_VPN_ENGINE_H_
