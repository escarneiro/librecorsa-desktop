# net: racing against other people. What goes over the wire and the checks on what comes in. No Qt, SDL or Vulkan here
find_package(ICU REQUIRED COMPONENTS uc)
add_library(lcd_net STATIC
    car_packet.cpp
    car_packet.hpp
    car_sign.cpp
    car_sign.hpp
    checks.cpp
    checks.hpp
    driver_code.cpp
    driver_code.hpp
    messages.cpp
    messages.hpp
    packet_numbers.cpp
    packet_numbers.hpp
    race_grid.cpp
    race_grid.hpp
    remote_cars.cpp
    remote_cars.hpp
    room.cpp
    room.hpp
    room_code.cpp
    room_code.hpp
    room_connection.cpp
    room_connection.hpp
    shared_road.cpp
    shared_road.hpp
    state_relay.cpp
    state_relay.hpp
    wire.hpp)
target_include_directories(lcd_net PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_net PUBLIC lcd_content PRIVATE ICU::uc)
