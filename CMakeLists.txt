cmake_minimum_required(VERSION 3.20)
project(HomeSeat2 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "HomeSeat 2 requires Windows.")
endif()

add_executable(homeseat-inventory src/inventory.cpp)
target_compile_features(homeseat-inventory PRIVATE cxx_std_17)
target_link_libraries(homeseat-inventory PRIVATE user32)

add_executable(homeseat-input-counter src/input_counter.cpp)
target_compile_features(homeseat-input-counter PRIVATE cxx_std_17)
target_link_libraries(homeseat-input-counter PRIVATE user32 gdi32)

add_executable(homeseat-sessions src/session_diagnostics.cpp)
target_compile_features(homeseat-sessions PRIVATE cxx_std_17)
target_link_libraries(homeseat-sessions PRIVATE user32 wtsapi32)

add_executable(homeseat-agent src/seat_agent.cpp)
add_executable(homeseat-coordinator src/seat_coordinator.cpp)
target_compile_features(homeseat-agent PRIVATE cxx_std_17)
target_compile_features(homeseat-coordinator PRIVATE cxx_std_17)
target_link_libraries(homeseat-coordinator PRIVATE advapi32 ole32)
add_dependencies(homeseat-coordinator homeseat-agent)
