cmake_minimum_required(VERSION 3.22)
project(instance_test_pc)

set(CMAKE_CXX_STANDARD 17)

find_package(Vulkan REQUIRED)

add_executable(instance_test WIN32
    src/main.cpp
    src/VulkanContext.cpp
    src/InstanceRenderer.cpp
)

target_include_directories(instance_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${Vulkan_INCLUDE_DIRS}
)

target_link_libraries(instance_test
    ${Vulkan_LIBRARIES}
)

# MSVC：使用 UTF-8 编译，消除中文注释的 C4819 警告
if (MSVC)
    target_compile_options(instance_test PRIVATE /utf-8)
endif()

# 自动编译 GLSL → SPIR-V（每次 build 时更新 .spv）
set(SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(GLSLC Vulkan::glslc)

set(SHADERS
    ${SHADER_DIR}/instance.vert
    ${SHADER_DIR}/instance_ssbo.vert
    ${SHADER_DIR}/instance_tex.vert
    ${SHADER_DIR}/instance.frag
)

foreach(SHADER ${SHADERS})
    get_filename_component(SHADER_NAME ${SHADER} NAME)
    set(SPV_OUTPUT ${SHADER_DIR}/${SHADER_NAME}.spv)
    add_custom_command(
        OUTPUT  ${SPV_OUTPUT}
        COMMAND ${GLSLC} ${SHADER} -o ${SPV_OUTPUT}
        DEPENDS ${SHADER}
        COMMENT "Compiling ${SHADER_NAME} -> ${SHADER_NAME}.spv"
    )
    list(APPEND SPV_OUTPUTS ${SPV_OUTPUT})
endforeach()

add_custom_target(compile_shaders DEPENDS ${SPV_OUTPUTS})
add_dependencies(instance_test compile_shaders)

# 把 shaders 目录拷贝到输出目录旁（含编译好的 .spv）
add_custom_command(TARGET instance_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:instance_test>/shaders"
    COMMENT "Copying shaders to output directory"
)
