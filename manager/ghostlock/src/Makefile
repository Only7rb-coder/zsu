API ?= 35

# Auto-detect NDK (override via NDK_ROOT / ANDROID_NDK_HOME or python3 build.py)
ifeq ($(OS),Windows_NT)
  NDK_ROOT ?= $(subst \,/,$(firstword $(wildcard \
    $(subst \,/,$(ANDROID_NDK_HOME)) \
    $(subst \,/,$(ANDROID_NDK_ROOT)) \
    $(subst \,/,$(LOCALAPPDATA))/Android/Sdk/ndk/* \
    $(subst \,/,$(ANDROID_HOME))/ndk/*)))
  override NDK_ROOT := $(subst \,/,$(NDK_ROOT))
  PREBUILT := windows-x86_64
  NDK_CC := $(NDK_ROOT)/toolchains/llvm/prebuilt/$(PREBUILT)/bin/aarch64-linux-android$(API)-clang.cmd
  NDK_CXX := $(NDK_ROOT)/toolchains/llvm/prebuilt/$(PREBUILT)/bin/aarch64-linux-android$(API)-clang++.cmd
else
  NDK_ROOT ?= $(or $(ANDROID_NDK_HOME),$(ANDROID_NDK_ROOT))
  UNAME_S := $(shell uname -s)
  PREBUILT := $(if $(filter Darwin,$(UNAME_S)),darwin-x86_64,linux-x86_64)
  NDK_CC := $(NDK_ROOT)/toolchains/llvm/prebuilt/$(PREBUILT)/bin/aarch64-linux-android$(API)-clang
  NDK_CXX := $(NDK_ROOT)/toolchains/llvm/prebuilt/$(PREBUILT)/bin/aarch64-linux-android$(API)-clang++
endif

CXX_SRCS := \
  core/main.cpp \
  core/attack/ops.cpp \
  core/profile/entry.cpp \
  core/platform/fs.cpp \
  core/platform/io.cpp \
  core/platform/selinux.cpp \
  core/platform/proc.cpp \
  core/platform/marker_gate.cpp \
  core/memory/address_space.cpp \
  core/memory/heap_context.cpp \
  core/race/pi_race.cpp \
  core/route/route_controller.cpp \
  core/route/route_middleware.cpp \
  core/race/threads.cpp \
  core/route/tcp_zerocopy_route.cpp \
  core/route/select_stack_route.cpp \
  core/route/multicast_waiter_route.cpp \
  core/memory/payload_builder.cpp \
  core/session/runtime_config.cpp \
  core/session/root_preflight.cpp \
  core/profile/binary.cpp \
  core/support/bytes.cpp \
  core/support/log_flush.cpp \
  core/race/thread_ops.cpp \
  core/race/failure.cpp \
  core/attack/startup_diagnostics.cpp \
  core/memory/payload_page_pool.cpp \
  core/memory/skb_payload_builder.cpp \
  core/memory/kernel_page_preparer.cpp \
  core/session/exploit_session.cpp \
  core/session/root_child_frontend.cpp \
  core/session/umh_forward_frontend.cpp \
  core/session/umh_gate_service.cpp \
  core/session/backend/cve_2026_43499_backend.cpp \
  core/session/backend/cve_2026_145930_backend.cpp \
  core/session/backend/cve_2026_145930/ktls_page_cache_writer.cpp \
  core/session/backend/cve_2026_145930/ktls_platform_linux.cpp \
  core/session/backend/cve_2026_145930/crash_dump_bridge.cpp \
  core/session/backend/cve_2026_145930/crash_dump_runner_linux.cpp \
  core/session/backend/cve_2026_145930/patch_transaction.cpp \
  core/session/backend/cve_2026_145930/elf64_aarch64.cpp \
  core/session/backend/cve_2026_145930/module_image_patcher.cpp \
  core/session/backend/cve_2026_145930/init_payload_builder.cpp \
  core/session/backend/cve_2026_145930/hook_planner.cpp \
  core/session/backend/cve_2026_145930/umh_gate.cpp \
  core/session/backend/cve_2026_145930/init_payload_linked_adapter.cpp \
  core/session/backend/cve_2026_145930/dirtywrap_procedure.cpp \
  core/session/handoff_probe.cpp \
  core/session/victim_process.cpp \
  core/session/victim_context.cpp \
  core/support/native_resource.cpp \
  core/support/run_state.cpp

ASM_SRCS := \
  core/session/backend/cve_2026_145930/payloads/init_hook_aarch64.S

# Generated output stays in the repository-root build/ directory; this Makefile
# lives in userspace/ and is expected to run from there (`make -C userspace ...`).
BUILD_ROOT ?= ../build
NATIVE_BUILD_DIR := $(BUILD_ROOT)/native
OBJS := $(patsubst %.cpp,$(NATIVE_BUILD_DIR)/%.o,$(CXX_SRCS)) \
  $(patsubst %.S,$(NATIVE_BUILD_DIR)/%.o,$(ASM_SRCS))

# Native interface and target headers (up to 4 levels deep) trigger a rebuild.
HDRS := $(wildcard core/*.h core/*.hpp core/*/*.h core/*/*.hpp core/*/*/*.h core/*/*/*.hpp core/*/*/*/*.h core/*/*/*/*.hpp)

# Device offsets are selected at runtime from uname -r.
TARGET_CONFIG ?= kernel/target.h

CXXFLAGS := -O2 -flto -Wall -Wextra -Wconversion -Wsign-conversion \
  -Wno-unused-parameter -Wno-sign-compare -Wno-unused-function \
  -Icore -DTARGET_CONFIG_H=\"$(TARGET_CONFIG)\" -std=c++23 -fno-rtti
LDFLAGS := -fPIE -pie -pthread -flto -static-libstdc++

HOST_CXX ?= c++
HOST_CXXFLAGS := -std=c++23 -fno-rtti -Wall -Wextra -Wconversion -Wsign-conversion
# The size-stripping link flag is spelled differently per linker: Darwin's ld
# uses -dead_strip, while GNU ld on a Linux host rejects it and needs
# --gc-sections instead. Keep each spelling in its own variable so the commas
# inside the flags are not parsed as $(if ...) argument separators.
HOST_LD_GC_DARWIN := -Wl,-dead_strip
HOST_LD_GC_ELF := -Wl,--gc-sections
HOST_LD_GC := $(if $(filter Darwin,$(shell uname -s)),$(HOST_LD_GC_DARWIN),$(HOST_LD_GC_ELF))
HOST_BUILD_DIR := $(BUILD_ROOT)/host-test

# Every generated artifact stays under build/ so nothing lands in the repo root.
GHOSTLOCK_BIN := $(NATIVE_BUILD_DIR)/ghostlock

.PHONY: all ghostlock clean

all: ghostlock

ghostlock: $(GHOSTLOCK_BIN)

$(GHOSTLOCK_BIN): $(OBJS) Makefile
	@echo "Using NDK C++ compiler/linker: $(NDK_CXX)"
	@echo "Target config: $(TARGET_CONFIG)"
	@mkdir -p $(dir $@)
	$(NDK_CXX) $(OBJS) $(LDFLAGS) -o $@

$(NATIVE_BUILD_DIR)/%.o: %.cpp $(HDRS)
	@mkdir -p $(dir $@)
	$(NDK_CXX) $(CXXFLAGS) -c $< -o $@

$(NATIVE_BUILD_DIR)/%.o: %.S Makefile
	@mkdir -p $(dir $@)
	$(NDK_CC) -c $< -o $@

.PHONY: target-constants-test native-resource-test native-host-tests host-attack-dataflow-test lint-tidy

target-constants-test: $(HOST_BUILD_DIR)/target_constants_test
	$(HOST_BUILD_DIR)/target_constants_test

native-resource-test: $(HOST_BUILD_DIR)/native_resource_test
	$(HOST_BUILD_DIR)/native_resource_test

NATIVE_HOST_TESTS := \
  profile_test payload_builder_test heap_context_test route_status_test \
  route_catalog_test component_catalog_test backend_contract_test route_policy_test \
  route_lifecycle_test runtime_time_test \
  kernelsnitch_scan_bounds_test route_controller_test pi_race_test \
  tcp_zerocopy_route_test select_stack_route_test \
  target_constants_test native_resource_test \
  profile_binary_test futex_hash_test number_parse_test \
  runtime_paths_test handoff_probe_test victim_context_test \
  run_state_test address_space_test ktls_page_cache_writer_test \
  patch_transaction_test elf64_aarch64_test crash_dump_bridge_test \
  module_image_patcher_test init_payload_builder_test hook_planner_test \
  umh_gate_test dirtywrap_procedure_test path_test range_bytes_test \
  fs_io_test poll_test selinux_test proc_test marker_gate_test session_layout_test

native-host-tests: $(addprefix $(HOST_BUILD_DIR)/,$(NATIVE_HOST_TESTS))
	@status=0; for test in $^; do $$test || status=1; done; exit $$status

# Host tests must rebuild whenever any production header changes.
$(addprefix $(HOST_BUILD_DIR)/,$(NATIVE_HOST_TESTS)): $(HDRS)

# Host attack data-flow harness: the real backend/frontend compiled unmodified,
# with the side-effecting primitives replaced by scriptable host stubs. The
# shadow include path makes the backend resolve the host attack/ops.hpp.
HOST_ATTACK_DATAFLOW_SOURCES := \
  core/tests/host/backend_dataflow_test.cpp \
  core/tests/host/host_attack_script.cpp \
  core/tests/host/attack_stub.cpp \
  core/tests/host/support_stub.cpp \
  core/tests/host/route_stub.cpp \
  core/tests/host/victim_stub.cpp \
  core/tests/host/handoff_stub.cpp \
  core/tests/host/glue_stub.cpp \
  core/session/backend/cve_2026_43499_backend.cpp \
  core/session/root_child_frontend.cpp \
  core/session/exploit_session.cpp \
  core/session/runtime_config.cpp \
  core/session/root_preflight.cpp \
  core/memory/heap_context.cpp \
  core/memory/address_space.cpp \
  core/race/pi_race.cpp \
  core/support/native_resource.cpp \
  core/support/run_state.cpp

HOST_ATTACK_DATAFLOW_INCLUDES := -Icore/tests/host/include -Icore/tests/host -Icore \
  -DTARGET_CONFIG_H=\"$(TARGET_CONFIG)\"

host-attack-dataflow-test: $(HOST_BUILD_DIR)/host_attack_dataflow_test
	$(HOST_BUILD_DIR)/host_attack_dataflow_test

$(HOST_BUILD_DIR)/host_attack_dataflow_test: $(HOST_ATTACK_DATAFLOW_SOURCES) $(HDRS)
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) $(HOST_ATTACK_DATAFLOW_INCLUDES) \
	  $(HOST_ATTACK_DATAFLOW_SOURCES) -pthread -o $@

# CPP14 selected clang-tidy subset; the check list and its reviewed
# exclusions live in .clang-tidy. Requires the NDK so the Android and
# libc++ headers resolve.
lint-tidy:
	@test -n "$(NDK_ROOT)" || { echo "NDK_ROOT is not set"; exit 1; }
	@status=0; for f in $(CXX_SRCS); do \
	  $(NDK_ROOT)/toolchains/llvm/prebuilt/$(PREBUILT)/bin/clang-tidy "$$f" \
	    --warnings-as-errors='*' -- \
	    -std=c++23 -fno-rtti -Icore \
	    --target=aarch64-linux-android$(API) \
	    --sysroot=$(NDK_ROOT)/toolchains/llvm/prebuilt/$(PREBUILT)/sysroot \
	    -DTARGET_CONFIG_H=\"$(TARGET_CONFIG)\" || status=1; \
	done; exit $$status

$(HOST_BUILD_DIR)/target_constants_test: core/tests/target_constants_test.cpp core/kernel/target.h core/kernel/target_constants.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/target_constants_test.cpp -o $@

$(HOST_BUILD_DIR)/native_resource_test: core/tests/native_resource_test.cpp core/support/native_resource.cpp core/support/native_resource.hpp core/support/native_result.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore core/tests/native_resource_test.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/run_state_test: core/tests/run_state_test.cpp core/support/run_state.cpp core/support/run_state.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/run_state_test.cpp core/support/run_state.cpp -o $@

$(HOST_BUILD_DIR)/address_space_test: core/tests/address_space_test.cpp core/memory/address_space.cpp core/memory/address_space.h core/profile/model.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/address_space_test.cpp core/memory/address_space.cpp -o $@

$(HOST_BUILD_DIR)/ktls_page_cache_writer_test: core/tests/ktls_page_cache_writer_test.cpp \
  core/tests/ktls_platform_fake.cpp \
  core/tests/ktls_platform_fake.hpp \
  core/session/backend/cve_2026_145930/ktls_page_cache_writer.cpp \
  core/session/backend/cve_2026_145930/ktls_page_cache_writer.hpp \
  core/session/backend/cve_2026_145930/page_access.hpp \
  core/session/backend/cve_2026_145930/ktls_platform.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/ktls_page_cache_writer_test.cpp core/tests/ktls_platform_fake.cpp core/session/backend/cve_2026_145930/ktls_page_cache_writer.cpp -o $@

$(HOST_BUILD_DIR)/patch_transaction_test: core/tests/patch_transaction_test.cpp \
  core/tests/ktls_platform_fake.cpp \
  core/tests/ktls_platform_fake.hpp \
  core/session/backend/cve_2026_145930/patch_transaction.cpp \
  core/session/backend/cve_2026_145930/patch_transaction.hpp \
  core/session/backend/cve_2026_145930/ktls_page_cache_writer.cpp \
  core/session/backend/cve_2026_145930/ktls_page_cache_writer.hpp \
  core/session/backend/cve_2026_145930/page_access.hpp \
  core/session/backend/cve_2026_145930/ktls_platform.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/patch_transaction_test.cpp core/tests/ktls_platform_fake.cpp core/session/backend/cve_2026_145930/ktls_page_cache_writer.cpp core/session/backend/cve_2026_145930/patch_transaction.cpp -o $@

$(HOST_BUILD_DIR)/crash_dump_bridge_test: core/tests/crash_dump_bridge_test.cpp \
  core/tests/ktls_platform_fake.cpp \
  core/tests/ktls_platform_fake.hpp \
  core/session/backend/cve_2026_145930/crash_dump_bridge.cpp \
  core/session/backend/cve_2026_145930/crash_dump_bridge.hpp \
  core/session/backend/cve_2026_145930/crash_dump_runner.hpp \
  core/session/backend/cve_2026_145930/ktls_page_cache_writer.cpp \
  core/session/backend/cve_2026_145930/ktls_page_cache_writer.hpp \
  core/session/backend/cve_2026_145930/patch_transaction.cpp \
  core/session/backend/cve_2026_145930/patch_transaction.hpp \
  core/session/backend/cve_2026_145930/page_access.hpp \
  core/session/backend/cve_2026_145930/ktls_platform.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/crash_dump_bridge_test.cpp core/tests/ktls_platform_fake.cpp core/session/backend/cve_2026_145930/crash_dump_bridge.cpp core/session/backend/cve_2026_145930/ktls_page_cache_writer.cpp core/session/backend/cve_2026_145930/patch_transaction.cpp -o $@

$(HOST_BUILD_DIR)/elf64_aarch64_test: core/tests/elf64_aarch64_test.cpp \
  core/tests/ktls_platform_fake.cpp \
  core/tests/ktls_platform_fake.hpp \
  core/session/backend/cve_2026_145930/elf64_aarch64.cpp \
  core/session/backend/cve_2026_145930/elf64_aarch64.hpp \
  core/session/backend/cve_2026_145930/ktls_platform.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/elf64_aarch64_test.cpp core/tests/ktls_platform_fake.cpp core/session/backend/cve_2026_145930/elf64_aarch64.cpp -o $@

$(HOST_BUILD_DIR)/module_image_patcher_test: core/tests/module_image_patcher_test.cpp \
  core/session/backend/cve_2026_145930/module_image_patcher.cpp \
  core/session/backend/cve_2026_145930/module_image_patcher.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/module_image_patcher_test.cpp core/session/backend/cve_2026_145930/module_image_patcher.cpp -o $@

$(HOST_BUILD_DIR)/init_payload_builder_test: core/tests/init_payload_builder_test.cpp \
  core/tests/ktls_platform_fake.cpp \
  core/tests/ktls_platform_fake.hpp \
  core/session/backend/cve_2026_145930/init_payload_builder.cpp \
  core/session/backend/cve_2026_145930/init_payload_builder.hpp \
  core/session/backend/cve_2026_145930/init_payload_linked_adapter.hpp \
  core/session/backend/cve_2026_145930/elf64_aarch64.cpp \
  core/session/backend/cve_2026_145930/elf64_aarch64.hpp \
  core/session/backend/cve_2026_145930/ktls_platform.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/init_payload_builder_test.cpp core/tests/ktls_platform_fake.cpp core/session/backend/cve_2026_145930/init_payload_builder.cpp core/session/backend/cve_2026_145930/elf64_aarch64.cpp -o $@

$(HOST_BUILD_DIR)/hook_planner_test: core/tests/hook_planner_test.cpp \
  core/tests/ktls_platform_fake.cpp \
  core/tests/ktls_platform_fake.hpp \
  core/session/backend/cve_2026_145930/hook_planner.cpp \
  core/session/backend/cve_2026_145930/hook_planner.hpp \
  core/session/backend/cve_2026_145930/elf64_aarch64.cpp \
  core/session/backend/cve_2026_145930/elf64_aarch64.hpp \
  core/session/backend/cve_2026_145930/ktls_platform.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/hook_planner_test.cpp core/tests/ktls_platform_fake.cpp core/session/backend/cve_2026_145930/hook_planner.cpp core/session/backend/cve_2026_145930/elf64_aarch64.cpp -o $@

$(HOST_BUILD_DIR)/umh_gate_test: core/tests/umh_gate_test.cpp \
  core/session/backend/cve_2026_145930/umh_gate.cpp \
  core/session/backend/cve_2026_145930/umh_gate.hpp \
  core/platform/marker_gate.cpp core/platform/marker_gate.hpp \
  core/platform/fs.cpp core/platform/fs.hpp \
  core/platform/io.cpp core/platform/io.hpp \
  core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore core/tests/umh_gate_test.cpp core/session/backend/cve_2026_145930/umh_gate.cpp core/platform/marker_gate.cpp core/platform/fs.cpp core/platform/io.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/marker_gate_test: core/tests/marker_gate_test.cpp \
  core/platform/marker_gate.cpp core/platform/marker_gate.hpp \
  core/platform/fs.cpp core/platform/fs.hpp \
  core/platform/io.cpp core/platform/io.hpp \
  core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore core/tests/marker_gate_test.cpp core/platform/marker_gate.cpp core/platform/fs.cpp core/platform/io.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/session_layout_test: core/tests/session_layout_test.cpp core/session/exploit_session.hpp core/platform/marker_gate.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/dirtywrap_procedure_test: core/tests/dirtywrap_procedure_test.cpp \
  core/session/backend/cve_2026_145930/dirtywrap_procedure.hpp \
  core/session/backend/cve_2026_145930/crash_dump_bridge.hpp \
  core/session/backend/cve_2026_145930/module_image_patcher.hpp \
  core/session/stage_types.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/fs_io_test: core/tests/fs_io_test.cpp core/platform/fs.cpp core/platform/fs.hpp core/platform/io.cpp core/platform/io.hpp core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/fs_io_test.cpp core/platform/fs.cpp core/platform/io.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/poll_test: core/tests/poll_test.cpp core/platform/poll.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore $< -o $@

$(HOST_BUILD_DIR)/selinux_test: core/tests/selinux_test.cpp core/platform/selinux.cpp core/platform/selinux.hpp core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/selinux_test.cpp core/platform/selinux.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/proc_test: core/tests/proc_test.cpp core/platform/proc.cpp core/platform/proc.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/proc_test.cpp core/platform/proc.cpp -o $@

$(HOST_BUILD_DIR)/path_test: core/tests/path_test.cpp core/support/path.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/range_bytes_test: core/tests/range_bytes_test.cpp core/support/range.hpp core/support/bytes.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/route_status_test: core/tests/route_status_test.cpp core/route/route_status.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/runtime_time_test: core/tests/runtime_time_test.cpp core/support/time.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/backend_contract_test: core/tests/backend_contract_test.cpp \
  core/route/backend_contract.hpp core/route/backend_policy.hpp core/route/component_catalog.hpp \
  core/route/route_policy.hpp core/route/frontend_contract.hpp core/session/stage_types.hpp \
  core/session/backend/cve_2026_43499_backend.hpp core/session/backend/cve_2026_64560_backend.hpp \
  core/session/backend/cve_2026_145930_backend.hpp \
  core/session/backend/cve_2026_145930/dirtywrap_procedure.hpp \
  core/session/exploit_session.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/backend_contract_test.cpp -o $@

$(HOST_BUILD_DIR)/route_catalog_test: core/tests/route_catalog_test.cpp core/profile/model.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/route_catalog_test.cpp -o $@

$(HOST_BUILD_DIR)/component_catalog_test: core/tests/component_catalog_test.cpp core/route/component_catalog.hpp core/profile/model.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/component_catalog_test.cpp -o $@

$(HOST_BUILD_DIR)/route_policy_test: core/tests/route_policy_test.cpp core/route/route_policy.hpp core/route/route_status.h core/profile/model.h core/memory/payload_builder.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -ffunction-sections -fdata-sections $(HOST_LD_GC) -Icore core/tests/route_policy_test.cpp -o $@

$(HOST_BUILD_DIR)/route_lifecycle_test: core/tests/route_lifecycle_test.cpp core/route/route_lifecycle.hpp core/route/route_status.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/route_lifecycle_test.cpp -o $@

$(HOST_BUILD_DIR)/profile_test: core/tests/profile_test.cpp core/profile/model.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/profile_binary_test: core/tests/profile_binary_test.cpp core/profile/binary.cpp core/profile/binary.h core/profile/model.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/profile_binary_test.cpp core/profile/binary.cpp -o $@

$(HOST_BUILD_DIR)/payload_builder_test: core/tests/payload_builder_test.cpp core/memory/payload_builder.cpp core/memory/payload_builder.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/payload_builder_test.cpp core/memory/payload_builder.cpp -o $@

$(HOST_BUILD_DIR)/heap_context_test: core/tests/heap_context_test.cpp core/memory/heap_context.cpp core/memory/heap_context.h core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/heap_context_test.cpp core/memory/heap_context.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/kernelsnitch_scan_bounds_test: core/tests/kernelsnitch_scan_bounds_test.cpp core/kernelsnitch/scan_bounds.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/route_controller_test: core/tests/route_controller_test.cpp core/route/route_controller.cpp core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -ffunction-sections -fdata-sections $(HOST_LD_GC) -pthread -Icore core/tests/route_controller_test.cpp core/route/route_controller.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/pi_race_test: core/tests/pi_race_test.cpp core/race/pi_race.cpp core/race/pi_race.h core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore core/tests/pi_race_test.cpp core/race/pi_race.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/tcp_zerocopy_route_test: core/tests/tcp_zerocopy_route_test.cpp core/route/tcp_zerocopy_route.cpp core/route/tcp_zerocopy_route.h core/race/pi_race.cpp core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore core/tests/tcp_zerocopy_route_test.cpp core/route/tcp_zerocopy_route.cpp core/race/pi_race.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/select_stack_route_test: core/tests/select_stack_route_test.cpp core/route/select_stack_route.cpp core/route/select_stack_route.h core/race/pi_race.cpp core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore core/tests/select_stack_route_test.cpp core/route/select_stack_route.cpp core/race/pi_race.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/futex_hash_test: core/tests/futex_hash_test.cpp core/kernelsnitch/futex_hash.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/number_parse_test: core/tests/number_parse_test.cpp core/kernelsnitch/number_parse.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/runtime_paths_test: core/tests/runtime_paths_test.cpp core/session/runtime_paths.h
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore $< -o $@

$(HOST_BUILD_DIR)/handoff_probe_test: core/tests/handoff_probe_test.cpp core/session/handoff_probe.cpp core/session/handoff_probe.hpp core/platform/selinux.cpp core/platform/selinux.hpp core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -Icore core/tests/handoff_probe_test.cpp core/session/handoff_probe.cpp core/platform/selinux.cpp core/support/native_resource.cpp -o $@

$(HOST_BUILD_DIR)/victim_context_test: core/tests/victim_context_test.cpp core/session/victim_context.cpp core/session/victim_context.hpp core/support/native_resource.cpp core/support/native_resource.hpp
	@mkdir -p $(HOST_BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) -pthread -Icore core/tests/victim_context_test.cpp core/session/victim_context.cpp core/support/native_resource.cpp -o $@

clean:
	rm -rf $(NATIVE_BUILD_DIR) $(HOST_BUILD_DIR)
