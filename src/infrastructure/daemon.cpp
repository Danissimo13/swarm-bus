#include "infrastructure/daemon.hpp"

#include <csignal>

#include "infrastructure/command_server.hpp"
#include "infrastructure/event_hub.hpp"
#include "infrastructure/sqlite_store.hpp"
#include "infrastructure/system.hpp"
#include "infrastructure/web_server.hpp"

namespace swarm {
namespace {

constexpr Millis kTickInterval = kSecond;

volatile std::sig_atomic_t interrupted = 0;

void onSignal(int) { interrupted = 1; }

}

void runDaemon(const Settings& settings) {
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);

  EventHub events(settings.eventEndpoint());
  SqliteStore store(stateHome() / "bus.db");
  const SystemClock clock;
  SystemLoadProbe probe;
  SettingsLimitsStore limitsStore;
  CommandRouter router(store, events, clock, probe, limitsStore, settings.limits, settings.token);
  CommandServer commands(router, settings.commandEndpoint());
  const WebServer web(router, events, settings);

  Millis tickedAt = 0;
  while (!interrupted && !router.isStopRequested()) {
    if (clock.now() - tickedAt >= kTickInterval) {
      router.tick();
      tickedAt = clock.now();
    }
    commands.serveFor(kTickInterval);
  }
}

}
