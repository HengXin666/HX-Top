# hxcore: everything the CLI and the GUI share; QtCore (plus DBus/Network where a module needs them), never Gui or Quick
configure_file(version.h.in ${CMAKE_CURRENT_BINARY_DIR}/hx_version.h @ONLY)

add_library(hxcore STATIC
    analysis.cpp analysis.h
    cli.cpp cli.h
    cli_procs.cpp
    collector.cpp collector.h
    desktop.cpp desktop.h
    commands.cpp
    devices/devices.cpp devices/devices.h
    devices/gpu.cpp
    devices/io.cpp
    devices/pci.cpp
    devices/sysfs.cpp devices/sysfs.h
    format.cpp format.h
    health.cpp health.h
    history/cli.cpp
    history/history.h
    history/recorder.cpp history/recorder.h
    history/sample.cpp
    history/store.cpp
    history/timer.cpp history/timer.h
    json.cpp json.h
    kill.cpp kill.h
    machine.cpp machine.h
    names.cpp names.h
    origin.cpp origin.h
    paths.cpp paths.h
    ports.cpp ports.h
    problems.cpp problems.h
    procs_model.cpp procs_model.h
    procfs.cpp procfs.h
    rules.cpp rules.h
    run.cpp run.h
    shares.cpp shares.h
    talkers.cpp talkers.h
    update.cpp update.h
    update_cli.cpp
    views.cpp views.h
    storage/clean.cpp storage/clean.h
    storage/cli.cpp
    storage/mounts.cpp storage/mounts.h
    storage/rules.cpp storage/rules.h
    storage/scan.cpp storage/scan.h
    storage/selection.cpp storage/selection.h
    storage/suggest.cpp storage/suggest.h
    storage/tree.cpp
    storage_health/storage_health.cpp storage_health/storage_health.h
    storage_health/udisks_source.cpp storage_health/smartctl_source.cpp
    storage_health/cli.cpp storage_health/cli.h
    disk_map/disk_map.h disk_map/scan.cpp disk_map/layout.cpp
    netchain/analyze.cpp netchain/analyze.h
    netchain/cli.cpp netchain/cli.h
    netchain/json.cpp netchain/json.h
    netchain/proxyapi.cpp netchain/proxyapi.h
    netchain/routing.cpp netchain/routing.h
    netchain/trace.h netchain/trace_internal.h netchain/trace_links.cpp netchain/trace_paths.cpp
    netchain/json_snapshot.cpp
    netchain/netlink.cpp netchain/netlink.h
    netchain/nics.cpp netchain/nics.h
    netchain/procmap.cpp netchain/procmap.h
    netchain/warnings.cpp
    netchain/sampler.cpp netchain/sampler.h
    netchain/topology.cpp netchain/topology.h netchain/topology_layout.cpp netchain/topology_json.cpp
    netchain/types.h
)
target_include_directories(hxcore PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(hxcore PUBLIC Qt6::Core Qt6::DBus Qt6::Network ${CMAKE_DL_LIBS})
target_compile_options(hxcore PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
