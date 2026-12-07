#include <gtest/gtest.h>

import std;
import gfc.core;

namespace {

namespace build_info = gfc::core::build_info;

static_assert(build_info::PROJECT_NAME == "GenericFlowCreator");

TEST(BuildInfo, VersionMatchesComponents)
{
    EXPECT_EQ(build_info::VERSION,
              std::format("{}.{}.{}", build_info::VERSION_MAJOR, build_info::VERSION_MINOR, build_info::VERSION_PATCH));
}

} // namespace
