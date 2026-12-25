#pragma once

#include <windows.h>
#include <cstdint>
#include <cstring>

// PetitPlanet GameAssembly. No build fingerprint is used: the PE timestamp,
// SizeOfImage and writer hash all change across regional builds and patches.
// Instead the resolver DECODES the anonymous API table writer and validates the
// instruction shape, every slot store offset and every target RVA against the
// live image, then requires the exact trailing `ret`. That structural check is
// the compatibility gate; a different slot layout fails it instead of misbinding.
// This is a build-specific ABI, NOT stock Unity ordering. No target code is
// executed by this resolver.
namespace table_api {
    struct Binding { const char* name; size_t slot; };
    inline constexpr Binding bindings[] = {
        {"il2cpp_assembly_get_image", 24},
        {"il2cpp_class_from_name", 33},
        {"il2cpp_class_get_fields", 37},
        {"il2cpp_class_get_nested_types", 38},
        {"il2cpp_class_get_interfaces", 39},
        {"il2cpp_class_get_properties", 40},
        {"il2cpp_class_get_field_from_name", 42},
        {"il2cpp_class_get_methods", 43},
        {"il2cpp_class_get_method_from_name", 45},
        {"il2cpp_class_get_name", 46},
        {"il2cpp_class_get_namespace", 48},
        {"il2cpp_class_get_parent", 49},
        {"il2cpp_class_instance_size", 51},
        {"il2cpp_class_num_fields", 52},
        {"il2cpp_class_is_valuetype", 53},
        {"il2cpp_class_value_size", 54},
        {"il2cpp_class_get_flags", 56},
        {"il2cpp_class_is_interface", 58},
        {"il2cpp_class_get_type", 61},
        {"il2cpp_class_get_type_token", 62},
        {"il2cpp_domain_get", 71},
        {"il2cpp_domain_get_assemblies", 73},
        {"il2cpp_field_get_flags", 81},
        {"il2cpp_field_get_name", 82},
        {"il2cpp_field_get_offset", 84},
        {"il2cpp_field_get_type", 85},
        {"il2cpp_field_static_get_value", 90},
        {"il2cpp_object_get_class", 157},
        {"il2cpp_object_unbox", 161},
        {"il2cpp_runtime_invoke", 170},
        {"il2cpp_string_length", 176},
        {"il2cpp_string_chars", 177},
        {"il2cpp_string_new_utf16", 180},
        {"il2cpp_thread_current", 184},
        {"il2cpp_method_get_return_type", 137},
        {"il2cpp_method_get_name", 139},
        {"il2cpp_method_is_generic", 142},
        {"il2cpp_method_is_inflated", 143},
        {"il2cpp_method_get_param_count", 145},
        {"il2cpp_method_get_param", 146},
        {"il2cpp_method_get_flags", 149},
        {"il2cpp_method_get_token", 150},
        {"il2cpp_method_get_param_name", 151},
        {"il2cpp_property_get_flags", 152},
        {"il2cpp_property_get_get_method", 153},
        {"il2cpp_property_get_set_method", 154},
        {"il2cpp_property_get_name", 155},
        {"il2cpp_thread_attach", 185},
        {"il2cpp_thread_detach", 186},
        {"il2cpp_type_get_name", 201},
        {"il2cpp_image_get_name", 210},
        {"il2cpp_image_get_class_count", 213},
        {"il2cpp_image_get_class", 214},
    };

    struct Resolver {
        static constexpr size_t count = 236;
        static constexpr size_t writer_size = 3256;
        uintptr_t slots[count] = {};
        bool ready = false;

        bool initialize(const unsigned char* base, size_t size,
                        DWORD timestamp, size_t writer_rva) {
            ready = false;
            memset(slots, 0, sizeof(slots));
            // No timestamp / image-size / writer-hash gate: all three change on
            // every rebuild. The decode below is the compatibility check.
            (void)timestamp;
            if (writer_rva >= size || writer_size > size - writer_rva)
                return false;
            const auto* code = base + writer_rva;

            size_t pos = 0;
            for (size_t slot = 0; slot < count; ++slot) {
                if (pos + 14 > writer_size || code[pos] != 0x48 ||
                    code[pos + 1] != 0x8D || code[pos + 2] != 0x05)
                    return false;
                int32_t relative = 0;
                memcpy(&relative, code + pos + 3, sizeof(relative));
                const int64_t target = static_cast<int64_t>(writer_rva + pos + 7) + relative;
                if (target < 0 || static_cast<uint64_t>(target) >= size)
                    return false;
                slots[slot] = reinterpret_cast<uintptr_t>(base) + static_cast<size_t>(target);
                pos += 7;
                if (code[pos] != 0x48 || code[pos + 1] != 0x89)
                    return false;
                uint32_t offset = 0;
                if (code[pos + 2] == 0x01) {
                    pos += 3;
                } else if (code[pos + 2] == 0x41) {
                    offset = code[pos + 3];
                    pos += 4;
                } else if (code[pos + 2] == 0x81) {
                    memcpy(&offset, code + pos + 3, sizeof(offset));
                    pos += 7;
                } else {
                    return false;
                }
                if (offset != slot * sizeof(uintptr_t))
                    return false;
            }
            ready = pos + 1 == writer_size && code[pos] == 0xC3;
            return ready;
        }

        FARPROC find(const char* name) const {
            if (ready)
                for (const auto& binding : bindings)
                    if (strcmp(name, binding.name) == 0)
                        return reinterpret_cast<FARPROC>(slots[binding.slot]);
            return nullptr;
        }
    };
}
