cmake_minimum_required(VERSION 3.22.1)
project(instance_test)

# NDK 自带的 native_app_glue（处理 Android 事件循环）
add_library(native_app_glue STATIC
    ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c
)
target_include_directories(native_app_glue PUBLIC
    ${ANDROID_NDK}/sources/android/native_app_glue
)

# 系统库
find_library(vulkan-lib vulkan)
find_library(log-lib    log)
find_library(android-lib android)

add_library(instance_test SHARED
    main.cpp
    VulkanContext.cpp
    InstanceRenderer.cpp
)

target_include_directories(instance_test PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${ANDROID_NDK}/sources/android/native_app_glue
)

target_link_libraries(instance_test
    -Wl,--whole-archive native_app_glue -Wl,--no-whole-archive
    ${vulkan-lib}
    ${log-lib}
    ${android-lib}
)
