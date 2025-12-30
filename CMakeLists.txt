cmake_minimum_required(VERSION 3.20)

project(GK2AImages)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

add_compile_options(-fsanitize=address,undefined)
add_link_options(-fsanitize=address,undefined)

FetchContent_Declare(
	libssh
	GIT_REPOSITORY https://github.com/canonical/libssh.git
	GIT_TAG		   libssh-0.11.1
)

FetchContent_MakeAvailable(libssh)

FetchContent_Declare(
	spdlog
	GIT_REPOSITORY https://github.com/gabime/spdlog.git
	GIT_TAG		   v1.16.0
)

FetchContent_MakeAvailable(spdlog)

FetchContent_Declare(
	fmt
	GIT_REPOSITORY https://github.com/fmtlib/fmt.git
	GIT_TAG		   12.1.0
)

FetchContent_MakeAvailable(fmt)

add_executable(GK2AImages 
    main.cpp
	remote_connection.cpp
	gk2a_vid_gen.cpp
)

target_link_libraries(GK2AImages
    ssh::ssh
	fmt::fmt
    spdlog::spdlog
)