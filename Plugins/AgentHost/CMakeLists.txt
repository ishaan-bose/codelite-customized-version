# set the plugin name here
set(PLUGIN_NAME "AgentHost")

# Our project is called 'plugin' this is how it will be called in visual studio,
# and in our makefiles.
project(${PLUGIN_NAME})

# wxWidgets include (this will do all the magic to configure everything)
include("${wxWidgets_USE_FILE}")

if(USE_PCH AND NOT MINGW)
  add_definitions(-include "${CL_PCH_FILE}")
  add_definitions(-Winvalid-pch)
endif()

wxcrafter_target(
  AgentHost "${CMAKE_CURRENT_SOURCE_DIR}/AgentHostUI.wxcp" "AgentHostUI.cpp" "AgentHostUI.hpp")

file(GLOB SRCS "*.cpp")
# The rules about folders and files. The guard uses the same source
list(APPEND SRCS "${CL_SRC_ROOT}/AgentGuard/Rules.cpp")
if(WIN32)
  list(APPEND SRCS "${CL_SRC_ROOT}/AgentGuard/windows/WinUtil.cpp"
       "${CL_SRC_ROOT}/AgentGuard/windows/MxcPolicy.cpp")
endif()

# Define the output
add_library(${PLUGIN_NAME} SHARED ${SRCS} ${WXCRAFTER_AgentHost_OUTPUTS})

if(UNIX OR APPLE)
  set_target_properties(${PLUGIN_NAME} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

if(USE_PCH)
  target_precompile_headers(${PLUGIN_NAME} REUSE_FROM PCH)
endif()

message(
  STATUS "WXCRAFTER_AgentHost_OUTPUTDIR => ${WXCRAFTER_AgentHost_OUTPUTDIR}")
# Remove the "lib" prefix from the plugin name
set_target_properties(${PLUGIN_NAME} PROPERTIES PREFIX "")
target_include_directories(${PLUGIN_NAME}
                           PUBLIC "${WXCRAFTER_AgentHost_OUTPUTDIR}"
                                  "${CL_SRC_ROOT}/submodules/assistant/assistant/common")
target_link_libraries(${PLUGIN_NAME} ${LINKER_OPTIONS} libcodelite plugin)

cl_install_plugin(${PLUGIN_NAME})

# The descriptions of the agents, the list of actions and the help texts
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources/" DESTINATION "${CL_RESOURCES_DIR}/agent")
# The installer of the safety tools, for the window "Set Up This Computer"
if(UNIX AND NOT APPLE)
  install(PROGRAMS "${CL_SRC_ROOT}/scripts/install-agent-tools.sh" DESTINATION "${CL_RESOURCES_DIR}/agent")
  install(FILES "${CL_SRC_ROOT}/AgentGuard/gate/go.mod" "${CL_SRC_ROOT}/AgentGuard/gate/go.sum"
          DESTINATION "${CL_RESOURCES_DIR}/agent/gate")
endif()
if(WIN32)
  # The lock and the internet gate, when they are there: GitHub puts them into this folder for the installer, with
  # scripts/install-agent-tools.ps1 -ForInstaller
  install(DIRECTORY "${CL_SRC_ROOT}/.ai-tools/" DESTINATION "${CL_INSTALL_BIN}" OPTIONAL)
  install(PROGRAMS "${CL_SRC_ROOT}/scripts/install-agent-tools.ps1" DESTINATION "${CL_RESOURCES_DIR}/agent")
  install(FILES "${CL_SRC_ROOT}/AgentGuard/gate/go.mod" "${CL_SRC_ROOT}/AgentGuard/gate/go.sum"
          DESTINATION "${CL_RESOURCES_DIR}/agent/gate")
endif()
# The same pages as on the web, for the agents to read
install(
  DIRECTORY "${CL_SRC_ROOT}/docs/docs/fork/"
  DESTINATION "${CL_RESOURCES_DIR}/agent/docs"
  FILES_MATCHING
  PATTERN "*.md")
install(FILES "${CL_SRC_ROOT}/docs/docs/AI/agent_host.md" DESTINATION "${CL_RESOURCES_DIR}/agent/docs")
