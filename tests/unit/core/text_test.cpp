#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

TEST(Text, AcceptsValidUtf8)
{
    EXPECT_TRUE(gfc::core::isUtf8(""));
    EXPECT_TRUE(gfc::core::isUtf8("plain ASCII"));
    EXPECT_TRUE(gfc::core::isUtf8("\xC3\xA4"));         // ä, 2 bytes
    EXPECT_TRUE(gfc::core::isUtf8("\xE2\x82\xAC"));     // €, 3 bytes
    EXPECT_TRUE(gfc::core::isUtf8("\xF0\x9F\x94\x8C")); // electric plug, 4 bytes
    EXPECT_TRUE(gfc::core::isUtf8("\xF4\x8F\xBF\xBF")); // U+10FFFF, the largest code point
    EXPECT_TRUE(gfc::core::isUtf8("Stage \xE2\x86\x92 L1"));
}

TEST(Text, RejectsInvalidUtf8)
{
    EXPECT_FALSE(gfc::core::isUtf8("\x80"));             // continuation byte without lead byte
    EXPECT_FALSE(gfc::core::isUtf8("\xFF"));             // no UTF-8 form starts with 0xFF
    EXPECT_FALSE(gfc::core::isUtf8("\xC3"));             // sequence cut off
    EXPECT_FALSE(gfc::core::isUtf8("\xE2\x82"));         // sequence cut off
    EXPECT_FALSE(gfc::core::isUtf8("\xC3\x41"));         // second byte is no continuation byte
    EXPECT_FALSE(gfc::core::isUtf8("\xC0\x80"));         // overlong 2-byte form of U+0000
    EXPECT_FALSE(gfc::core::isUtf8("\xE0\x80\xAF"));     // overlong 3-byte form of '/'
    EXPECT_FALSE(gfc::core::isUtf8("\xED\xA0\x80"));     // UTF-16 surrogate U+D800
    EXPECT_FALSE(gfc::core::isUtf8("\xF4\x90\x80\x80")); // U+110000, above the largest code point
    EXPECT_FALSE(gfc::core::isUtf8("ok \xFF"));          // invalid byte after valid text
}

} // namespace
