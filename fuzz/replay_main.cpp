// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025-2026 Sami Mäkinen

/**
 * @file replay_main.cpp
 * @brief Runs a fuzz target over stored inputs, without libFuzzer
 *
 * Any compiler builds it, so the corpus is part of the ordinary test suite and
 * of every sanitizer run of it. Arguments are input files and directories.
 */

#include "fuzz_support.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {

bool run(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::cerr << "cannot read " << path << "\n";
        return false;
    }
    const std::vector<char> text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::vector<uint8_t> data(text.begin(), text.end());
    std::cout << path.string() << std::endl;  // flushed: names the input that crashes
    (void)LLVMFuzzerTestOneInput(data.data(), data.size());
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    (void)LLVMFuzzerTestOneInput(nullptr, 0);
    size_t count = 0;
    for (int i = 1; i < argc; ++i) {
        std::vector<std::filesystem::path> files;
        if (std::filesystem::is_directory(argv[i])) {
            for (const auto& entry : std::filesystem::directory_iterator(argv[i])) {
                if (entry.is_regular_file()) files.push_back(entry.path());
            }
            std::sort(files.begin(), files.end());
        } else {
            files.emplace_back(argv[i]);
        }
        for (const auto& file : files) {
            if (!run(file)) return 1;
            ++count;
        }
    }
    std::cout << count << " inputs replayed\n";
    // A target whose corpus went missing must not pass by testing nothing.
    return (argc > 1 && count == 0) ? 1 : 0;
}
