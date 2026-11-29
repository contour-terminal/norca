// SPDX-License-Identifier: Apache-2.0
#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>

#include <norca/core/HostPaths.hpp>

using namespace std::string_view_literals;
using norca::PathStyle;

TEST_CASE("HostPaths: style, join, last component", "[norca][paths]")
{
    CHECK(norca::pathStyleOf(R"(C:\wt)") == PathStyle::Windows);
    CHECK(norca::pathStyleOf(R"(\\s\sh)") == PathStyle::Windows);
    CHECK(norca::pathStyleOf("/wt") == PathStyle::Posix);
    CHECK(norca::pathStyleOf("wt") == std::nullopt);
    CHECK(norca::pathStyleOf("C:wt") == std::nullopt);
    CHECK(norca::pathStyleOf("") == std::nullopt);

    CHECK(norca::joinPath(R"(C:\wt)", "contour", PathStyle::Windows) == R"(C:\wt\contour)");
    CHECK(norca::joinPath(R"(C:\)", "wt", PathStyle::Windows) == R"(C:\wt)");
    CHECK(norca::joinPath("/wt", "contour", PathStyle::Posix) == "/wt/contour");

    CHECK(norca::lastComponent(R"(C:\src\contour)", PathStyle::Windows) == "contour");
    CHECK(norca::lastComponent(R"(\\s\sh\contour)", PathStyle::Windows) == "contour");
    CHECK(norca::lastComponent("/src/contour", PathStyle::Posix) == "contour");
}

TEST_CASE("HostPaths: containment and equality", "[norca][paths]")
{
    CHECK(norca::isStrictlyInside("C:/Users/U/wt/x", R"(C:\Users\u\wt)", PathStyle::Windows));
    CHECK(norca::isStrictlyInside(R"(C:\WT\x)", R"(C:\wt)", PathStyle::Windows));
    CHECK(norca::isStrictlyInside(R"(C:\wt)", R"(C:\)", PathStyle::Windows));
    CHECK_FALSE(norca::isStrictlyInside(R"(C:\wtx)", R"(C:\wt)", PathStyle::Windows));
    CHECK_FALSE(norca::isStrictlyInside(R"(C:\wt)", R"(C:\wt)", PathStyle::Windows));
    CHECK_FALSE(norca::isStrictlyInside(R"(D:\wt\x)", R"(C:\wt)", PathStyle::Windows));
    CHECK_FALSE(norca::isStrictlyInside(R"(\\s\b\x)", R"(\\s\a)", PathStyle::Windows));
    // Only ASCII letters fold: Ä and ä are different names.
    CHECK_FALSE(norca::isStrictlyInside("C:\\\xc3\x84\\x", "C:\\\xc3\xa4", PathStyle::Windows));
    CHECK(norca::isStrictlyInside("/wt/x", "/wt", PathStyle::Posix));
    CHECK_FALSE(norca::isStrictlyInside("/WT/x", "/wt", PathStyle::Posix));
    CHECK_FALSE(norca::isStrictlyInside("/wtx", "/wt", PathStyle::Posix));
    // A backslash is a name byte on POSIX, not a separator.
    CHECK_FALSE(norca::isStrictlyInside(R"(/wt\x)", "/wt", PathStyle::Posix));

    CHECK(norca::sameHostPath(R"(c:\USERS\u)", "C:/Users/u", PathStyle::Windows));
    CHECK_FALSE(norca::sameHostPath(R"(C:\Users\u)", R"(C:\Users\v)", PathStyle::Windows));
    CHECK_FALSE(norca::sameHostPath("/Users/u", "/users/u", PathStyle::Posix));
    CHECK(norca::sameHostPath("/users/u", "/users/u", PathStyle::Posix));

    CHECK(norca::afterHostPath(
              "C:/Users/u/src/contour/.git\n", R"(C:\Users\u\src\contour)", PathStyle::Windows)
          == "/.git\n"sv);
    CHECK(norca::afterHostPath(
              "C:/Users/u/src/other/.git", R"(C:\Users\u\src\contour)", PathStyle::Windows)
          == std::nullopt);
    CHECK(norca::afterHostPath("/src/contour/.git", "/src/contour", PathStyle::Posix) == "/.git"sv);
    CHECK(norca::afterHostPath("/src", "/src/contour", PathStyle::Posix) == std::nullopt);
}

TEST_CASE("HostPaths: a file-read path is always /-separated", "[norca][paths]")
{
    CHECK(norca::slashRelative(R"(C:\wt)", R"(C:\wt\contour\r1\STATUS.md)", PathStyle::Windows)
          == std::optional<std::string> { "contour/r1/STATUS.md" });
    CHECK(norca::slashRelative(R"(C:\wt)", R"(C:\other\contour\r1\STATUS.md)", PathStyle::Windows)
          == std::nullopt);
    CHECK(norca::slashRelative(R"(C:\wt)", R"(C:\wt)", PathStyle::Windows) == std::nullopt);
    CHECK(norca::slashRelative("/wt", "/wt/contour/r1/STATUS.md", PathStyle::Posix)
          == std::optional<std::string> { "contour/r1/STATUS.md" });
    CHECK(norca::slashRelative("/wt", "/wtx/STATUS.md", PathStyle::Posix) == std::nullopt);
}
