#pragma once

#include "domain/common.hpp"

namespace swarm {

struct MachineLoad {
  int cpuPercent = 0;
  int memoryPercent = 0;
};

struct MachineLimits {
  static constexpr int kMaxSlots = 64;
  static constexpr int kMinPercent = 10;
  static constexpr int kUnlimitedPercent = 100;

  int slots = 2;
  bool holdOnLoad = false;
  int cpuPercent = 80;
  int memoryPercent = 90;

  void validate() const {
    if (slots < 1 || slots > kMaxSlots) throw DomainError("Commands at once must be between 1 and 64");
    if (!isPercent(cpuPercent) || !isPercent(memoryPercent)) throw DomainError("Load limits must be between 10 and 100 percent");
  }

  bool allows(const MachineLoad& load) const {
    return !holdOnLoad || (isWithin(load.cpuPercent, cpuPercent) && isWithin(load.memoryPercent, memoryPercent));
  }

 private:
  static bool isPercent(int value) { return value >= kMinPercent && value <= kUnlimitedPercent; }
  static bool isWithin(int load, int limit) { return limit == kUnlimitedPercent || load <= limit; }
};

}
