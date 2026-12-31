#include "infrastructure/system.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <sys/socketvar.h>
#include <sys/sysctl.h>
#endif

namespace swarm {
namespace {

#ifdef _WIN32

std::string quoted(const std::string& argument) {
  if (!argument.empty() && argument.find_first_of(" \t\"&|<>^") == std::string::npos) return argument;
  std::string result = "\"";
  std::size_t backslashes = 0;
  for (const char c : argument) {
    if (c == '"') result.append(backslashes + 1, '\\');
    backslashes = c == '\\' ? backslashes + 1 : 0;
    result.push_back(c);
  }
  return result.append(backslashes, '\\') + "\"";
}

PROCESS_INFORMATION createProcess(std::string line, DWORD flags, bool inheritHandles) {
  STARTUPINFOA startup{};
  startup.cb = sizeof startup;
  PROCESS_INFORMATION process{};
  if (!CreateProcessA(nullptr, line.data(), nullptr, nullptr, inheritHandles, flags, nullptr, nullptr, &startup, &process))
    throw std::runtime_error("Cannot start: " + line);
  CloseHandle(process.hThread);
  return process;
}

ULONGLONG ticksOf(const FILETIME& time) {
  return (static_cast<ULONGLONG>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}

#else

std::string quoted(const std::string& argument) { return posixQuoted(argument); }

std::vector<char*> argumentPointers(const std::vector<std::string>& command) {
  std::vector<char*> pointers;
  for (const auto& argument : command) pointers.push_back(const_cast<char*>(argument.c_str()));
  pointers.push_back(nullptr);
  return pointers;
}

void redirectStandardStreamsToNull() {
  const int null = open("/dev/null", O_RDWR);
  for (int stream = 0; stream <= 2; ++stream) dup2(null, stream);
  if (null > 2) close(null);
}

#endif

}

Millis SystemClock::now() const {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

MachineLoad SystemLoadProbe::measure() {
  constexpr double weightOfNewest = 0.3;
  const auto current = readCpuTimes();
  const bool hasBaseline = previous_.total != 0 && current.total > previous_.total;
  if (hasBaseline) {
    const auto busy = static_cast<double>(current.busy - previous_.busy);
    const auto share = busy / static_cast<double>(current.total - previous_.total);
    smoothedCpu_ += weightOfNewest * (share * 100 - smoothedCpu_);
  }
  previous_ = current;
  return {static_cast<int>(std::lround(smoothedCpu_)), readMemoryPercent()};
}

std::string posixQuoted(const std::string& argument) {
  const auto safe = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-./:=@%+,";
  if (!argument.empty() && argument.find_first_not_of(safe) == std::string::npos) return argument;
  std::string result = "'";
  for (const char c : argument) result += c == '\'' ? "'\\''" : std::string(1, c);
  return result + "'";
}

std::string shellLine(const std::vector<std::string>& command) {
  if (command.size() == 1) return command.front();
  std::string line;
  for (const auto& argument : command) line += (line.empty() ? "" : " ") + quoted(argument);
  return line;
}

#ifdef _WIN32

SystemLoadProbe::CpuTimes SystemLoadProbe::readCpuTimes() {
  FILETIME idle, kernelWithIdle, user;
  if (!GetSystemTimes(&idle, &kernelWithIdle, &user)) return {};
  const auto total = ticksOf(kernelWithIdle) + ticksOf(user);
  return {total - ticksOf(idle), total};
}

int SystemLoadProbe::readMemoryPercent() {
  MEMORYSTATUSEX memory{};
  memory.dwLength = sizeof memory;
  return GlobalMemoryStatusEx(&memory) ? static_cast<int>(memory.dwMemoryLoad) : 0;
}

ChildProcess::ChildProcess(const std::vector<std::string>& command) {
  const auto process = createProcess("cmd.exe /d /s /c \"" + shellLine(command) + "\"", 0, true);
  process_ = reinterpret_cast<long long>(process.hProcess);
}

ChildProcess::~ChildProcess() { CloseHandle(reinterpret_cast<HANDLE>(process_)); }

bool ChildProcess::waitFor(Millis timeout, int& exitCode) {
  const auto handle = reinterpret_cast<HANDLE>(process_);
  if (WaitForSingleObject(handle, static_cast<DWORD>(timeout)) != WAIT_OBJECT_0) return false;
  DWORD code = 1;
  GetExitCodeProcess(handle, &code);
  exitCode = static_cast<int>(code);
  return true;
}

void ChildProcess::terminate() {
  runQuietly("taskkill /T /F /PID " + std::to_string(GetProcessId(reinterpret_cast<HANDLE>(process_))));
}

std::filesystem::path executablePath() {
  std::string buffer(32768, '\0');
  buffer.resize(GetModuleFileNameA(nullptr, buffer.data(), static_cast<DWORD>(buffer.size())));
  return buffer;
}

void spawnDetached(const std::vector<std::string>& command) {
  CloseHandle(createProcess(shellLine(command), CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, false).hProcess);
}

int runQuietly(const std::string& shellCommand) {
  const auto process = createProcess("cmd.exe /d /s /c \"" + shellCommand + "\"", CREATE_NO_WINDOW, false);
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hProcess);
  return static_cast<int>(code);
}

int currentProcessId() { return static_cast<int>(GetCurrentProcessId()); }

int parentProcessId() { return 0; }

bool isRunning(int) { return true; }

bool isTakingInput(int) { return false; }

std::vector<std::string> commandLineOf(int) { return {}; }

#else

#ifdef __APPLE__

SystemLoadProbe::CpuTimes SystemLoadProbe::readCpuTimes() {
  host_cpu_load_info_data_t info{};
  mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
  if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO, reinterpret_cast<host_info_t>(&info), &count) != KERN_SUCCESS)
    return {};
  const std::uint64_t busy = std::uint64_t{info.cpu_ticks[CPU_STATE_USER]} + info.cpu_ticks[CPU_STATE_SYSTEM] +
                             info.cpu_ticks[CPU_STATE_NICE];
  return {busy, busy + info.cpu_ticks[CPU_STATE_IDLE]};
}

int SystemLoadProbe::readMemoryPercent() {
  vm_statistics64_data_t info{};
  mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
  std::uint64_t installed = 0;
  std::size_t size = sizeof installed;
  if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&info), &count) != KERN_SUCCESS ||
      sysctlbyname("hw.memsize", &installed, &size, nullptr, 0) != 0)
    return 0;
  const auto appPages = std::uint64_t{info.internal_page_count} - info.purgeable_count;
  const auto usedPages = appPages + info.wire_count + info.compressor_page_count;
  return static_cast<int>(usedPages * static_cast<std::uint64_t>(getpagesize()) * 100 / installed);
}

#else

SystemLoadProbe::CpuTimes SystemLoadProbe::readCpuTimes() {
  std::ifstream file("/proc/stat");
  std::string label;
  std::uint64_t user = 0, nice = 0, system = 0, idle = 0, ioWait = 0, irq = 0, softIrq = 0, steal = 0;
  file >> label >> user >> nice >> system >> idle >> ioWait >> irq >> softIrq >> steal;
  const auto busy = user + nice + system + irq + softIrq + steal;
  return {busy, busy + idle + ioWait};
}

int SystemLoadProbe::readMemoryPercent() {
  std::ifstream file("/proc/meminfo");
  std::uint64_t total = 0, available = 0;
  std::string line;
  while (std::getline(file, line)) {
    std::istringstream fields(line);
    std::string name;
    std::uint64_t kilobytes = 0;
    fields >> name >> kilobytes;
    if (name == "MemTotal:") total = kilobytes;
    if (name == "MemAvailable:") available = kilobytes;
  }
  return total == 0 ? 0 : static_cast<int>((total - available) * 100 / total);
}

#endif

ChildProcess::ChildProcess(const std::vector<std::string>& command) {
  const std::vector<std::string> throughShell{"/bin/sh", "-c", command.front()};
  const auto& actual = command.size() == 1 ? throughShell : command;
  const auto arguments = argumentPointers(actual);
  ownGroup_ = !isatty(STDIN_FILENO);
  const pid_t child = fork();
  if (child < 0) throw std::runtime_error("Cannot start " + command.front());
  if (child == 0) {
    if (ownGroup_) setpgid(0, 0);
    execvp(arguments[0], arguments.data());
    _exit(127);
  }
  if (ownGroup_) setpgid(child, child);
  process_ = child;
}

ChildProcess::~ChildProcess() = default;

bool ChildProcess::waitFor(Millis timeout, int& exitCode) {
  constexpr Millis step = 20;
  for (Millis waited = 0; waited <= timeout; waited += step) {
    int status = 0;
    if (waitpid(static_cast<pid_t>(process_), &status, WNOHANG) == process_) {
      exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(step));
  }
  return false;
}

void ChildProcess::terminate() {
  const auto child = static_cast<pid_t>(process_);
  kill(ownGroup_ ? -child : child, SIGTERM);
}

std::filesystem::path executablePath() {
#ifdef __APPLE__
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string buffer(size, '\0');
  _NSGetExecutablePath(buffer.data(), &size);
  return std::filesystem::canonical(buffer.c_str());
#else
  return std::filesystem::canonical("/proc/self/exe");
#endif
}

void spawnDetached(const std::vector<std::string>& command) {
  const auto arguments = argumentPointers(command);
  const pid_t intermediate = fork();
  if (intermediate < 0) throw std::runtime_error("Cannot start " + command.front());
  if (intermediate > 0) {
    waitpid(intermediate, nullptr, 0);
    return;
  }
  setsid();
  if (fork() > 0) _exit(0);
  redirectStandardStreamsToNull();
  execv(arguments[0], arguments.data());
  _exit(127);
}

int runQuietly(const std::string& shellCommand) {
  const int status = std::system((shellCommand + " >/dev/null 2>&1").c_str());
  return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
}

int currentProcessId() { return static_cast<int>(getpid()); }

int parentProcessId() { return static_cast<int>(getppid()); }

bool isRunning(int process) { return kill(process, 0) == 0; }

#ifdef __APPLE__

bool isTakingInput(int process) {
  socket_fdinfo socket{};
  if (proc_pidfdinfo(process, STDIN_FILENO, PROC_PIDFDSOCKETINFO, &socket, sizeof socket) == sizeof socket)
    return (socket.psi.soi_state & SOI_S_CANTRCVMORE) == 0;
  pipe_fdinfo pipe{};
  if (proc_pidfdinfo(process, STDIN_FILENO, PROC_PIDFDPIPEINFO, &pipe, sizeof pipe) == sizeof pipe)
    return pipe.pipeinfo.pipe_peerhandle != 0;
  vnode_fdinfowithpath file{};
  if (proc_pidfdinfo(process, STDIN_FILENO, PROC_PIDFDVNODEPATHINFO, &file, sizeof file) != sizeof file) return false;
  return std::string(file.pvip.vip_path).starts_with("/dev/tty");
}

std::vector<std::string> commandLineOf(int process) {
  int query[] = {CTL_KERN, KERN_PROCARGS2, process};
  std::size_t size = 0;
  if (sysctl(query, 3, nullptr, &size, nullptr, 0) != 0) return {};
  std::string buffer(size, '\0');
  if (sysctl(query, 3, buffer.data(), &size, nullptr, 0) != 0 || size < sizeof(int)) return {};
  buffer.resize(size);
  const int count = *reinterpret_cast<const int*>(buffer.data());
  const auto endOfProgram = buffer.find('\0', sizeof(int));
  const auto start = buffer.find_first_not_of('\0', endOfProgram);
  if (start == std::string::npos) return {};
  std::istringstream stream(buffer.substr(start));
  std::vector<std::string> arguments;
  std::string argument;
  while (static_cast<int>(arguments.size()) < count && std::getline(stream, argument, '\0')) arguments.push_back(argument);
  return arguments;
}

#else

bool isTakingInput(int process) {
  const auto input = "/proc/" + std::to_string(process) + "/fd/0";
  std::error_code unreadable;
  const auto target = std::filesystem::read_symlink(input, unreadable).string();
  if (target.starts_with("/dev/pts/") || target.starts_with("/dev/tty")) return true;
  if (!target.starts_with("pipe:")) return false;
  const int pipe = open(input.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (pipe < 0) return false;
  pollfd state{pipe, POLLIN, 0};
  poll(&state, 1, 0);
  close(pipe);
  return (state.revents & POLLHUP) == 0;
}

std::vector<std::string> commandLineOf(int process) {
  std::ifstream stream("/proc/" + std::to_string(process) + "/cmdline", std::ios::binary);
  std::vector<std::string> arguments;
  std::string argument;
  while (std::getline(stream, argument, '\0')) arguments.push_back(argument);
  return arguments;
}

#endif

#endif

}
