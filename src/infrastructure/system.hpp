#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "application/ports.hpp"

namespace swarm {

class SystemClock : public Clock {
 public:
  Millis now() const override;
};

class SystemLoadProbe : public LoadProbe {
 public:
  MachineLoad measure() override;

 private:
  struct CpuTimes {
    std::uint64_t busy = 0;
    std::uint64_t total = 0;
  };

  static CpuTimes readCpuTimes();
  static int readMemoryPercent();

  CpuTimes previous_;
  double smoothedCpu_ = 0;
};

class ChildProcess {
 public:
  explicit ChildProcess(const std::vector<std::string>& command);
  ~ChildProcess();
  ChildProcess(const ChildProcess&) = delete;
  ChildProcess& operator=(const ChildProcess&) = delete;

  bool waitFor(Millis timeout, int& exitCode);
  void terminate();

 private:
  long long process_ = 0;
  bool ownGroup_ = false;
};

std::filesystem::path executablePath();
void spawnDetached(const std::vector<std::string>& command);
int runQuietly(const std::string& shellCommand);
std::string posixQuoted(const std::string& argument);
std::string shellLine(const std::vector<std::string>& command);
int currentProcessId();
int parentProcessId();
bool isRunning(int process);
bool isTakingInput(int process);
std::vector<std::string> commandLineOf(int process);

}
