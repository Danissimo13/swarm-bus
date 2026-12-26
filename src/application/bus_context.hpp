#pragma once

#include "application/ports.hpp"

namespace swarm {

struct BusContext {
  BusStore& store;
  EventPublisher& events;
  const Clock& clock;
  Sequence lastSequence = 0;

  Millis now() const { return clock.now(); }

  Sequence nextSequence() {
    store.saveSequence(++lastSequence);
    return lastSequence;
  }
};

}
