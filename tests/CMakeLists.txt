# One Qt Test binary per core area; each runs under ctest
function(hx_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE hxcore Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

hx_test(tst_core)
hx_test(tst_procs)
hx_test(tst_storage)
hx_test(tst_storage_health)
hx_test(tst_disk_map)
hx_test(tst_netchain)
target_compile_definitions(tst_netchain PRIVATE NETCHAIN_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/netchain")
