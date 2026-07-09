#pragma once

#include "position.hpp"

#include <string>
#include <vector>

namespace ruto {

#ifdef RUTO_ORDERING_STATS
// Run a search and print move ordering counters as USI info string lines.
void print_ordering_profile(const Position& position, int depth);
void print_order_compare(const Position& position, const std::vector<std::string>& tokens);
#endif

#ifdef RUTO_SEARCH_PROFILE
// Run a search and print search/movegen profile counters as USI info strings.
void print_search_profile(const Position& position, int depth);
#endif

}  // namespace ruto
