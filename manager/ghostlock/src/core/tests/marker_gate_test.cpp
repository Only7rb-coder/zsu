/* Host behavior test for the protocol-agnostic marker gate: custom naming,
 * entry-file bytes and mode, marker semantics, bounded token retries, and
 * explicit cleanup. The DirtyWrap forwarder protocol itself is covered by
 * umh_gate_test. */

#include "../platform/marker_gate.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/stat.h>
#include <vector>

using namespace lsprivilege;

namespace {
    namespace fs = std::filesystem;

    fs::path make_temp_dir() {
        const fs::path dir =
                fs::temp_directory_path() / "lsp_marker_gate_test";
        fs::remove_all(dir);
        fs::create_directories(dir);
        return dir;
    }

    std::string read_text(const std::string &path) {
        std::ifstream stream(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream),
                           std::istreambuf_iterator<char>());
    }

    void write_text(const std::string &path, const std::string &contents) {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream << contents;
    }

    platform::MarkerGateSpec make_spec(const std::string &home,
                                       const std::string &auxiliary) {
        return platform::MarkerGateSpec{
                .directory_base = home,
                .directory_prefix = ".test-gate-",
                .auxiliary_base = auxiliary,
                .auxiliary_suffix = ".once",
                .entry_filename = "run.sh",
                .entry_contents = "#!/bin/sh\nexit 0\n",
                .path_capacity = 256,
        };
    }

    void test_spec_validation(const std::string &home,
                              const std::string &auxiliary) {
        const std::array<std::uint64_t, 1> tokens{0xAB};
        auto spec = make_spec(home, auxiliary);
        spec.directory_base = "";
        assert(platform::MarkerGate::setup_with_tokens(spec, tokens).error() ==
               platform::MarkerGateError::InvalidDirectoryBase);
        spec = make_spec(home, auxiliary);
        spec.auxiliary_base = "";
        assert(platform::MarkerGate::setup_with_tokens(spec, tokens).error() ==
               platform::MarkerGateError::InvalidAuxiliaryBase);
        spec = make_spec(home, auxiliary);
        spec.path_capacity = 8;
        assert(platform::MarkerGate::setup_with_tokens(spec, tokens).error() ==
               platform::MarkerGateError::PathTooLong);
        spec = make_spec(home, auxiliary);
        assert(platform::MarkerGate::setup_with_tokens(spec, {}).error() ==
               platform::MarkerGateError::SetupTokenExhausted);
    }

    void test_lifecycle(const std::string &home,
                        const std::string &auxiliary) {
        const std::array<std::uint64_t, 1> tokens{0x0123456789ABCDEFULL};
        auto gate_result = platform::MarkerGate::setup_with_tokens(
                make_spec(home, auxiliary), tokens);
        assert(gate_result.has_value());
        platform::MarkerGate &gate = *gate_result;
        const std::string expected_dir =
                home + "/.test-gate-0123456789abcdef";
        assert(gate.gate_dir() == expected_dir);
        assert(gate.entry_path() == expected_dir + "/run.sh");
        assert(gate.auxiliary_path() ==
               auxiliary + "/.test-gate-0123456789abcdef.once");
        assert(read_text(gate.entry_path()) == "#!/bin/sh\nexit 0\n");
        struct stat entry_info {};
        assert(::stat(gate.entry_path().c_str(), &entry_info) == 0);
        assert((entry_info.st_mode & 0777) == 0700);

        assert(gate.wait_ready(0) == platform::MarkerGateError::WaitTimedOut);
        write_text(gate.ready_path(), "");
        assert(gate.wait_ready(0) == platform::MarkerGateError::Ok);
        assert(gate.wait_dispatched(0) ==
               platform::MarkerGateError::WaitTimedOut);
        write_text(gate.dispatched_path(), "");
        assert(gate.wait_dispatched(100) == platform::MarkerGateError::Ok);
        assert(gate.signal_go() == platform::MarkerGateError::Ok);
        assert(gate.signal_go() == platform::MarkerGateError::Ok);
        assert(fs::exists(gate.go_path()));

        write_text(gate.auxiliary_path(), "");
        assert(fs::exists(gate.auxiliary_path()));
        assert(gate.cleanup() == platform::MarkerGateError::Ok);
        assert(gate.cleanup() == platform::MarkerGateError::Ok);
        assert(!fs::exists(expected_dir));
        assert(!fs::exists(gate.auxiliary_path()));
    }

    void test_token_collision(const std::string &home,
                              const std::string &auxiliary) {
        const std::array<std::uint64_t, 2> tokens{0x11, 0x22};
        fs::create_directories(fs::path(home) / ".test-gate-0000000000000011");
        auto gate_result = platform::MarkerGate::setup_with_tokens(
                make_spec(home, auxiliary), tokens);
        assert(gate_result.has_value());
        assert(gate_result->gate_dir() ==
               home + "/.test-gate-0000000000000022");
        assert(gate_result->cleanup() == platform::MarkerGateError::Ok);
    }

    void test_destructor_does_not_clean(const std::string &home,
                                        const std::string &auxiliary) {
        std::string retained_dir;
        {
            const std::array<std::uint64_t, 1> tokens{0x33};
            auto gate_result = platform::MarkerGate::setup_with_tokens(
                    make_spec(home, auxiliary), tokens);
            assert(gate_result.has_value());
            retained_dir = gate_result->gate_dir();
        }
        assert(fs::exists(retained_dir));
        fs::remove_all(retained_dir);
    }

    void test_foreign_file_blocks_rmdir(const std::string &home,
                                        const std::string &auxiliary) {
        const std::array<std::uint64_t, 1> tokens{0x44};
        auto gate_result = platform::MarkerGate::setup_with_tokens(
                make_spec(home, auxiliary), tokens);
        assert(gate_result.has_value());
        platform::MarkerGate &gate = *gate_result;
        const std::string foreign = gate.gate_dir() + "/foreign";
        write_text(foreign, "x");
        assert(gate.cleanup() == platform::MarkerGateError::CleanupFailed);
        fs::remove(foreign);
        assert(gate.cleanup() == platform::MarkerGateError::Ok);
    }
} // namespace

int32_t main(void) {
    const fs::path home_path = make_temp_dir() / "home";
    const fs::path auxiliary_path = home_path.parent_path() / "aux";
    fs::create_directories(home_path);
    fs::create_directories(auxiliary_path);
    const std::string home = home_path.string();
    const std::string auxiliary = auxiliary_path.string();

    platform::MarkerGate unset;
    assert(unset.wait_ready(0) == platform::MarkerGateError::NotSetup);
    assert(unset.signal_go() == platform::MarkerGateError::NotSetup);
    assert(unset.cancel() == platform::MarkerGateError::NotSetup);
    assert(unset.cleanup() == platform::MarkerGateError::NotSetup);
    assert(unset.entry_path().empty() && unset.auxiliary_path().empty());

    test_spec_validation(home, auxiliary);
    test_lifecycle(home, auxiliary);
    test_token_collision(home, auxiliary);
    test_destructor_does_not_clean(home, auxiliary);
    test_foreign_file_blocks_rmdir(home, auxiliary);

    fs::remove_all(home_path.parent_path());
    std::puts("marker_gate_test: ok");
    return 0;
}
