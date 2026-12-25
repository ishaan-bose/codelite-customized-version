# The security part of the AI agents. It has no windows and uses nothing of CodeLite, see README.md in this folder
project(codelite-agent-guard)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Linux only for now: the lock is made by bubblewrap
if(UNIX AND NOT APPLE)
  add_executable(codelite-agent-guard main.cpp Process.cpp Rules.cpp SafePoints.cpp)
  add_executable(codelite-tools codelite-tools.cpp)
  foreach(TARGET_NAME codelite-agent-guard codelite-tools)
    target_include_directories(${TARGET_NAME} PRIVATE "${CL_SRC_ROOT}/submodules/assistant/assistant/common")
    target_compile_options(${TARGET_NAME} PRIVATE -Wall -Wextra)
    # It must also start inside the lock, where only the folders of the system are visible
    target_link_options(${TARGET_NAME} PRIVATE -static-libstdc++ -static-libgcc)
    install(TARGETS ${TARGET_NAME} DESTINATION ${CMAKE_INSTALL_PREFIX}/bin)
  endforeach()
endif()
