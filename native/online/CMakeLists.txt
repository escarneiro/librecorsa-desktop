# online: the network that net/ asks for, by libdatachannel: WebRTC and WebSocket
#
# Built here, at a fixed version, though distributions have it: openSUSE's is made to use libnice, not its own libjuice,
# and then a program ends now and then as somebody leaves (0.25.0 with libnice 0.1.24: a callback taken away while it is
# used). LCD_SYSTEM_DATACHANNEL takes the system's all the same
option(LCD_SYSTEM_DATACHANNEL "The system's libdatachannel, which must have been built with libjuice" OFF)
if(LCD_SYSTEM_DATACHANNEL)
    find_package(LibDataChannel REQUIRED CONFIG GLOBAL)
else()
    include(FetchContent)
    foreach(off NO_MEDIA NO_EXAMPLES NO_TESTS)
        set(${off} ON CACHE INTERNAL "")
    endforeach()
    set(BUILD_SHARED_LIBS OFF)
    set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
    # 0.25.1
    FetchContent_Declare(libdatachannel
        GIT_REPOSITORY https://github.com/paullouisageneau/libdatachannel.git
        GIT_TAG a4baabcb729bad013abf4770aa0863d17a014f4e
        GIT_SUBMODULES deps/libjuice deps/usrsctp deps/plog
        EXCLUDE_FROM_ALL SYSTEM)
    FetchContent_MakeAvailable(libdatachannel)
    if(MINGW)
        # It is told to go without Windows' min and max, and uses them
        target_compile_options(usrsctp PRIVATE -UNOMINMAX)
    endif()
    # Built into the program, so their licences go with it (packaging/)
    set(LCD_ONLINE_LICENCES ${libdatachannel_SOURCE_DIR} PARENT_SCOPE)
endif()

add_library(lcd_online STATIC
    rtc_wire.cpp
    rtc_wire.hpp)
target_include_directories(lcd_online PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(lcd_online PUBLIC lcd_net PRIVATE LibDataChannel::LibDataChannel)
