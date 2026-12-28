// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <array>
#include <cstdint>

namespace max75 {

struct Key {
    const char* name;
    std::uint8_t index;
    std::uint8_t row;
    std::uint8_t column;
};

// ANSI F75 Max, as specified by the OEM rgb-keyboard.xml (driver 1.0.0.5).
// The index is the SONiX LED number; row/column are OpenRGB grid coordinates.
inline constexpr std::array<Key, 80> keys{{
    {"Escape",1,0,0}, {"F1",2,0,1}, {"F2",3,0,2}, {"F3",4,0,3},
    {"F4",5,0,4}, {"F5",6,0,5}, {"F6",7,0,6}, {"F7",8,0,7},
    {"F8",9,0,8}, {"F9",10,0,9}, {"F10",11,0,10}, {"F11",12,0,11}, {"F12",13,0,12},
    {"Backtick",19,1,0}, {"1",20,1,1}, {"2",21,1,2}, {"3",22,1,3},
    {"4",23,1,4}, {"5",24,1,5}, {"6",25,1,6}, {"7",26,1,7}, {"8",27,1,8},
    {"9",28,1,9}, {"0",29,1,10}, {"Minus",30,1,11}, {"Equals",31,1,12},
    {"Backspace",103,1,13}, {"Delete",119,1,14},
    {"Tab",37,2,0}, {"Q",38,2,1}, {"W",39,2,2}, {"E",40,2,3},
    {"R",41,2,4}, {"T",42,2,5}, {"Y",43,2,6}, {"U",44,2,7}, {"I",45,2,8},
    {"O",46,2,9}, {"P",47,2,10}, {"Left Bracket",48,2,11}, {"Right Bracket",49,2,12},
    {"Backslash",67,2,13}, {"Page Up",118,2,14},
    {"Caps Lock",55,3,0}, {"A",56,3,1}, {"S",57,3,2}, {"D",58,3,3},
    {"F",59,3,4}, {"G",60,3,5}, {"H",61,3,6}, {"J",62,3,7}, {"K",63,3,8},
    {"L",64,3,9}, {"Semicolon",65,3,10}, {"Quote",66,3,11}, {"Enter",85,3,13}, {"Page Down",121,3,14},
    {"Left Shift",73,4,0}, {"Z",74,4,2}, {"X",75,4,3}, {"C",76,4,4},
    {"V",77,4,5}, {"B",78,4,6}, {"N",79,4,7}, {"M",80,4,8}, {"Comma",81,4,9},
    {"Period",82,4,10}, {"Slash",83,4,11}, {"Right Shift",84,4,12}, {"Up Arrow",101,4,13}, {"End",120,4,14},
    {"Left Control",91,5,0}, {"Left Windows",92,5,1}, {"Left Alt",93,5,2},
    {"Space",94,5,6}, {"Right Alt",95,5,9}, {"Fn",96,5,10},
    {"Left Arrow",99,5,12}, {"Down Arrow",100,5,13}, {"Right Arrow",102,5,14}
}};

using Frame = std::array<std::uint32_t, keys.size()>;

} // namespace max75
