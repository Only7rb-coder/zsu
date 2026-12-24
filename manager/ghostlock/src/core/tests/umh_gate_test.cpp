/* Host tests for the standalone dirtywrap UMH filesystem gate. Uses real
 * temporary directories under the host temp root; never executes the Android
 * forwarder script (only inspects its exact bytes and modes). */

#include "session/backend/cve_2026_145930/umh_gate.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace lsprivilege::session::backend::dirtywrap;
namespace fs = std::filesystem;

namespace {
    fs::path make_temp_root(std::string_view label) {
        std::error_code ec;
        const fs::path base = fs::temp_directory_path(ec);
        assert(!ec);
        const auto stamp =
                std::chrono::steady_clock::now().time_since_epoch().count();
        for (std::uint32_t attempt = 0; attempt < 1000; ++attempt) {
            std::string name = "lsprivilege-umh-gate-";
            name += label;
            name += "-";
            name += std::to_string(stamp);
            name += "-";
            name += std::to_string(attempt);
            const fs::path candidate = base / name;
            if (fs::create_directory(candidate, ec)) return candidate;
            assert(!ec);
        }
        assert(false);
        return {};
    }

    class TempRoot final {
    public:
        explicit TempRoot(std::string_view label)
            : path_(make_temp_root(label)) {
        }

        ~TempRoot() {
            std::error_code ec;
            fs::remove_all(path_, ec);
        }

        TempRoot(const TempRoot &) = delete;

        TempRoot &operator=(const TempRoot &) = delete;

        [[nodiscard]] const fs::path &path() const { return path_; }

    private:
        fs::path path_;
    };

    std::string read_text(const fs::path &path) {
        std::ifstream input(path, std::ios::binary);
        assert(input.good());
        return std::string(std::istreambuf_iterator<char>(input),
                           std::istreambuf_iterator<char>());
    }

    void write_text(const fs::path &path, std::string_view content) {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        assert(output.good());
        output.write(content.data(),
                     static_cast<std::streamsize>(content.size()));
        assert(output.good());
    }

    std::string gate_name(std::uint64_t token) {
        constexpr char kHex[] = "0123456789abcdef";
        std::string out = ".dirtywrap-gate-";
        for (int shift = 60; shift >= 0; shift -= 4) {
            const auto index = static_cast<std::size_t>(
                    (token >> static_cast<unsigned>(shift)) & 0xFU);
            out.push_back(kHex[index]);
        }
        return out;
    }

    std::string mutex_name(std::uint64_t token) {
        return gate_name(token) + ".init-once";
    }

    std::set<std::string> directory_entries(const fs::path &dir) {
        std::set<std::string> names;
        for (const auto &entry : fs::directory_iterator(dir)) {
            names.insert(entry.path().filename().string());
        }
        return names;
    }

    std::string expected_forwarder_script() {
        return "#!/system/bin/sh\n"
               "ROOT_SCRIPT=\"$1\"\n"
               "GATE_DIR=\"$2\"\n"
               "if [ -z \"$ROOT_SCRIPT\" ] || [ -z \"$GATE_DIR\" ]; then\n"
               "    exit 1\n"
               "fi\n"
               "READY=\"$GATE_DIR/ready\"\n"
               "GO=\"$GATE_DIR/go\"\n"
               "CANCEL=\"$GATE_DIR/cancel\"\n"
               "DISPATCHED=\"$GATE_DIR/dispatched\"\n"
               ": > \"$READY\" || exit 2\n"
               "ATTEMPTS=600\n"
               "while [ \"$ATTEMPTS\" -gt 0 ]; do\n"
               "    if [ -e \"$GO\" ]; then\n"
               "        break\n"
               "    fi\n"
               "    sleep 0.05\n"
               "    ATTEMPTS=\"$((ATTEMPTS - 1))\"\n"
               "done\n"
               "if [ ! -e \"$GO\" ]; then\n"
               "    exit 3\n"
               "fi\n"
               "if [ -e \"$CANCEL\" ]; then\n"
               "    exit 0\n"
               "fi\n"
               ": > \"$DISPATCHED\" || exit 4\n"
               "exec /system/bin/sh \"$ROOT_SCRIPT\"\n";
    }

    void test_default_gate_errors() {
        UmhGate gate;
        assert(!gate.setup_complete());
        assert(gate.gate_dir().empty());
        assert(gate.entry_path().empty());
        assert(gate.ready_path().empty());
        assert(gate.go_path().empty());
        assert(gate.cancel_path().empty());
        assert(gate.dispatched_path().empty());
        assert(gate.auxiliary_path().empty());
        assert(gate.wait_ready(0) == UmhGateError::NotSetup);
        assert(gate.wait_dispatched(0) == UmhGateError::NotSetup);
        assert(gate.signal_go() == UmhGateError::NotSetup);
        assert(gate.cancel() == UmhGateError::NotSetup);
        assert(gate.cleanup() == UmhGateError::NotSetup);
    }

    void test_setup_tokens_and_stale_collision() {
        TempRoot root("collision");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        const std::string stale_name = gate_name(1);
        assert(stale_name == ".dirtywrap-gate-0000000000000001");
        const fs::path stale = home / stale_name;
        fs::create_directory(stale);
        write_text(stale / "forwarder.sh", "stale-script\n");
        write_text(stale / "stale.txt", "keep-stale\n");

        const std::array<std::uint64_t, 2> tokens{1ULL, 0xabcdefULL};
        auto gate_result = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), tokens);
        assert(gate_result.has_value());
        UmhGate &gate = *gate_result;

        const std::string expected_gate =
                home.string() + "/" + gate_name(0xabcdefULL);
        const std::string expected_mutex =
                mutex_base.string() + "/" + mutex_name(0xabcdefULL);
        assert(gate.gate_dir() == expected_gate);
        assert(gate.setup_complete());
        assert(gate.entry_path() ==
               expected_gate + "/forwarder.sh");
        assert(gate.ready_path() == expected_gate + "/ready");
        assert(gate.go_path() == expected_gate + "/go");
        assert(gate.cancel_path() == expected_gate + "/cancel");
        assert(gate.dispatched_path() == expected_gate + "/dispatched");
        assert(gate.auxiliary_path() == expected_mutex);
        assert(fs::exists(gate.entry_path()));
        assert(!fs::exists(gate.ready_path()));
        assert(!fs::exists(gate.go_path()));
        assert(!fs::exists(gate.cancel_path()));
        assert(!fs::exists(gate.dispatched_path()));
        assert(!fs::exists(gate.auxiliary_path()));
        assert(read_text(gate.entry_path()) ==
               expected_forwarder_script());

        assert(read_text(stale / "forwarder.sh") == "stale-script\n");
        assert(read_text(stale / "stale.txt") == "keep-stale\n");
        assert(!fs::exists(stale / "go"));
        write_text(gate.auxiliary_path(), "");
        assert(fs::exists(gate.auxiliary_path()));
        assert(gate.cleanup() == UmhGateError::Ok);
        assert(!fs::exists(expected_gate));
        assert(!fs::exists(expected_mutex));
        assert(fs::exists(stale / "forwarder.sh"));
        assert(read_text(stale / "stale.txt") == "keep-stale\n");

        const std::array<std::uint64_t, 1> second_token{2ULL};
        auto trailing = setup_dirtywrap_umh_gate_with_tokens(
                home.string() + "///", mutex_base.string() + "///",
                second_token);
        assert(trailing.has_value());
        assert(trailing->gate_dir() ==
               home.string() + "/" + gate_name(2));
        assert(trailing->auxiliary_path() ==
               mutex_base.string() + "/" + mutex_name(2));
        write_text(trailing->auxiliary_path(), "");
        assert(trailing->cleanup() == UmhGateError::Ok);
        assert(!fs::exists(home / gate_name(2)));
        assert(!fs::exists(trailing->auxiliary_path()));
    }

    void test_setup_exhaustion_and_attempt_cap() {
        TempRoot root("exhaust");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        const fs::path stale = home / gate_name(3);
        fs::create_directory(stale);
        write_text(stale / "sentinel.txt", "stale-keep\n");

        const std::array<std::uint64_t, 1> colliding{3ULL};
        auto exhausted = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), colliding);
        assert(!exhausted.has_value());
        assert(exhausted.error() == UmhGateError::SetupTokenExhausted);
        assert(read_text(stale / "sentinel.txt") == "stale-keep\n");

        auto empty = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(),
                std::span<const std::uint64_t>{});
        assert(!empty.has_value());
        assert(empty.error() == UmhGateError::SetupTokenExhausted);

        std::vector<std::uint64_t> many;
        many.reserve(kUmhGateMaxSetupAttempts + 1);
        for (std::uint64_t index = 0;
             index < kUmhGateMaxSetupAttempts; ++index) {
            many.push_back(1000ULL + index);
            const fs::path occupied = home / gate_name(1000ULL + index);
            fs::create_directory(occupied);
            write_text(occupied / "stale.txt", "occupied\n");
        }
        many.push_back(9999ULL);
        auto capped = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), many);
        assert(!capped.has_value());
        assert(capped.error() == UmhGateError::SetupTokenExhausted);
        assert(!fs::exists(home / gate_name(9999ULL)));
    }

    void test_script_contents_and_modes() {
        TempRoot root("script");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        const std::array<std::uint64_t, 1> tokens{5ULL};
        auto gate_result = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), tokens);
        assert(gate_result.has_value());
        UmhGate &gate = *gate_result;

        const std::string script = read_text(gate.entry_path());
        const std::string expected = expected_forwarder_script();
        assert(script == expected);
        assert(script.rfind("#!/system/bin/sh\n", 0) == 0);
        assert(script.find("eval") == std::string::npos);
        assert(script.find('`') == std::string::npos);
        assert(script.find("sh -c") == std::string::npos);
        assert(script.find("ROOT_SCRIPT=\"$1\"") != std::string::npos);
        assert(script.find("GATE_DIR=\"$2\"") != std::string::npos);
        assert(script.find(": > \"$READY\"") != std::string::npos);
        assert(script.find("sleep 0.05") != std::string::npos);

        std::size_t system_bin_sh = 0;
        std::size_t search = 0;
        while ((search = script.find("/system/bin/sh", search)) !=
               std::string::npos) {
            ++system_bin_sh;
            search += 13;
        }
        assert(system_bin_sh == 2);
        assert(script.find("/data/") == std::string::npos);

        std::size_t substitution = 0;
        while ((substitution = script.find("$(", substitution)) !=
               std::string::npos) {
            assert(script.compare(substitution, 3, "$((") == 0);
            substitution += 3;
        }
        const std::size_t ready_pos = script.find(": > \"$READY\"");
        const std::size_t loop_pos = script.find("while [ \"$ATTEMPTS\"");
        const std::size_t go_pos = script.find("if [ -e \"$GO\" ]");
        const std::size_t cancel_pos = script.find("if [ -e \"$CANCEL\" ]");
        const std::size_t dispatched_pos =
                script.find(": > \"$DISPATCHED\" || exit 4");
        const std::size_t exec_pos =
                script.find("exec /system/bin/sh \"$ROOT_SCRIPT\"");
        assert(ready_pos != std::string::npos);
        assert(loop_pos != std::string::npos);
        assert(go_pos != std::string::npos);
        assert(cancel_pos != std::string::npos);
        assert(dispatched_pos != std::string::npos);
        assert(exec_pos != std::string::npos);
        assert(ready_pos < loop_pos);
        assert(loop_pos < go_pos);
        assert(go_pos < cancel_pos);
        assert(cancel_pos < dispatched_pos);
        assert(dispatched_pos < exec_pos);

#ifndef _WIN32
        struct stat dir_info{};
        assert(::stat(gate.gate_dir().c_str(), &dir_info) == 0);
        assert(S_ISDIR(dir_info.st_mode));
        assert((dir_info.st_mode & static_cast<mode_t>(0777)) ==
               static_cast<mode_t>(0700));
        struct stat script_info{};
        assert(::stat(gate.entry_path().c_str(), &script_info) == 0);
        assert(S_ISREG(script_info.st_mode));
        assert((script_info.st_mode & static_cast<mode_t>(0777)) ==
               static_cast<mode_t>(0700));
#endif

        assert(gate.cleanup() == UmhGateError::Ok);
        assert(!fs::exists(gate.gate_dir()));
    }

    void test_wait_ready_timeout_and_success() {
        TempRoot root("wait");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        const std::array<std::uint64_t, 1> tokens{6ULL};
        auto gate_result = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), tokens);
        assert(gate_result.has_value());
        UmhGate &gate = *gate_result;

        assert(gate.wait_ready(0) == UmhGateError::WaitTimedOut);
        const auto start = std::chrono::steady_clock::now();
        assert(gate.wait_ready(35) == UmhGateError::WaitTimedOut);
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start);
        assert(elapsed.count() >= 25);
        assert(!fs::exists(gate.ready_path()));

        write_text(gate.ready_path(), "");
        assert(gate.wait_ready(0) == UmhGateError::Ok);
        assert(gate.wait_ready(100) == UmhGateError::Ok);
        assert(gate.cleanup() == UmhGateError::Ok);
        assert(!fs::exists(gate.gate_dir()));
    }

    void test_wait_dispatched_timeout_and_success() {
        TempRoot root("wait-dispatched");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        const std::array<std::uint64_t, 1> tokens{11ULL};
        auto gate_result = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), tokens);
        assert(gate_result.has_value());
        UmhGate &gate = *gate_result;

        assert(gate.wait_dispatched(0) == UmhGateError::WaitTimedOut);
        const auto start = std::chrono::steady_clock::now();
        assert(gate.wait_dispatched(35) == UmhGateError::WaitTimedOut);
        const auto elapsed =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start);
        assert(elapsed.count() >= 25);
        assert(!fs::exists(gate.dispatched_path()));
        assert(gate.wait_ready(0) == UmhGateError::WaitTimedOut);

        write_text(gate.dispatched_path(), "");
        assert(gate.wait_dispatched(0) == UmhGateError::Ok);
        assert(gate.wait_dispatched(100) == UmhGateError::Ok);
        assert(gate.cleanup() == UmhGateError::Ok);
        assert(!fs::exists(gate.gate_dir()));
        assert(gate.cleanup() == UmhGateError::Ok);
    }

    void test_signal_go_idempotent() {
        TempRoot root("go");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        const std::array<std::uint64_t, 1> tokens{7ULL};
        auto gate_result = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), tokens);
        assert(gate_result.has_value());
        UmhGate &gate = *gate_result;
        const fs::path gate_dir(gate.gate_dir());

        assert(gate.signal_go() == UmhGateError::Ok);
        assert(fs::exists(gate.go_path()));
        assert(fs::file_size(gate.go_path()) == 0);
        assert(!fs::exists(gate.ready_path()));
        assert(!fs::exists(gate.cancel_path()));
        assert(gate.signal_go() == UmhGateError::Ok);
        assert(fs::exists(gate.go_path()));
        assert(directory_entries(gate_dir) ==
               (std::set<std::string>{"forwarder.sh", "go"}));
        assert(gate.cleanup() == UmhGateError::Ok);
    }

    void test_cancel_before_go_releases_without_root_execution() {
        TempRoot root("cancel");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        const std::array<std::uint64_t, 1> tokens{8ULL};
        auto gate_result = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), tokens);
        assert(gate_result.has_value());
        UmhGate &gate = *gate_result;
        const fs::path gate_dir(gate.gate_dir());

        assert(gate.cancel() == UmhGateError::Ok);
        assert(fs::exists(gate.cancel_path()));
        assert(fs::exists(gate.go_path()));
        assert(!fs::exists(gate.ready_path()));
        assert(directory_entries(gate_dir) ==
               (std::set<std::string>{"cancel", "forwarder.sh", "go"}));
        assert(read_text(gate.entry_path()) ==
               expected_forwarder_script());
        assert(gate.cancel() == UmhGateError::Ok);
        assert(directory_entries(gate_dir) ==
               (std::set<std::string>{"cancel", "forwarder.sh", "go"}));
        assert(gate.cleanup() == UmhGateError::Ok);
        assert(!fs::exists(gate_dir));
    }

    void test_cleanup_scope_idempotence_and_destructor() {
        TempRoot root("cleanup");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);
        write_text(home / "sentinel.txt", "keep-sentinel\n");
        write_text(home / "sibling.txt", "keep-sibling\n");
        write_text(mutex_base / "sentinel.txt", "keep-mutex-sentinel\n");

        const std::array<std::uint64_t, 1> tokens{9ULL};
        auto gate_result = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), mutex_base.string(), tokens);
        assert(gate_result.has_value());
        UmhGate &gate = *gate_result;
        const fs::path gate_dir(gate.gate_dir());
        const fs::path mutex_path(gate.auxiliary_path());

        write_text(gate_dir / "ready", "");
        assert(gate.signal_go() == UmhGateError::Ok);
        assert(gate.cancel() == UmhGateError::Ok);
        write_text(gate_dir / "dispatched", "");
        write_text(gate_dir / "foreign.txt", "foreign-keep\n");
        write_text(mutex_path, "");

        assert(gate.cleanup() == UmhGateError::CleanupFailed);
        assert(fs::exists(gate_dir));
        assert(read_text(gate_dir / "foreign.txt") == "foreign-keep\n");
        assert(!fs::exists(gate_dir / "ready"));
        assert(!fs::exists(gate_dir / "go"));
        assert(!fs::exists(gate_dir / "cancel"));
        assert(!fs::exists(gate_dir / "dispatched"));
        assert(!fs::exists(gate_dir / "forwarder.sh"));
        assert(!fs::exists(mutex_path));
        assert(read_text(home / "sentinel.txt") == "keep-sentinel\n");
        assert(read_text(home / "sibling.txt") == "keep-sibling\n");
        assert(read_text(mutex_base / "sentinel.txt") ==
               "keep-mutex-sentinel\n");

        fs::remove(gate_dir / "foreign.txt");
        assert(gate.cleanup() == UmhGateError::Ok);
        assert(!fs::exists(gate_dir));
        assert(!fs::exists(mutex_path));
        assert(gate.cleanup() == UmhGateError::Ok);
        assert(read_text(home / "sentinel.txt") == "keep-sentinel\n");
        assert(read_text(home / "sibling.txt") == "keep-sibling\n");
        assert(read_text(mutex_base / "sentinel.txt") ==
               "keep-mutex-sentinel\n");

        std::string retained_gate_dir;
        std::string retained_mutex_path;
        {
            const std::array<std::uint64_t, 1> retained_tokens{10ULL};
            auto retained = setup_dirtywrap_umh_gate_with_tokens(
                    home.string(), mutex_base.string(), retained_tokens);
            assert(retained.has_value());
            retained_gate_dir = retained->gate_dir();
            retained_mutex_path = retained->auxiliary_path();
            write_text(retained_mutex_path, "");
            assert(retained->signal_go() == UmhGateError::Ok);
        }
        assert(fs::exists(retained_gate_dir));
        assert(fs::exists(fs::path(retained_gate_dir) / "forwarder.sh"));
        assert(fs::exists(fs::path(retained_gate_dir) / "go"));
        assert(fs::exists(retained_mutex_path));
        assert(read_text(home / "sentinel.txt") == "keep-sentinel\n");

        std::error_code ec;
        fs::remove_all(retained_gate_dir, ec);
        assert(!ec);
        fs::remove(retained_mutex_path, ec);
        assert(!ec);
        assert(read_text(home / "sentinel.txt") == "keep-sentinel\n");
        assert(read_text(home / "sibling.txt") == "keep-sibling\n");
        assert(read_text(mutex_base / "sentinel.txt") ==
               "keep-mutex-sentinel\n");
    }

    void test_path_length_and_invalid_home() {
        TempRoot root("paths");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);
        const std::array<std::uint64_t, 1> tokens{0x11ULL};

        auto empty_home =
                setup_dirtywrap_umh_gate_with_tokens("", mutex_base.string(), tokens);
        assert(!empty_home.has_value());
        assert(empty_home.error() == UmhGateError::InvalidDirectoryBase);

        std::string with_nul = home.string();
        with_nul.push_back('\0');
        with_nul += "tail";
        const std::string_view nul_view(with_nul.data(), with_nul.size());
        auto nul_home =
                setup_dirtywrap_umh_gate_with_tokens(nul_view, mutex_base.string(),
                                           tokens);
        assert(!nul_home.has_value());
        assert(nul_home.error() == UmhGateError::InvalidDirectoryBase);

        auto empty_mutex =
                setup_dirtywrap_umh_gate_with_tokens(home.string(), "", tokens);
        assert(!empty_mutex.has_value());
        assert(empty_mutex.error() == UmhGateError::InvalidAuxiliaryBase);

        std::string nul_mutex = mutex_base.string();
        nul_mutex.push_back('\0');
        nul_mutex += "tail";
        const std::string_view nul_mutex_view(nul_mutex.data(),
                                              nul_mutex.size());
        auto bad_mutex = setup_dirtywrap_umh_gate_with_tokens(
                home.string(), nul_mutex_view, tokens);
        assert(!bad_mutex.has_value());
        assert(bad_mutex.error() == UmhGateError::InvalidAuxiliaryBase);

        const auto before = directory_entries(root.path());
        std::string home_210 = root.path().string();
        while (home_210.size() < 210) home_210.push_back('a');
        assert(home_210.size() == 210);
        auto too_long = setup_dirtywrap_umh_gate_with_tokens(
                home_210, mutex_base.string(), tokens);
        assert(!too_long.has_value());
        assert(too_long.error() == UmhGateError::PathTooLong);
        assert(directory_entries(root.path()) == before);

        std::string home_209 = root.path().string();
        while (home_209.size() < 209) home_209.push_back('a');
        assert(home_209.size() == 209);
        auto boundary = setup_dirtywrap_umh_gate_with_tokens(
                home_209, mutex_base.string(), tokens);
        assert(!boundary.has_value());
        assert(boundary.error() == UmhGateError::SetupDirectoryFailed);
        assert(directory_entries(root.path()) == before);
    }

    void test_production_setup_random_tokens() {
        TempRoot root("random");
        const fs::path home = root.path() / "home";
        const fs::path mutex_base = root.path() / "mutex";
        fs::create_directories(home);
        fs::create_directories(mutex_base);

        auto first = setup_dirtywrap_umh_gate(home.string(), mutex_base.string());
        auto second = setup_dirtywrap_umh_gate(home.string(), mutex_base.string());
        assert(first.has_value());
        assert(second.has_value());
        assert(first->gate_dir() != second->gate_dir());
        assert(first->auxiliary_path() != second->auxiliary_path());
        assert(fs::path(first->auxiliary_path()).parent_path() ==
               mutex_base);
        assert(fs::path(second->auxiliary_path()).parent_path() ==
               mutex_base);
        assert(fs::exists(first->gate_dir()));
        assert(fs::exists(second->gate_dir()));
        assert(read_text(first->entry_path()) ==
               expected_forwarder_script());
        assert(read_text(second->entry_path()) ==
               expected_forwarder_script());
        write_text(first->auxiliary_path(), "");
        write_text(second->auxiliary_path(), "");
        assert(first->cleanup() == UmhGateError::Ok);
        assert(second->cleanup() == UmhGateError::Ok);
        assert(!fs::exists(first->gate_dir()));
        assert(!fs::exists(second->gate_dir()));
        assert(!fs::exists(first->auxiliary_path()));
        assert(!fs::exists(second->auxiliary_path()));
    }
} // namespace

int main() {
    test_default_gate_errors();
    test_setup_tokens_and_stale_collision();
    test_setup_exhaustion_and_attempt_cap();
    test_script_contents_and_modes();
    test_wait_ready_timeout_and_success();
    test_wait_dispatched_timeout_and_success();
    test_signal_go_idempotent();
    test_cancel_before_go_releases_without_root_execution();
    test_cleanup_scope_idempotence_and_destructor();
    test_path_length_and_invalid_home();
    test_production_setup_random_tokens();
    std::puts("umh_gate_test: ok");
    return 0;
}
