// Copyright 2026-present Grant R. Hecht. Licensed under the Apache License, Version 2.0
// (see LICENSE).

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include <hven/core/version.h>

#ifndef HVEN_VERSION_STRING
#error "HVEN_VERSION_STRING must be defined by the build (see tests/CMakeLists.txt)"
#endif
#if !defined(HVEN_CHANGELOG_PATH) || !defined(HVEN_PACKAGE_VERSION_FILE)
#error                                                                                             \
    "HVEN_CHANGELOG_PATH and HVEN_PACKAGE_VERSION_FILE must be defined by the build (see tests/core/CMakeLists.txt)"
#endif

// Compares hven::version() against the same HVEN_VERSION_STRING macro
// version.cpp is built with (both derived from this CMake configuration's
// project(hven VERSION ...) at configure time) rather than a hardcoded
// literal, so a version() implementation that silently drifts from
// PROJECT_VERSION — e.g. a stale hand-copied literal reintroduced later —
// fails this test instead of passing tautologically.
TEST(Version, NonNullNonEmptyMatchesProjectVersion) {
    const char *v = hven::version();
    ASSERT_NE(v, nullptr);
    EXPECT_GT(std::strlen(v), 0u);
    EXPECT_STREQ(v, HVEN_VERSION_STRING);
}

namespace {

// A text file's bytes with every '\r' dropped: a Windows checkout may give the file CRLF line ends,
// and the searches below are written with '\n'.
std::string read_text(const char *path) {
    std::ifstream in(path, std::ios::binary);
    EXPECT_TRUE(in) << "cannot open " << path;
    std::ostringstream text;
    text << in.rdbuf();
    std::string bytes = text.str();
    bytes.erase(std::remove(bytes.begin(), bytes.end(), '\r'), bytes.end());
    return bytes;
}

} // namespace

// The release version is written in four places: project(hven VERSION ...) (HVEN_VERSION_STRING),
// the library's hven::version(), the generated package version file find_package(hven) reads,
// and the CHANGELOG's top heading. A release is tagged only when all four agree (the tag itself is
// checked at tagging). The CHANGELOG's top heading is its first "## " line and reads
// "## <version>", optionally followed by a space and a title; an "## Unreleased" heading on top
// fails here, so a release's heading is named before its tag.
TEST(Version, ProjectLibraryPackageAndChangelogAgree) {
    const std::string version = HVEN_VERSION_STRING;
    ASSERT_FALSE(version.empty());
    EXPECT_EQ(std::string(hven::version()), version);

    const std::string package = read_text(HVEN_PACKAGE_VERSION_FILE);
    EXPECT_NE(package.find("set(PACKAGE_VERSION \"" + version + "\")"), std::string::npos)
        << HVEN_PACKAGE_VERSION_FILE << " does not set PACKAGE_VERSION to " << version;

    const std::string changelog = read_text(HVEN_CHANGELOG_PATH);
    const std::size_t at = changelog.find("\n## ");
    ASSERT_NE(at, std::string::npos) << HVEN_CHANGELOG_PATH << " has no \"## \" heading";
    const std::size_t end = changelog.find('\n', at + 1);
    const std::string heading =
        changelog.substr(at + 1, end == std::string::npos ? std::string::npos : end - at - 1);
    const std::string expected = "## " + version;
    const bool agrees = heading.compare(0, expected.size(), expected) == 0 &&
                        (heading.size() == expected.size() || heading[expected.size()] == ' ');
    EXPECT_TRUE(agrees) << "the CHANGELOG's top heading is \"" << heading << "\"; expected \""
                        << expected << "\" (optionally followed by a title)";
}
