cmake_minimum_required(VERSION 3.10)
project(sylar)

# 启用详细的 Makefile 输出
set(CMAKE_VERBOSE_MAKEFILE ON)
set(P ${PROJECT_SOURCE_DIR})
option(SYLAR_BUILD_USER_EXAMPLES "Build user extension examples" ON)

set(SYLAR_LOCAL_DEPS_ROOT "${PROJECT_SOURCE_DIR}/build/deps/root")
if(EXISTS "${SYLAR_LOCAL_DEPS_ROOT}/usr/include")
    include_directories(SYSTEM "${SYLAR_LOCAL_DEPS_ROOT}/usr/include")
    list(APPEND CMAKE_PREFIX_PATH "${SYLAR_LOCAL_DEPS_ROOT}/usr")
    link_directories("${SYLAR_LOCAL_DEPS_ROOT}/usr/lib/x86_64-linux-gnu")
endif()

if(NOT DEFINED CMAKE_BUILD_PARALLEL_LEVEL)
    include(ProcessorCount)
    ProcessorCount(NUM_PROCESSORS)
    if(NUM_PROCESSORS GREATER 1)
        set(CMAKE_BUILD_PARALLEL_LEVEL ${NUM_PROCESSORS} CACHE STRING "Number of parallel build jobs" FORCE)
    endif()
endif()
# 设置 C++ 编译标志（保持你的原始配置，添加必要的标准支持）
set(CMAKE_CXX_FLAGS "$ENV{CXXFLAGS} -rdynamic -O0 -ggdb -std=c++20   -Werror -Wall -Wno-deprecated  -Wno-unused-function")

# 定义库的源文件列表
set(LIB_SRC
    sylar/log.cc

    sylar/util.cc
    sylar/thread.cc
    sylar/nocopyable.cc
    sylar/singleton.cc
    sylar/comment.cc 
    sylar/config.cc   
    sylar/sylar.cc
    sylar/fiber.cc
    sylar/macro.cc
    sylar/scheduler.cc
    sylar/iomanager.cc
    sylar/timer.cc
    sylar/hook.cc
    sylar/fd_manager.cc
    sylar/myendian.cc
    sylar/address.cc
    sylar/socket.cc
    sylar/bytearray.cc
    sylar/tcp_server.cc
    sylar/stream.cc
    sylar/socket_stream.cc
    sylar/uri.cc
    sylar/http/http_parser.cc
    sylar/http/http.cc
    sylar/http/http-parser/http_parser.c
    sylar/http/http_server.cc
    sylar/http/http_session.cc
    sylar/http/servlet.cc
    sylar/http/http_connection.cc
    sylar/env.cc
    sylar/daemon.cc
    sylar/db/db.cc
    sylar/db/sqlite.cc
    sylar/orm/orm.cc
    sylar/netservice/netservice.cc
    sylar/rpc/rpc.cc
    sylar/security/security.cc
    sylar/audit/audit.cc
    sylar/metrics/metrics.cc
    sylar/admin/admin.cc
    sylar/governance/governance.cc
    sylar/db/pool.cc
)

if(EXISTS "${PROJECT_SOURCE_DIR}/sylar/arena.cc")
    list(APPEND LIB_SRC sylar/arena.cc)
endif()

# 包含项目头文件目录
include_directories(${P}/sylar)

find_package(yaml-cpp QUIET)
if(TARGET yaml-cpp::yaml-cpp)
    set(SYLAR_YAML_CPP_TARGET yaml-cpp::yaml-cpp)
else()
    find_library(SYLAR_YAML_CPP_TARGET yaml-cpp
        PATHS
            "${SYLAR_LOCAL_DEPS_ROOT}/usr/lib/x86_64-linux-gnu"
            /usr/local/lib64
            /usr/local/lib
            /usr/lib64
            /usr/lib)
    if(NOT SYLAR_YAML_CPP_TARGET)
        message(FATAL_ERROR "yaml-cpp library not found")
    endif()
endif()
# 构建共享库（sylar 库）
add_library(sylar SHARED ${LIB_SRC})
# 关键：sylar 库依赖 yaml-cpp 和 pthread，链接对应库
target_link_libraries(sylar ${SYLAR_YAML_CPP_TARGET} pthread dl stdc++)
# #构建 test_config 测试程序
add_executable(test_config tests/test_config.cc)
add_dependencies(test_config sylar)
target_link_libraries(test_config sylar)


add_executable(test_log tests/test_log.cc)
add_dependencies(test_log sylar)
target_link_libraries(test_log sylar)

add_executable(test_new_scheduler tests/test_new_scheduler.cc)
add_dependencies(test_new_scheduler sylar)
target_link_libraries(test_new_scheduler sylar)

add_executable(test_fiber3 tests/test_fiber3.cc)
add_dependencies(test_fiber3 sylar)
target_link_libraries(test_fiber3 sylar)

add_executable(test_fiber4 tests/test_fiber4.cc)
add_dependencies(test_fiber4 sylar)
target_link_libraries(test_fiber4 sylar)

add_executable(test_fiber5 tests/test_fiber5.cc)
add_dependencies(test_fiber5 sylar)
target_link_libraries(test_fiber5 sylar)


add_executable(test_fiber6 tests/test_fiber6.cc)
add_dependencies(test_fiber6 sylar)
target_link_libraries(test_fiber6 sylar)

add_executable(test_fiber7 tests/test_fiber7.cc)
add_dependencies(test_fiber7 sylar)
target_link_libraries(test_fiber7 sylar)

add_executable(test_fiber_state tests/test_fiber_state.cc)
add_dependencies(test_fiber_state sylar)
target_link_libraries(test_fiber_state sylar)
# 构建 test_thread 测试程序（与 test_config.cc 同目录）
add_executable(test_thread tests/test_thread.cc)
add_dependencies(test_thread sylar)
target_link_libraries(test_thread sylar)

add_executable(test_scheduler tests/test_scheduler.cc)
add_dependencies(test_scheduler sylar)
target_link_libraries(test_scheduler sylar)

add_executable(test_scheduler2 tests/test_scheduler2.cc)
add_dependencies(test_scheduler2 sylar)
target_link_libraries(test_scheduler2 sylar)

add_executable(test_iomanager tests/test_iomanager.cc)
add_dependencies(test_iomanager sylar)
target_link_libraries(test_iomanager sylar)


add_executable(test_hook tests/test_hook.cc)
add_dependencies(test_hook sylar)
target_link_libraries(test_hook sylar)

add_executable(test_hook_extended tests/test_hook_extended.cc)
add_dependencies(test_hook_extended sylar)
target_link_libraries(test_hook_extended sylar)


add_executable(test_address tests/test_address.cc)
add_dependencies(test_address sylar)
target_link_libraries(test_address sylar)

add_executable(test_socket tests/test_socket.cc)
add_dependencies(test_socket sylar)
target_link_libraries(test_socket sylar)

add_executable(test_socket_with_iomanager tests/test_socket_with_iomanager.cc)
add_dependencies(test_socket_with_iomanager sylar)
target_link_libraries(test_socket_with_iomanager sylar)

add_executable(test_iomanager_socket_dual_trigger tests/test_iomanager_socket_dual_trigger.cc)
add_dependencies(test_iomanager_socket_dual_trigger sylar)
target_link_libraries(test_iomanager_socket_dual_trigger sylar)

add_executable(test_iomanager_tree_logging tests/test_iomanager_tree_logging.cc)
add_dependencies(test_iomanager_tree_logging sylar)
target_link_libraries(test_iomanager_tree_logging sylar)

add_executable(test_tcp_server tests/test_tcp_server.cc)
add_dependencies(test_tcp_server sylar)
target_link_libraries(test_tcp_server sylar)


add_executable(test_echo_server example/test_echo_server.cc)
add_dependencies(test_echo_server sylar)
target_link_libraries(test_echo_server sylar)


# add_executable(test_http_server tests/test_http_server.cc)
# add_dependencies(test_http_server sylar)
# target_link_libraries(test_http_server sylar)


add_executable(test_servlet tests/test_servlet.cc)
add_dependencies(test_servlet sylar)
target_link_libraries(test_servlet sylar)

add_executable(test_log_extended tests/test_log_extended.cc)
add_dependencies(test_log_extended sylar)
target_link_libraries(test_log_extended sylar)

add_executable(test_config_extended tests/test_config_extended.cc)
add_dependencies(test_config_extended sylar)
target_link_libraries(test_config_extended sylar)

add_executable(test_fiber_extended tests/test_fiber_extended.cc)
add_dependencies(test_fiber_extended sylar)
target_link_libraries(test_fiber_extended sylar)

add_executable(test_http_extended tests/test_http_extended.cc)
add_dependencies(test_http_extended sylar)
target_link_libraries(test_http_extended sylar)

add_executable(test_db tests/test_db.cc)
add_dependencies(test_db sylar)
target_link_libraries(test_db sylar)

add_executable(test_orm tests/test_orm.cc)
add_dependencies(test_orm sylar)
target_link_libraries(test_orm sylar)

add_executable(test_netservice tests/test_netservice.cc)
add_dependencies(test_netservice sylar)
target_link_libraries(test_netservice sylar)

add_executable(test_bytearray tests/test_bytearray.cc)
add_dependencies(test_bytearray sylar)
target_link_libraries(test_bytearray sylar)

add_executable(test_rpc tests/test_rpc.cc)
add_dependencies(test_rpc sylar)
target_link_libraries(test_rpc sylar)

add_executable(test_security tests/test_security.cc)
add_dependencies(test_security sylar)
target_link_libraries(test_security sylar)

add_executable(test_audit tests/test_audit.cc)
add_dependencies(test_audit sylar)
target_link_libraries(test_audit sylar)

add_executable(test_metrics tests/test_metrics.cc)
add_dependencies(test_metrics sylar)
target_link_libraries(test_metrics sylar)

add_executable(test_admin tests/test_admin.cc)
add_dependencies(test_admin sylar)
target_link_libraries(test_admin sylar)

add_executable(test_governance tests/test_governance.cc)
add_dependencies(test_governance sylar)
target_link_libraries(test_governance sylar)

add_executable(test_db_pool tests/test_db_pool.cc)
add_dependencies(test_db_pool sylar)
target_link_libraries(test_db_pool sylar)

set(ENTERPRISE_OPS_BACKEND_SRC
    apps/enterprise_ops_platform/backend/bootstrap/application.cc
    apps/enterprise_ops_platform/backend/controllers/controller_utils.cc
    apps/enterprise_ops_platform/backend/controllers/auth_controller.cc
    apps/enterprise_ops_platform/backend/controllers/dashboard_controller.cc
    apps/enterprise_ops_platform/backend/controllers/analytics_controller.cc
    apps/enterprise_ops_platform/backend/controllers/tenant_controller.cc
    apps/enterprise_ops_platform/backend/controllers/user_role_controller.cc
    apps/enterprise_ops_platform/backend/controllers/permission_controller.cc
    apps/enterprise_ops_platform/backend/controllers/product_controller.cc
    apps/enterprise_ops_platform/backend/controllers/inventory_controller.cc
    apps/enterprise_ops_platform/backend/controllers/order_controller.cc
    apps/enterprise_ops_platform/backend/controllers/risk_controller.cc
    apps/enterprise_ops_platform/backend/controllers/audit_controller.cc
    apps/enterprise_ops_platform/backend/controllers/report_controller.cc
    apps/enterprise_ops_platform/backend/dto/json_utils.cc
    apps/enterprise_ops_platform/backend/dto/validators.cc
    apps/enterprise_ops_platform/backend/models/entities.cc
    apps/enterprise_ops_platform/backend/repositories/enterprise_repository.cc
    apps/enterprise_ops_platform/backend/security/password_policy.cc
    apps/enterprise_ops_platform/backend/services/audit_logger.cc
    apps/enterprise_ops_platform/backend/services/analytics_service.cc
    apps/enterprise_ops_platform/backend/services/auth_service.cc
    apps/enterprise_ops_platform/backend/services/catalog_service.cc
    apps/enterprise_ops_platform/backend/services/dashboard_service.cc
    apps/enterprise_ops_platform/backend/services/report_service.cc
    apps/enterprise_ops_platform/backend/services/risk_service.cc
    apps/enterprise_ops_platform/backend/services/inventory_service.cc
    apps/enterprise_ops_platform/backend/services/order_service.cc
    apps/enterprise_ops_platform/backend/services/permission_service.cc
    apps/enterprise_ops_platform/backend/services/user_service.cc
)

add_library(enterprise_ops_backend_core STATIC ${ENTERPRISE_OPS_BACKEND_SRC})
add_dependencies(enterprise_ops_backend_core sylar)
target_link_libraries(enterprise_ops_backend_core sylar)
target_include_directories(enterprise_ops_backend_core PRIVATE
    ${PROJECT_SOURCE_DIR}/apps/enterprise_ops_platform/backend)

add_executable(enterprise_ops_backend apps/enterprise_ops_platform/backend/main.cc)
add_dependencies(enterprise_ops_backend enterprise_ops_backend_core)
target_link_libraries(enterprise_ops_backend enterprise_ops_backend_core sylar)
target_include_directories(enterprise_ops_backend PRIVATE
    ${PROJECT_SOURCE_DIR}/apps/enterprise_ops_platform/backend)

add_executable(test_enterprise_ops_app apps/enterprise_ops_platform/backend/tests/test_enterprise_ops_app.cc)
add_dependencies(test_enterprise_ops_app enterprise_ops_backend_core)
target_link_libraries(test_enterprise_ops_app enterprise_ops_backend_core sylar)
target_include_directories(test_enterprise_ops_app PRIVATE
    ${PROJECT_SOURCE_DIR}/apps/enterprise_ops_platform/backend)

add_executable(test_fiber2 tests/test_fiber2.cc)
add_dependencies(test_fiber2 sylar)
target_link_libraries(test_fiber2 sylar)

add_executable(ha_order_service example/ha_order_service.cc)
add_dependencies(ha_order_service sylar)
target_link_libraries(ha_order_service sylar)

if(SYLAR_BUILD_USER_EXAMPLES)
    add_executable(user_extension_demo user/user_extension_demo.cc)
    add_dependencies(user_extension_demo sylar)
    target_link_libraries(user_extension_demo sylar)

    add_executable(netservice_policy_demo user/netservice_policy_demo.cc)
    add_dependencies(netservice_policy_demo sylar)
    target_link_libraries(netservice_policy_demo sylar)

    add_executable(rpc_calculator_demo user/rpc_calculator_demo.cc)
    add_dependencies(rpc_calculator_demo sylar)
    target_link_libraries(rpc_calculator_demo sylar)
endif()

if(EXISTS "${PROJECT_SOURCE_DIR}/sylar/arena.cc" AND EXISTS "${PROJECT_SOURCE_DIR}/tests/test_arena.cc")
    add_executable(test_arena tests/test_arena.cc)
    add_dependencies(test_arena sylar)
    target_link_libraries(test_arena sylar)
endif()


add_library(sylar_static STATIC ${LIB_SRC})
set_target_properties(sylar_static PROPERTIES OUTPUT_NAME "sylar")
target_link_libraries(sylar_static PRIVATE ${SYLAR_YAML_CPP_TARGET} pthread)  # 静态库也需链接 pthread

# 设置输出路径
set(EXECUTABLE_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/bin)  # 可执行文件输出到 bin 目录
set(LIBRARY_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/lib)      # 库文件输出到 lib 目录




    # uint64_t GetTime()
    # {
    #     return std::chrono::system_clock::to_time_t(
    #         std::chrono::system_clock::now());
    # }
