#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace swarm {

using Millis = std::int64_t;
using Sequence = std::int64_t;
using Strings = std::vector<std::string>;

inline constexpr Millis kSecond = 1000;
inline constexpr Millis kMinute = 60 * kSecond;
inline constexpr Millis kHour = 60 * kMinute;
inline constexpr Millis kDay = 24 * kHour;

inline const std::string kGlobalBus = "global";

class DomainError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

}
