set(WEB_ASSETS web/index.html web/app.js web/style.css web/manifest.webmanifest assets/icon.svg)
set(WEB_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/web_assets.cpp)
set(WEB_ENTRIES "")
set(WEB_ARRAYS "")
set(WEB_INDEX 0)
foreach(asset ${WEB_ASSETS})
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${asset})
  file(READ ${asset} content HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${content}")
  get_filename_component(name ${asset} NAME)
  string(APPEND WEB_ARRAYS "const unsigned char asset_${WEB_INDEX}[] = {${bytes}};\n")
  string(APPEND WEB_ENTRIES "  {\"/${name}\", {reinterpret_cast<const char*>(asset_${WEB_INDEX}), sizeof(asset_${WEB_INDEX})}},\n")
  math(EXPR WEB_INDEX "${WEB_INDEX} + 1")
endforeach()
file(CONFIGURE OUTPUT ${WEB_SOURCE} @ONLY CONTENT [[
#include "infrastructure/web_assets.hpp"

namespace swarm {
namespace {
@WEB_ARRAYS@
}

const std::map<std::string, std::string_view>& webAssets() {
  static const std::map<std::string, std::string_view> assets{
@WEB_ENTRIES@  };
  return assets;
}
}
]])
add_library(swarm_web STATIC ${WEB_SOURCE})
target_include_directories(swarm_web PUBLIC src)
