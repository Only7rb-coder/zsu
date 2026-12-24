/* Host tests for DirtyWrap procedure config, artifact paths and fixed targets. */

#include "session/backend/cve_2026_145930/dirtywrap_procedure.hpp"

#include "session/backend/cve_2026_145930/crash_dump_bridge.hpp"
#include "session/backend/cve_2026_145930/module_image_patcher.hpp"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <type_traits>

using namespace lsprivilege::session::backend::dirtywrap;

namespace {
    struct ExpectedModule {
        std::string_view kmi;
        std::string_view filename;
        std::string_view release;
        std::uint32_t major;
        std::uint32_t minor;
        std::uint32_t android_generation;
    };

    constexpr std::array<ExpectedModule, 8> kExpectedModules{{
            {"android12-5.10", "dirtywrap-android12-5.10.ko",
             "5.10.236-android12-9-00014-gb97c62c4e7d1-ab13436420", 5, 10, 12},
            {"android13-5.10", "dirtywrap-android13-5.10.ko",
             "5.10.236-android13-8-g0123456789ab-ab12345678", 5, 10, 13},
            {"android13-5.15", "dirtywrap-android13-5.15.ko",
             "5.15.167-android13-8-00017-gb1f32b310a30-ab12826353", 5, 15, 13},
            {"android14-5.15", "dirtywrap-android14-5.15.ko",
             "5.15.180-android14-8-g0123456789ab-ab12345678", 5, 15, 14},
            {"android14-6.1", "dirtywrap-android14-6.1.ko",
             "6.1.145-android14-11-g09f1c0074ad7-ab14226177", 6, 1, 14},
            {"android15-6.6", "dirtywrap-android15-6.6.ko",
             "6.6.144-android15-8-g93e223c276e7-abogki500782043-4k",
             6, 6, 15},
            {"android16-6.12", "dirtywrap-android16-6.12.ko",
             "6.12.38-android16-5-g1d46253471dd-ab15048002-4k", 6, 12, 16},
            {"android17-6.18", "dirtywrap-android17-6.18.ko",
             "6.18.42-android17-8-g0123456789ab-ab12345678", 6, 18, 17},
    }};

    constexpr std::array<std::string_view, 15> kMalformedReleases{
            "",
            "android15-6.6",
            "6.6",
            "6-android15-8-g000000000000",
            ".6.1-android15-8-g000000000000",
            "6..1-android15-8-g000000000000",
            "6.6foo-android15-8-g000000000000",
            "4294967296.6-android15-8-g000000000000",
            "6.4294967296-android15-8-g000000000000",
            "6.6.1-notagki",
            "6.6.1-xandroid15-8-g000000000000",
            "6.6.1-android-8-g000000000000",
            "6.6.1-android15",
            "6.6.1-android15x-8-g000000000000",
            "6.6.118-dirtywrap-test",
    };

    constexpr std::array<std::string_view, 6> kUnknownReleases{
            "5.4.200-android11-8-g000000000000",
            "5.15.180-android12-8-g000000000000",
            "6.1.100-android13-8-g000000000000",
            "6.6.144-android14-8-g000000000000",
            "6.12.38-android15-8-g000000000000",
            "6.18.42-android18-8-g000000000000",
    };

    constexpr std::array<std::string_view, 3> kExpectedVendorTargets{
            "/vendor/lib64/libstagefright_aidl_bufferpool2.so",
            "/vendor/lib64/libbinderdebug.so",
            "/vendor/lib64/libstagefrighthw.so",
    };

    constexpr std::array<DirtyWrapHookCandidate, 2>
            kExpectedHookCandidates{{
                    {"/system/lib64/libc++.so",
                     "_ZNSt3__113basic_ostreamIcNS_11char_traitsIcEEE6sentryC1ERS3_"},
                    {"/system/lib64/libbase.so",
                     "_ZN7android4base10LogMessageD1Ev"},
            }};

    using ProcedureRunFn = decltype(&DirtyWrapProcedure::run);
    static_assert(std::is_same_v<
                  ProcedureRunFn,
                  lsprivilege::session::StageResult (*)(
                          lsprivilege::session::ExploitSession &,
                          const lsprivilege::profile::kernel_offsets &,
                          const char *, bool, const DirtyWrapConfig &)>);

    void test_kmi_catalog_and_release_selection() {
        static_assert(kDirtyWrapModuleCatalog.size() ==
                      kExpectedModules.size());
        for (std::size_t index = 0; index < kExpectedModules.size();
             ++index) {
            const ExpectedModule &expected = kExpectedModules[index];
            const DirtyWrapModule &entry = kDirtyWrapModuleCatalog[index];
            assert(entry.kmi == expected.kmi);
            assert(entry.filename == expected.filename);

            const auto filename =
                    module_filename_for_release(expected.release);
            assert(filename.has_value());
            assert(*filename == expected.filename);
            assert(filename->size() < kModulePathCapacity);

            const auto kmi =
                    dirtywrap_kmi_from_release(expected.release);
            assert(kmi.has_value());
            assert(*kmi == expected.kmi);
            assert(dirtywrap_kmi_from_release(expected.kmi).error() ==
                   DirtyWrapKmiError::MalformedRelease);

            /* SUBLEVEL is not part of KMI selection: any patch level maps. */
            const std::string major = std::to_string(expected.major);
            const std::string minor = std::to_string(expected.minor);
            const std::string gen =
                    std::to_string(expected.android_generation);
            const std::string low_release =
                    major + "." + minor + ".0-android" + gen +
                    "-8-g000000000000";
            const std::string high_release =
                    major + "." + minor + ".99999-android" + gen +
                    "-99-gffffffffffff-ab99999999";
            const std::string no_patch_release =
                    major + "." + minor + "-android" + gen +
                    "-8-g000000000000";
            for (const std::string &release :
                 {low_release, high_release, no_patch_release}) {
                const auto selected = module_filename_for_release(release);
                assert(selected.has_value());
                assert(*selected == expected.filename);
            }
        }
    }

    void test_malformed_and_unknown_releases() {
        for (const std::string_view release : kMalformedReleases) {
            const auto kmi = dirtywrap_kmi_from_release(release);
            assert(!kmi.has_value());
            assert(kmi.error() == DirtyWrapKmiError::MalformedRelease);
            const auto filename = module_filename_for_release(release);
            assert(!filename.has_value());
            assert(filename.error() == DirtyWrapKmiError::MalformedRelease);
        }

        for (const std::string_view release : kUnknownReleases) {
            const auto kmi = dirtywrap_kmi_from_release(release);
            assert(kmi.has_value());
            const auto filename = module_filename_for_release(release);
            assert(!filename.has_value());
            assert(filename.error() == DirtyWrapKmiError::UnknownKmi);
        }
    }

    void test_config_validation() {
        const DirtyWrapConfig config{1500, 2000};
        assert(validate_dirtywrap_config(config) == DirtyWrapConfigError::Ok);

        DirtyWrapConfig bad_trigger = config;
        bad_trigger.trigger_timeout_ms = 0;
        assert(validate_dirtywrap_config(bad_trigger) ==
               DirtyWrapConfigError::TriggerTimeoutZero);

        DirtyWrapConfig bad_helper = config;
        bad_helper.helper_timeout_ms = 0;
        assert(validate_dirtywrap_config(bad_helper) ==
               DirtyWrapConfigError::HelperTimeoutZero);

        DirtyWrapConfig defaults{};
        assert(defaults.trigger_timeout_ms == 0);
        assert(defaults.helper_timeout_ms == 0);
        assert(validate_dirtywrap_config(defaults) ==
               DirtyWrapConfigError::TriggerTimeoutZero);
    }

    void test_fixed_constants() {
        assert(kDirtyWrapHelperFilename == "dirtywrap-crash-dump-helper");
        assert(kDirtyWrapCrashDumpPath ==
               "/apex/com.android.runtime/bin/crash_dump64");
        assert(kDirtyWrapInitMutexBasePath ==
               "/data/misc/perfetto-traces");
        assert(kDirtyWrapHelperMaxBytes == 1024U * 1024U);
        assert(kDirtyWrapModuleMaxBytes == 64U * 1024U * 1024U);
        assert(kDirtyWrapTriggerParentWaitMs > 0);

        assert(kDirtyWrapVendorTargets == kExpectedVendorTargets);
        for (const std::string_view target : kDirtyWrapVendorTargets) {
            assert(dirtywrap_validate_path(target,
                                           kModulePathCapacity) ==
                   DirtyWrapPathError::Ok);
        }
    }

    void test_hook_candidate_order() {
        static_assert(kDirtyWrapHookCandidates.size() ==
                      kExpectedHookCandidates.size());
        for (std::size_t index = 0;
             index < kExpectedHookCandidates.size(); ++index) {
            const DirtyWrapHookCandidate &expected =
                    kExpectedHookCandidates[index];
            const DirtyWrapHookCandidate &actual =
                    kDirtyWrapHookCandidates[index];
            assert(actual.path == expected.path);
            assert(actual.symbol == expected.symbol);
            assert(!actual.path.empty());
            assert(!actual.symbol.empty());
            assert(actual.path.find('\0') == std::string_view::npos);
            assert(actual.symbol.find('\0') == std::string_view::npos);
        }
        assert(kDirtyWrapHookCandidates[0].path ==
               "/system/lib64/libc++.so");
        assert(kDirtyWrapHookCandidates[0].symbol ==
               "_ZNSt3__113basic_ostreamIcNS_11char_traitsIcEEE6sentryC1ERS3_");
        assert(kDirtyWrapHookCandidates[1].path ==
               "/system/lib64/libbase.so");
        assert(kDirtyWrapHookCandidates[1].symbol ==
               "_ZN7android4base10LogMessageD1Ev");
    }

    void test_path_validation() {
        assert(dirtywrap_validate_path("", 16) == DirtyWrapPathError::Empty);
        assert(dirtywrap_validate_path("abc", 0) ==
               DirtyWrapPathError::TooLong);
        assert(dirtywrap_validate_path("abc", 4) == DirtyWrapPathError::Ok);
        assert(dirtywrap_validate_path("abc", 3) ==
               DirtyWrapPathError::TooLong);

        const std::string with_nul("ab\0c", 4);
        assert(dirtywrap_validate_path(with_nul, 16) ==
               DirtyWrapPathError::EmbeddedNul);
    }

    void test_artifact_paths() {
        const auto helper = dirtywrap_artifact_path(
                "/data/local/tmp", kDirtyWrapHelperFilename,
                CrashDumpBridge::kMaxPathLength);
        assert(helper.has_value());
        assert(*helper ==
               "/data/local/tmp/dirtywrap-crash-dump-helper");

        const auto module = dirtywrap_artifact_path(
                "/data/local/tmp/", "dirtywrap-android15-6.6.ko",
                CrashDumpBridge::kMaxPathLength);
        assert(module.has_value());
        assert(*module == "/data/local/tmp/dirtywrap-android15-6.6.ko");

        const auto root = dirtywrap_artifact_path("/", "helper", 16);
        assert(root.has_value());
        assert(*root == "/helper");

        assert(!dirtywrap_artifact_path("", "helper", 16).has_value());
        assert(dirtywrap_artifact_path("", "helper", 16).error() ==
               DirtyWrapPathError::Empty);
        assert(!dirtywrap_artifact_path("/tmp", "", 16).has_value());
        assert(dirtywrap_artifact_path("/tmp", "", 16).error() ==
               DirtyWrapPathError::Empty);

        const std::string nul_home("a\0b", 3);
        assert(dirtywrap_artifact_path(nul_home, "helper", 16).error() ==
               DirtyWrapPathError::EmbeddedNul);
        const std::string nul_name("a\0b", 3);
        assert(dirtywrap_artifact_path("/tmp", nul_name, 16).error() ==
               DirtyWrapPathError::EmbeddedNul);

        /* "/x" + "/" + "y" = 4 bytes, requires capacity 5 for the NUL. */
        assert(dirtywrap_artifact_path("/x", "y", 5).has_value());
        assert(dirtywrap_artifact_path("/x", "y", 5).value() == "/x/y");
        assert(dirtywrap_artifact_path("/x", "y", 4).error() ==
               DirtyWrapPathError::TooLong);
        assert(dirtywrap_artifact_path("/x", "y", 0).error() ==
               DirtyWrapPathError::TooLong);

        const std::string long_home(4095, 'a');
        const auto too_long = dirtywrap_artifact_path(
                long_home, "h", CrashDumpBridge::kMaxPathLength);
        assert(!too_long.has_value());
        assert(too_long.error() == DirtyWrapPathError::TooLong);
    }
    void test_failure_outcome_classification() {
        using lsprivilege::session::StageResult;
        const auto classify = [](bool patch_attempted, bool trigger_attempted,
                                 bool regions_clean, bool transaction_destroyed,
                                 bool selinux_permissive, bool selinux_unknown) {
            return dirtywrap_failure_result(DirtyWrapFailureState{
                    .patch_attempted = patch_attempted,
                    .trigger_attempted = trigger_attempted,
                    .regions_clean = regions_clean,
                    .transaction_destroyed = transaction_destroyed,
                    .selinux_permissive = selinux_permissive,
                    .selinux_unknown = selinux_unknown});
        };

        static_assert(!dirtywrap_trigger_attempted(
                DirtyWrapTriggerOutcome::ForkFailed));
        static_assert(dirtywrap_trigger_attempted(
                DirtyWrapTriggerOutcome::Ok));
        static_assert(dirtywrap_trigger_attempted(
                DirtyWrapTriggerOutcome::ChildFailed));
        static_assert(dirtywrap_trigger_attempted(
                DirtyWrapTriggerOutcome::WaitFailed));
        static_assert(dirtywrap_trigger_attempted(
                DirtyWrapTriggerOutcome::TimedOut));

        static_assert(dirtywrap_failure_result(DirtyWrapFailureState{
                              .patch_attempted = false,
                              .trigger_attempted = false,
                              .regions_clean = true,
                              .transaction_destroyed = true,
                              .selinux_permissive = false,
                              .selinux_unknown = false}) ==
                      StageResult::CleanSkip);

        /* Pre-patch failures with clean resources are clean skips. */
        assert(classify(false, false, true, true, false, false) ==
               StageResult::CleanSkip);

        /* Patched failure recovered by transaction read-back is clean. */
        assert(classify(true, false, true, true, false, false) ==
               StageResult::CleanFailure);

        /* Post-trigger readable enforcing stays clean; permissive or
         * unreadable/unknown state can never be downgraded to clean. */
        assert(classify(true, true, true, true, false, false) ==
               StageResult::CleanFailure);
        assert(classify(true, true, true, true, true, false) ==
               StageResult::Failed);
        assert(classify(true, true, true, true, false, true) ==
               StageResult::Failed);
        assert(classify(true, true, true, true, true, true) ==
               StageResult::Failed);

        /* Definite fork failure never launched a trigger, so post-trigger
         * SELinux state does not gate the clean outcome. */
        constexpr bool fork_triggered = dirtywrap_trigger_attempted(
                DirtyWrapTriggerOutcome::ForkFailed);
        static_assert(!fork_triggered);
        assert(classify(true, false, true, true, false, true) ==
               StageResult::CleanFailure);
        static_assert(dirtywrap_failure_result(DirtyWrapFailureState{
                              .patch_attempted = true,
                              .trigger_attempted = fork_triggered,
                              .regions_clean = true,
                              .transaction_destroyed = true,
                              .selinux_permissive = true,
                              .selinux_unknown = true}) ==
                      StageResult::CleanFailure);

        /* Dirty/unknown region, refused destroy, or post-trigger permissive
         * state can never be downgraded to a clean outcome. */
        for (const bool patch_attempted : {false, true}) {
            assert(classify(patch_attempted, false, false, true, false, false) ==
                   StageResult::Failed);
            assert(classify(patch_attempted, false, true, false, false, false) ==
                   StageResult::Failed);
            assert(classify(patch_attempted, true, false, true, true, false) ==
                   StageResult::Failed);
            assert(classify(patch_attempted, true, false, true, false, true) ==
                   StageResult::Failed);
            assert(classify(patch_attempted, true, true, false, true, false) ==
                   StageResult::Failed);
            assert(classify(patch_attempted, true, true, false, false, true) ==
                   StageResult::Failed);
            assert(classify(patch_attempted, true, true, true, true, false) ==
                   StageResult::Failed);
        }
    }
} // namespace

int main() {
    test_kmi_catalog_and_release_selection();
    test_malformed_and_unknown_releases();
    test_config_validation();
    test_fixed_constants();
    test_hook_candidate_order();
    test_path_validation();
    test_artifact_paths();
    test_failure_outcome_classification();
    std::puts("dirtywrap_procedure_test: ok");
    return 0;
}
