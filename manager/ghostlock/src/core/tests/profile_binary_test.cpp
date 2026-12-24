/* Host test for the binary profile transport shared with Kotlin (wire v2:
 * object sections, presence by key occurrence, exact values).
 *
 * Black box: round trips and rejected vectors through parse/serialize.
 * White box: a local builder injects anything (unknown keys, other sections,
 * duplicates, truncations) and pins the header bytes. */

#include "profile/binary.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace lsprivilege;

namespace {
    void put_u16(std::string &out, uint16_t value) {
        out.push_back(static_cast<char>(value & 0xff));
        out.push_back(static_cast<char>((value >> 8) & 0xff));
    }

    void put_u32(std::string &out, uint32_t value) {
        for (int i = 0; i < 4; i++) out.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    }

    void put_u64(std::string &out, uint64_t value) {
        for (int i = 0; i < 8; i++) out.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    }

    struct Entry {
        std::string key;
        int64_t value;
    };

    struct Section {
        std::string name;
        std::vector<Entry> entries;
    };

    /* Builds one v2 document byte by byte so tests can inject anything. */
    std::string build_doc(uint8_t route, const std::string &release,
                          const std::vector<Section> &sections,
                          uint16_t frontend = binary_profile::kFrontendRootChild,
                          uint16_t backend = binary_profile::kBackendCve202643499) {
        std::string out;
        put_u32(out, binary_profile::kMagic);
        put_u16(out, binary_profile::kVersion);
        put_u16(out, frontend);
        put_u16(out, backend);
        put_u16(out, route);
        put_u16(out, static_cast<uint16_t>(release.size()));
        put_u16(out, 0); /* reserved: header is 16 bytes */
        out += release;
        put_u16(out, static_cast<uint16_t>(sections.size()));
        for (const Section &section : sections) {
            out.push_back(static_cast<char>(section.name.size()));
            out += section.name;
            put_u32(out, static_cast<uint32_t>(section.entries.size()));
            for (const Entry &entry : section.entries) {
                out.push_back(static_cast<char>(entry.key.size()));
                out += entry.key;
                put_u64(out, static_cast<uint64_t>(entry.value));
            }
        }
        return out;
    }

    int32_t parse_doc(const std::string &doc, profile::kernel_offsets *out, char *release,
                      size_t release_cap) {
        return binary_profile::parse(std::string_view(doc.data(), doc.size()), out, release,
                                     release_cap);
    }

    int32_t round_trip(const profile::kernel_offsets &values, profile::kernel_offsets *parsed,
                       char *release, size_t release_cap) {
        char buffer[8192];
        const int32_t size = binary_profile::serialize(&values, buffer, sizeof(buffer));
        if (size <= 0) return -1;
        return binary_profile::parse(std::string_view(buffer, static_cast<size_t>(size)), parsed,
                                     release, release_cap);
    }
} // namespace

int32_t main(void) {
    char release[64] = {0};
    profile::kernel_offsets parsed = {};

    /* ---- Black box: round trips through the public API. ---- */
    profile::kernel_offsets values = {};
    values.uname_r = "6.6.77-transport-test";
    values.route = lsprivilege::profile::kRouteMulticastWaiter;
    values.meta.kernel_major = 6;
    values.meta.recommend_shizuku = 1;
    values.meta.fallback_route = lsprivilege::profile::kRouteSelectStack;
    values.task.prio = 132;
    values.task.real_cred = 0x12345678;
    values.credential.copy_size = 0x88;
    values.credential.caps_value = 0xffffffffffffffffULL;
    values.offsets.init_task = 0x20dc000;
    values.offsets.slide_boot_id = 0x2336600;
    values.misc.compact_waiter = 1;
    values.misc.kernelsnitch_collisions = 4;
    values.misc.mm_struct_sz = 0x400;
    values.execution.w1_attempts = 15;
    values.execution.race_route_done_timeout_ms = 300000;
    values.execution.handoff_enforce_poll_interval_ms = 100;
    values.geometry.mcast_waiter_off = 96;
    values.geometry.mcast_buffer_size = 512;

    assert(round_trip(values, &parsed, release, sizeof(release)) == 0);
    assert(strcmp(release, values.uname_r) == 0);
    assert(strcmp(parsed.uname_r, values.uname_r) == 0);
    assert(parsed.meta.kernel_major == 6);
    assert(parsed.meta.recommend_shizuku == 1);
    assert(parsed.route == lsprivilege::profile::kRouteMulticastWaiter);
    assert(parsed.meta.fallback_route == lsprivilege::profile::kRouteSelectStack);
    assert(parsed.task.prio == 132);
    assert(parsed.task.real_cred == 0x12345678);
    assert(parsed.credential.copy_size == 0x88);
    assert(parsed.credential.caps_value == 0xffffffffffffffffULL);
    assert(parsed.offsets.init_task == 0x20dc000);
    assert(parsed.offsets.slide_boot_id == 0x2336600);
    assert(parsed.misc.compact_waiter.value_or(0) == 1);
    assert(parsed.misc.kernelsnitch_collisions.value_or(0) == 4);
    assert(parsed.misc.mm_struct_sz.value_or(0) == 0x400);
    assert(parsed.execution.w1_attempts == 15);
    assert(parsed.execution.race_route_done_timeout_ms == 300000);
    assert(parsed.execution.handoff_enforce_poll_interval_ms == 100);
    assert(parsed.geometry.mcast_waiter_off.value_or(-1) == 96);
    assert(parsed.geometry.mcast_buffer_size.value_or(0) == 512);

    /* ---- Strict values and presence. ---- */
    {
        profile::kernel_offsets strict = {};
        strict.uname_r = "strict";
        strict.route = lsprivilege::profile::kRouteSelectStack;
        /* A provided 0 is preserved and present (not "unset"). */
        strict.geometry.pselect_waiter_shift = 0;
        strict.misc.kernel_phys_load = 0;
        strict.misc.mm_struct_sz = 0;
        assert(round_trip(strict, &parsed, release, sizeof(release)) == 0);
        assert(parsed.geometry.pselect_waiter_shift.has_value() &&
               *parsed.geometry.pselect_waiter_shift == 0);
        assert(parsed.misc.kernel_phys_load.has_value() &&
               *parsed.misc.kernel_phys_load == 0);
        assert(parsed.misc.mm_struct_sz.has_value() && *parsed.misc.mm_struct_sz == 0);

        /* The same for the multicast route's own section. */
        profile::kernel_offsets mstrict = {};
        mstrict.uname_r = "mstrict";
        mstrict.route = lsprivilege::profile::kRouteMulticastWaiter;
        mstrict.geometry.mcast_waiter_off = 0;
        assert(round_trip(mstrict, &parsed, release, sizeof(release)) == 0);
        assert(parsed.geometry.mcast_waiter_off.has_value() &&
               *parsed.geometry.mcast_waiter_off == 0);

        /* Negatives round-trip exactly. */
        profile::kernel_offsets neg = {};
        neg.uname_r = "neg";
        neg.route = lsprivilege::profile::kRouteSelectStack;
        neg.geometry.pselect_waiter_shift = -2;
        assert(round_trip(neg, &parsed, release, sizeof(release)) == 0);
        assert(parsed.geometry.pselect_waiter_shift.value_or(99) == -2);

        /* An absent optional stays absent after the round trip. */
        profile::kernel_offsets absent = {};
        absent.uname_r = "absent";
        absent.route = lsprivilege::profile::kRouteMulticastWaiter;
        absent.geometry.mcast_buffer_size = 264;
        assert(round_trip(absent, &parsed, release, sizeof(release)) == 0);
        assert(!parsed.geometry.mcast_waiter_off.has_value());
        assert(!parsed.misc.mm_struct_sz.has_value());
        assert(parsed.geometry.mcast_buffer_size.value_or(0) == 264);
    }

    /* ---- DirtyWrap backend (id 3): route 0, backend section fields. ---- */
    {
        const std::string doc = build_doc(
            0, "6.6.77-android15-8",
            {{"backend.cve_2026_145930",
              {{"trigger_timeout_ms", 1500},
               {"helper_timeout_ms", 2000}}},
             {"route.select_stack", {{"waiter_shift", 7}}}},
            binary_profile::kFrontendUmhForward,
            binary_profile::kBackendCve2026145930);
        binary_profile::component_ids ids{};
        parsed = {};
        assert(binary_profile::parse(std::string_view(doc.data(), doc.size()), &parsed,
                                     release, sizeof(release), &ids) == 0);
        assert(strcmp(release, "6.6.77-android15-8") == 0);
        assert(strcmp(parsed.uname_r, "6.6.77-android15-8") == 0);
        assert(parsed.route == lsprivilege::profile::kRouteAuto);
        assert(!parsed.geometry.pselect_waiter_shift.has_value());
        assert(parsed.dirtywrap.trigger_timeout_ms == 1500);
        assert(parsed.dirtywrap.helper_timeout_ms == 2000);
        assert(ids.frontend == binary_profile::kFrontendUmhForward);
        assert(ids.backend == binary_profile::kBackendCve2026145930);
        assert(ids.middleware == 0);

        /* Missing fields stay zero; unknown keys are ignored;
         * provided zeros are preserved as zero. */
        std::string empty_doc = build_doc(0, "dw-missing", {},
                                          binary_profile::kFrontendUmhForward,
                                          binary_profile::kBackendCve2026145930);
        parsed = {};
        assert(parse_doc(empty_doc, &parsed, release, sizeof(release)) == 0);
        assert(parsed.route == lsprivilege::profile::kRouteAuto);
        assert(parsed.dirtywrap.trigger_timeout_ms == 0);
        assert(parsed.dirtywrap.helper_timeout_ms == 0);

        std::string mixed_doc = build_doc(
            0, "dw-mixed",
            {{"backend.cve_2026_145930",
              {{"not_a_field", 99},
               {"trigger_timeout_ms", 0},
               {"helper_timeout_ms", 123}}}},
            binary_profile::kFrontendUmhForward,
            binary_profile::kBackendCve2026145930);
        assert(parse_doc(mixed_doc, &parsed, release, sizeof(release)) == 0);
        assert(parsed.dirtywrap.trigger_timeout_ms == 0);
        assert(parsed.dirtywrap.helper_timeout_ms == 123);

        /* Provided zeros in every field parse as zero. */
        std::string zero_doc = build_doc(
            0, "dw-zero",
            {{"backend.cve_2026_145930",
              {{"trigger_timeout_ms", 0},
               {"helper_timeout_ms", 0}}}},
            binary_profile::kFrontendUmhForward,
            binary_profile::kBackendCve2026145930);
        parsed = {};
        assert(parse_doc(zero_doc, &parsed, release, sizeof(release)) == 0);
        assert(parsed.dirtywrap.trigger_timeout_ms == 0 &&
               parsed.dirtywrap.helper_timeout_ms == 0);

        /* DirtyWrap rejects any real route; the reserved backend keeps the
         * old route requirement; 43499+Auto is rejected (covered above). */
        for (int route : {1, 2, 3, 4, 99}) {
            const std::string bad = build_doc(
                static_cast<uint8_t>(route), "dw-bad", {},
                binary_profile::kFrontendUmhForward,
                binary_profile::kBackendCve2026145930);
            assert(parse_doc(bad, &parsed, release, sizeof(release)) == -1);
        }
        for (int route : {0, 4, 99}) {
            const std::string bad = build_doc(
                static_cast<uint8_t>(route), "reserved-bad", {},
                binary_profile::kFrontendRootChild,
                binary_profile::kBackendCve20264560);
            assert(parse_doc(bad, &parsed, release, sizeof(release)) == -1);
        }
        binary_profile::component_ids reserved_ids{};
        const std::string reserved = build_doc(
            lsprivilege::profile::kRouteSelectStack, "reserved",
            {{"route.select_stack", {{"waiter_shift", 3}}}},
            binary_profile::kFrontendRootChild,
            binary_profile::kBackendCve20264560);
        parsed = {};
        assert(binary_profile::parse(std::string_view(reserved.data(), reserved.size()),
                                     &parsed, release, sizeof(release),
                                     &reserved_ids) == 0);
        assert(parsed.geometry.pselect_waiter_shift.value_or(0) == 3);
        assert(reserved_ids.backend == binary_profile::kBackendCve20264560);
        assert(parsed.dirtywrap.trigger_timeout_ms == 0);
        assert(parsed.dirtywrap.helper_timeout_ms == 0);

        /* Old cve_2026_43499 documents are unchanged: serialization neither
         * emits the backend section nor changes when DirtyWrap fields are set,
         * and a foreign backend section is ignored on parse. */
        profile::kernel_offsets old_values = {};
        old_values.uname_r = "old-doc";
        old_values.route = lsprivilege::profile::kRouteSelectStack;
        old_values.execution.select_timeout_us = 4242;
        char old_buffer[8192];
        const int32_t old_size =
            binary_profile::serialize(&old_values, old_buffer, sizeof(old_buffer));
        assert(old_size > 0);
        assert(std::string_view(old_buffer, static_cast<size_t>(old_size))
                   .find("backend.cve_2026_145930") == std::string_view::npos);
        profile::kernel_offsets with_dirtywrap = old_values;
        with_dirtywrap.dirtywrap = profile::DirtyWrapSettings{
            .trigger_timeout_ms = 1500, .helper_timeout_ms = 2000};
        char dw_buffer[8192];
        const int32_t dw_size =
            binary_profile::serialize(&with_dirtywrap, dw_buffer, sizeof(dw_buffer));
        assert(dw_size == old_size);
        assert(memcmp(old_buffer, dw_buffer, static_cast<size_t>(old_size)) == 0);
        parsed = {};
        assert(binary_profile::parse(std::string_view(old_buffer,
                                                      static_cast<size_t>(old_size)),
                                     &parsed, release, sizeof(release)) == 0);
        assert(parsed.execution.select_timeout_us == 4242);
        assert(parsed.dirtywrap.trigger_timeout_ms == 0);
        assert(parsed.dirtywrap.helper_timeout_ms == 0);

        const std::string foreign = build_doc(
            lsprivilege::profile::kRouteSelectStack, "foreign",
            {{"route.select_stack", {{"timeout_us", 99}}},
             {"backend.cve_2026_145930",
              {{"trigger_timeout_ms", 7},
               {"helper_timeout_ms", 8}}}});
        parsed = {};
        assert(parse_doc(foreign, &parsed, release, sizeof(release)) == 0);
        assert(parsed.execution.select_timeout_us == 99);
        assert(parsed.dirtywrap.trigger_timeout_ms == 0);
        assert(parsed.dirtywrap.helper_timeout_ms == 0);

        /* Native serialize still hardcodes the cve_2026_43499 header, so a
         * routeless DirtyWrap profile is still rejected. */
        profile::kernel_offsets auto_values = old_values;
        auto_values.route = lsprivilege::profile::kRouteAuto;
        auto_values.dirtywrap.trigger_timeout_ms = 1500;
        assert(binary_profile::serialize(&auto_values, old_buffer, sizeof(old_buffer)) ==
               -1);
    }

    /* ---- Header bytes: magic, version 2, middleware id, release. ---- */
    {
        char buffer[8192];
        values.route = lsprivilege::profile::kRouteSelectStack;
        const int32_t size = binary_profile::serialize(&values, buffer, sizeof(buffer));
        assert(size > 0);
        const auto *bytes = reinterpret_cast<const unsigned char *>(buffer);
        const uint32_t magic = static_cast<uint32_t>(bytes[0]) |
                               (static_cast<uint32_t>(bytes[1]) << 8) |
                               (static_cast<uint32_t>(bytes[2]) << 16) |
                               (static_cast<uint32_t>(bytes[3]) << 24);
        const uint16_t version = static_cast<uint16_t>(bytes[4] | (bytes[5] << 8));
        const uint16_t middleware = static_cast<uint16_t>(bytes[10] | (bytes[11] << 8));
        assert(magic == 0x0D000721u && binary_profile::kMagic == 0x0D000721u);
        assert(version == 2u && binary_profile::kVersion == 2u);
        assert(middleware == lsprivilege::profile::kRouteSelectStack);
        assert(bytes[16] == '6'); /* release starts right after the 16-byte header */
    }

    /* ---- White box: section/entry decoding. ---- */
    {
        /* Unknown section is skipped; unknown key is ignored; known keys apply. */
        std::string doc = build_doc(
            lsprivilege::profile::kRouteTcpZerocopy, "unknown",
            {
                {"not_a_section", {{"x", 1}}},
                {"route.tcp_zerocopy", {{"not_a_field", 123}, {"attempts", 2000}}},
            });
        assert(parse_doc(doc, &parsed, release, sizeof(release)) == 0);
        assert(parsed.execution.tcp_attempts == 2000);

        /* A key of another section is ignored. */
        doc = build_doc(lsprivilege::profile::kRouteTcpZerocopy, "other",
                        {{"route.select_stack", {{"waiter_shift", 9}}}});
        assert(parse_doc(doc, &parsed, release, sizeof(release)) == 0);
        assert(!parsed.geometry.pselect_waiter_shift.has_value());

        /* Duplicated key applies last-wins. */
        doc = build_doc(lsprivilege::profile::kRouteTcpZerocopy, "dup",
                        {{"route.tcp_zerocopy", {{"attempts", 1}, {"attempts", 2}}}});
        assert(parse_doc(doc, &parsed, release, sizeof(release)) == 0);
        assert(parsed.execution.tcp_attempts == 2);

        /* Signed values sign-extend exactly. */
        doc = build_doc(lsprivilege::profile::kRouteSelectStack, "signed",
                        {{"route.select_stack", {{"waiter_shift", -2}}}});
        assert(parse_doc(doc, &parsed, release, sizeof(release)) == 0);
        assert(parsed.geometry.pselect_waiter_shift.value_or(0) == -2);

        /* An empty document body is valid (everything stays default/absent). */
        doc = build_doc(lsprivilege::profile::kRouteMulticastWaiter, "empty", {});
        assert(parse_doc(doc, &parsed, release, sizeof(release)) == 0);
        assert(!parsed.geometry.mcast_waiter_off.has_value());
    }

    /* ---- White box: truncations and lying counts. ---- */
    {
        std::string doc = build_doc(lsprivilege::profile::kRouteTcpZerocopy, "trunc",
                                    {{"route.tcp_zerocopy", {{"attempts", 5}}}});
        const size_t entries_at = doc.size() - (1 + std::strlen("attempts") + 8);
        assert(parse_doc(doc.substr(0, entries_at - 1), &parsed, release, sizeof(release)) == -1);
        assert(parse_doc(doc.substr(0, entries_at + 1), &parsed, release, sizeof(release)) == -1);
        assert(parse_doc(doc.substr(0, doc.size() - 3), &parsed, release,
                         sizeof(release)) == -1);

        /* Header claiming more entries than present. */
        std::string lying = doc;
        lying[entries_at - 4] = 3;
        assert(parse_doc(lying, &parsed, release, sizeof(release)) == -1);
    }

    /* ---- Rejections: magic, version, ids, routes, short buffers. ---- */
    {
        char buffer[8192];
        values.route = lsprivilege::profile::kRouteSelectStack;
        const int32_t size = binary_profile::serialize(&values, buffer, sizeof(buffer));
        assert(size > 0);
        char broken[8192];
        memcpy(broken, buffer, static_cast<size_t>(size));
        broken[0] = 'X';
        assert(binary_profile::parse(std::string_view(broken, static_cast<size_t>(size)), &parsed,
                                     release, sizeof(release)) == -1);
        assert(binary_profile::parse(std::string_view(buffer, static_cast<size_t>(size) - 1),
                                     &parsed, release, sizeof(release)) == -1);
        char tiny_release[4] = {0};
        assert(binary_profile::parse(std::string_view(buffer, static_cast<size_t>(size)), &parsed,
                                     tiny_release, sizeof(tiny_release)) == -1);

        for (int version : {1, 3, 4, 5}) {
            std::string doc = build_doc(lsprivilege::profile::kRouteSelectStack, "v", {});
            doc[4] = static_cast<char>(version & 0xff);
            doc[5] = static_cast<char>(version >> 8);
            assert(parse_doc(doc, &parsed, release, sizeof(release)) == -1);
        }
        for (int route : {0, 4, 99}) {
            const std::string doc = build_doc(static_cast<uint8_t>(route), "r", {});
            assert(parse_doc(doc, &parsed, release, sizeof(release)) == -1);
        }
        assert(parse_doc(build_doc(lsprivilege::profile::kRouteSelectStack, "f", {}, 9,
                                   binary_profile::kBackendCve202643499),
                         &parsed, release, sizeof(release)) == -1);
        assert(parse_doc(build_doc(lsprivilege::profile::kRouteSelectStack, "b",
                                   {}, binary_profile::kFrontendRootChild, 9),
                         &parsed, release, sizeof(release)) == -1);

        /* Component ids decode and are reported. */
        profile::kernel_offsets ids_values = {};
        ids_values.uname_r = "component-ids";
        ids_values.route = lsprivilege::profile::kRouteSelectStack;
        char idbuf[8192];
        const int32_t idsize = binary_profile::serialize(&ids_values, idbuf, sizeof(idbuf));
        assert(idsize > 0);
        binary_profile::component_ids ids{};
        assert(binary_profile::parse(std::string_view(idbuf, static_cast<size_t>(idsize)), &parsed,
                                     release, sizeof(release), &ids) == 0);
        assert(ids.frontend == binary_profile::kFrontendRootChild);
        assert(ids.backend == binary_profile::kBackendCve202643499);
        assert(ids.middleware == lsprivilege::profile::kRouteSelectStack);

        /* A profile without a declared route never serializes. */
        values.route = lsprivilege::profile::kRouteAuto;
        assert(binary_profile::serialize(&values, buffer, sizeof(buffer)) == -1);
    }

    puts("profile_binary_test: ok");
    return 0;
}
