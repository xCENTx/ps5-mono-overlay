#pragma once
#include <cstdint>
#include <cstring>

// Existing Mono/HEN entry stubs can use an indirect jump or mov r11; jmp r11.
inline std::uint64_t ghost_previous_update(const std::uint8_t* bytes) {
    static constexpr std::uint8_t indirect[] = {0xff, 0x25, 0, 0, 0, 0};
    static constexpr std::uint8_t jump_r11[] = {0x41, 0xff, 0xe3};
    std::uint64_t destination = 0;
    if (std::memcmp(bytes, indirect, sizeof(indirect)) == 0) {
        std::memcpy(&destination, bytes + 6, sizeof(destination));
    } else if (bytes[0] == 0x49 && bytes[1] == 0xbb &&
               std::memcmp(bytes + 10, jump_r11, sizeof(jump_r11)) == 0) {
        std::memcpy(&destination, bytes + 2, sizeof(destination));
    }
    return destination >= 0x10000ULL && destination < 0x0000800000000000ULL
        ? destination : 0;
}
