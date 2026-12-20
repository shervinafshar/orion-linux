// Tests for the Downloads panel display name fallback.

#include <string>

#include <core/download_display_name.h>

#include "test_harness.h"

using namespace orion;

TEST(download_display_name_keeps_real_name)
{
    CHECK_EQ(download_display_name("a.zip", "https://x.test/b.zip"), std::string("a.zip"));
}

TEST(download_display_name_uses_url_tail)
{
    CHECK_EQ(download_display_name("", "https://proof.ovh.net/files/1Mb.dat"), std::string("1Mb.dat"));
    CHECK_EQ(download_display_name("", "https://x.test/a/b.bin?token=1#frag"), std::string("b.bin"));
    CHECK_EQ(download_display_name("", "https://x.test/my%20file.txt"), std::string("my file.txt"));
}

TEST(download_display_name_falls_back_to_host_then_generic)
{
    CHECK_EQ(download_display_name("", "https://x.test/"), std::string("x.test"));
    CHECK_EQ(download_display_name("", "https://x.test"), std::string("x.test"));
    CHECK_EQ(download_display_name("", ""), std::string("Download"));
}
