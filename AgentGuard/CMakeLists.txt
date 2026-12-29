# The security part of the AI agents. It has no windows and uses nothing of CodeLite, see README.md in this folder
project(codelite-agent-guard)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
  # Windows: the lock is made by MXC (Microsoft Execution Containers), see README.md
  set(WINDOWS_SOURCES windows/WinUtil.cpp)
  add_executable(codelite-agent-guard windows/guard.cpp windows/Lock.cpp windows/MxcPolicy.cpp Rules.cpp
                                      SafePoints.cpp ${WINDOWS_SOURCES})
  add_executable(codelite-tools codelite-tools.cpp ${WINDOWS_SOURCES})
  target_link_libraries(codelite-agent-guard PRIVATE ws2_32 shell32 advapi32)
  target_link_libraries(codelite-tools PRIVATE shell32)
  foreach(TARGET_NAME codelite-agent-guard codelite-tools)
    target_include_directories(${TARGET_NAME} PRIVATE "${CL_SRC_ROOT}/submodules/assistant/assistant/common")
    target_compile_definitions(${TARGET_NAME} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
                                                      _WIN32_WINNT=0x0A00)
    target_compile_options(${TARGET_NAME} PRIVATE -Wall -Wextra)
    # The lock gets copies of these two programs: they must not need a DLL
    target_link_options(${TARGET_NAME} PRIVATE -static)
    install(TARGETS ${TARGET_NAME} DESTINATION ${CL_INSTALL_BIN})
  endforeach()
elseif(UNIX AND NOT APPLE)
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
