cmake_minimum_required(VERSION 3.21)

project(launcherfix)

add_library(launcherfix SHARED launcher-fix.cpp patcher.cpp)

target_compile_features(launcherfix PUBLIC cxx_std_20)
set_target_properties(launcherfix PROPERTIES CXX_EXTENSIONS OFF)

set_target_properties(launcherfix PROPERTIES
    INTERPROCEDURAL_OPTIMIZATION ON
    UNITY_BUILD ON
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
)

target_link_libraries(launcherfix PRIVATE log)

# Unnamed GDPS additions to the game (loaded after Geometry Dash, see GeometryDashActivity).
# mobile/ is shared with the iOS build and comes from the mod repo (tools/sync-android.sh there).
add_library(unnamedgdps SHARED mobile/platform_android.cpp mobile/cocos.cpp mobile/copy.cpp mobile/menu.cpp mobile/demons.cpp mobile/ban.cpp)
target_include_directories(unnamedgdps PRIVATE mobile)
target_compile_features(unnamedgdps PUBLIC cxx_std_20)
target_link_libraries(unnamedgdps PRIVATE log dl)
