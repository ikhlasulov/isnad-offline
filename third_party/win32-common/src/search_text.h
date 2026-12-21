#pragma once

#include <cstddef>
#include <string>
#include <string_view>

std::string buildSearchSnippet(std::string_view segment, size_t matchStart,
                               size_t matchEnd);
