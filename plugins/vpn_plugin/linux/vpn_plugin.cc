#include "include/vpn_plugin/vpn_plugin.h"

#include <string>

#include "linux_vpn_engine.h"
#include "platform_api.g.h"
#include "trusttunnel_transport.h"

#define VPN_PLUGIN(obj) \
  (G_TYPE_CHECK_INSTANCE_CAST((obj), vpn_plugin_get_type(), VpnPlugin))

// Compile-time guard: vpn_plugin.cc is the only seam where the engine header
// meets the Pigeon-generated one. The engine works with raw integers
// validated against the 0..5 range, so any reordering of the Pigeon enum must
// break this build instead of silently corrupting the Dart-side state. Kept
// out of linux_vpn_engine.h and the unit tests on purpose: platform_api.g.h
// pulls in the Flutter Linux SDK, and the engine / test target must stay free
// of both Pigeon and GObject.
static_assert(static_cast<int>(VPN_PLUGIN_VPN_MANAGER_STATE_DISCONNECTED) ==
                  static_cast<int>(vpn_plugin::kEngineStateDisconnected),
              "Pigeon VpnManagerState drifted from vpn_plugin::VpnEngineState");
static_assert(static_cast<int>(VPN_PLUGIN_VPN_MANAGER_STATE_CONNECTING) ==
                  static_cast<int>(vpn_plugin::kEngineStateConnecting),
              "Pigeon VpnManagerState drifted from vpn_plugin::VpnEngineState");
static_assert(static_cast<int>(VPN_PLUGIN_VPN_MANAGER_STATE_CONNECTED) ==
                  static_cast<int>(vpn_plugin::kEngineStateConnected),
              "Pigeon VpnManagerState drifted from vpn_plugin::VpnEngineState");
static_assert(static_cast<int>(VPN_PLUGIN_VPN_MANAGER_STATE_WAITING_FOR_RECOVERY) ==
                  static_cast<int>(vpn_plugin::kEngineStateWaitingForRecovery),
              "Pigeon VpnManagerState drifted from vpn_plugin::VpnEngineState");
static_assert(static_cast<int>(VPN_PLUGIN_VPN_MANAGER_STATE_RECOVERING) ==
                  static_cast<int>(vpn_plugin::kEngineStateRecovering),
              "Pigeon VpnManagerState drifted from vpn_plugin::VpnEngineState");
static_assert(static_cast<int>(VPN_PLUGIN_VPN_MANAGER_STATE_WAITING_FOR_NETWORK) ==
                  static_cast<int>(vpn_plugin::kEngineStateWaitingForNetwork),
              "Pigeon VpnManagerState drifted from vpn_plugin::VpnEngineState");

static const char kStateEventChannelName[] = "vpn_plugin_event_channel";
static const char kQueryLogEventChannelName[] = "vpn_plugin_event_channel_query_log";

struct _VpnPlugin {
  GObject parent_instance;

  FlEventChannel* state_event_channel;
  gboolean state_listening;

  // Registered because Dart listens to it, but nothing is published yet: the
  // connection-info transport arrives with the TrustTunnel backend.
  FlEventChannel* query_log_event_channel;

  vpn_plugin::TrustTunnelTransport* transport;
  vpn_plugin::LinuxVpnEngine* engine;
};

G_DEFINE_TYPE(VpnPlugin, vpn_plugin, g_object_get_type())

// -------- EventChannel helpers --------

static void emit_vpn_state(VpnPlugin* self, VpnPluginVpnManagerState state) {
  if (self->state_event_channel == NULL || !self->state_listening) {
    return;
  }
  g_autoptr(FlValue) event = fl_value_new_int(static_cast<int64_t>(state));
  GError* error = NULL;
  if (!fl_event_channel_send(self->state_event_channel, event, NULL, &error)) {
    g_warning("vpn_plugin: failed to send state event: %s",
              error != NULL ? error->message : "unknown");
    g_clear_error(&error);
  }
}

static void on_engine_state(void* user_data, int state) {
  emit_vpn_state(VPN_PLUGIN(user_data), static_cast<VpnPluginVpnManagerState>(state));
}

static FlMethodErrorResponse* state_listen_cb(FlEventChannel* /*channel*/,
                                              FlValue* /*args*/,
                                              gpointer user_data) {
  VpnPlugin* self = VPN_PLUGIN(user_data);
  const auto state =
      static_cast<VpnPluginVpnManagerState>(self->engine->GetCurrentState());
  self->state_listening = TRUE;
  emit_vpn_state(self, state);
  return NULL;
}

static FlMethodErrorResponse* state_cancel_cb(FlEventChannel* /*channel*/,
                                              FlValue* /*args*/,
                                              gpointer user_data) {
  VPN_PLUGIN(user_data)->state_listening = FALSE;
  return NULL;
}

static FlMethodErrorResponse* query_log_listen_cb(FlEventChannel* /*channel*/,
                                                  FlValue* /*args*/,
                                                  gpointer /*user_data*/) {
  // No connection-info records are produced yet; the transport publishes them.
  return NULL;
}

static FlMethodErrorResponse* query_log_cancel_cb(FlEventChannel* /*channel*/,
                                                  FlValue* /*args*/,
                                                  gpointer /*user_data*/) {
  return NULL;
}

// -------- IVpnManager implementation --------

static VpnPluginIVpnManagerStartResponse* start(const gchar* config,
                                                gboolean /*fall_into_recovery*/,
                                                gpointer user_data) {
  VpnPlugin* self = VPN_PLUGIN(user_data);
  std::string error;
  if (!self->engine->Start(config != NULL ? config : "", &error)) {
    return vpn_plugin_i_vpn_manager_start_response_new_error(
        "vpn_unavailable", error.c_str(), NULL);
  }
  return vpn_plugin_i_vpn_manager_start_response_new();
}

static VpnPluginIVpnManagerStopResponse* stop(gpointer user_data) {
  VpnPlugin* self = VPN_PLUGIN(user_data);
  std::string error;
  if (!self->engine->Stop(&error)) {
    return vpn_plugin_i_vpn_manager_stop_response_new_error(
        "vpn_stop_failed", error.c_str(), NULL);
  }
  return vpn_plugin_i_vpn_manager_stop_response_new();
}

static VpnPluginIVpnManagerUpdateConfigurationResponse* update_configuration(
    const gchar* /*config*/,
    gpointer /*user_data*/) {
  return vpn_plugin_i_vpn_manager_update_configuration_response_new();
}

static VpnPluginIVpnManagerGetCurrentStateResponse* get_current_state(
    gpointer user_data) {
  VpnPlugin* self = VPN_PLUGIN(user_data);
  const auto state = static_cast<VpnPluginVpnManagerState>(self->engine->GetCurrentState());
  return vpn_plugin_i_vpn_manager_get_current_state_response_new(state);
}

static VpnPluginIVpnManagerExportLogsResponse* export_logs(gpointer /*user_data*/) {
  g_autoptr(FlValue) empty = fl_value_new_list();
  return vpn_plugin_i_vpn_manager_export_logs_response_new(empty);
}

static VpnPluginIVpnManagerClearLogsResponse* clear_logs(gpointer user_data) {
  VPN_PLUGIN(user_data)->engine->ClearLogs();
  return vpn_plugin_i_vpn_manager_clear_logs_response_new();
}

// -------- IDeepLink stubs --------

static VpnPluginIDeepLinkDecodeResponse* decode(const gchar* /*uri*/,
                                                gpointer /*user_data*/) {
  return vpn_plugin_i_deep_link_decode_response_new_error(
      "not_implemented", "Deep links are not implemented on Linux yet.", NULL);
}

static VpnPluginIDeepLinkEncodeResponse* encode(const gchar* /*endpoint_toml*/,
                                                gpointer /*user_data*/) {
  return vpn_plugin_i_deep_link_encode_response_new_error(
      "not_implemented", "Deep links are not implemented on Linux yet.", NULL);
}

// -------- ISubscription stub (async) --------

static void fetch_and_apply(
    const gchar* /*endpoint_toml*/,
    VpnPluginISubscriptionResponseHandle* response_handle,
    gpointer /*user_data*/) {
  vpn_plugin_i_subscription_respond_error_fetch_and_apply(
      response_handle, "internal_error",
      "Subscriptions are not supported on Linux yet.", NULL);
}

// -------- GObject lifecycle --------

static void vpn_plugin_dispose(GObject* object) {
  VpnPlugin* self = VPN_PLUGIN(object);

  // GObject may invoke dispose more than once; null the pointers out so the
  // second pass is a no-op. Destroy the engine first: its destructor drops the
  // transport handlers, so a live transport cannot touch a destroyed engine.
  delete self->engine;
  self->engine = nullptr;
  delete self->transport;
  self->transport = nullptr;

  // The event channels hold no strong reference to the plugin; release their
  // handlers before dropping the channel objects.
  if (self->state_event_channel != NULL) {
    fl_event_channel_set_stream_handlers(self->state_event_channel, NULL, NULL, NULL, NULL);
    g_clear_object(&self->state_event_channel);
  }
  if (self->query_log_event_channel != NULL) {
    fl_event_channel_set_stream_handlers(self->query_log_event_channel, NULL, NULL, NULL, NULL);
    g_clear_object(&self->query_log_event_channel);
  }

  G_OBJECT_CLASS(vpn_plugin_parent_class)->dispose(object);
}

static void vpn_plugin_class_init(VpnPluginClass* klass) {
  G_OBJECT_CLASS(klass)->dispose = vpn_plugin_dispose;
}

static void vpn_plugin_init(VpnPlugin* self) {
  self->state_listening = FALSE;
  self->transport = vpn_plugin::CreateTrustTunnelTransport().release();
  self->engine = new vpn_plugin::LinuxVpnEngine(self->transport, on_engine_state, self);
}

void vpn_plugin_register_with_registrar(FlPluginRegistrar* registrar) {
  FlBinaryMessenger* messenger = fl_plugin_registrar_get_messenger(registrar);
  VpnPlugin* plugin = VPN_PLUGIN(g_object_new(vpn_plugin_get_type(), NULL));

  g_autoptr(FlStandardMethodCodec) method_codec = fl_standard_method_codec_new();

  plugin->state_event_channel = fl_event_channel_new(
      messenger, kStateEventChannelName, FL_METHOD_CODEC(method_codec));
  fl_event_channel_set_stream_handlers(plugin->state_event_channel, state_listen_cb,
                                       state_cancel_cb, plugin, NULL);

  plugin->query_log_event_channel = fl_event_channel_new(
      messenger, kQueryLogEventChannelName, FL_METHOD_CODEC(method_codec));
  fl_event_channel_set_stream_handlers(
      plugin->query_log_event_channel, query_log_listen_cb, query_log_cancel_cb,
      plugin, NULL);

  // Field order: start, stop, update_configuration, get_current_state,
  // export_logs, clear_logs.
  static const VpnPluginIVpnManagerVTable kVpnVTable = {
      start,
      stop,
      update_configuration,
      get_current_state,
      export_logs,
      clear_logs,
  };
  vpn_plugin_i_vpn_manager_set_method_handlers(
      messenger, NULL, &kVpnVTable, g_object_ref(plugin), g_object_unref);

  static const VpnPluginIDeepLinkVTable kDeepLinkVTable = {
      decode,
      encode,
  };
  vpn_plugin_i_deep_link_set_method_handlers(
      messenger, NULL, &kDeepLinkVTable, g_object_ref(plugin),
      g_object_unref);

  static const VpnPluginISubscriptionVTable kSubscriptionVTable = {
      fetch_and_apply,
  };
  vpn_plugin_i_subscription_set_method_handlers(
      messenger, NULL, &kSubscriptionVTable, g_object_ref(plugin),
      g_object_unref);

  g_object_unref(plugin);
}
