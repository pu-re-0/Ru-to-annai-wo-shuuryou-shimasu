#include "profile.hpp"

#ifdef RUTO_SEARCH_PROFILE

// This file owns the profile storage and basic helpers. Output formatting
// belongs in profile_output.cpp so profile collection can stay independent
// from USI/debug text.

namespace ruto {

SearchProfile search_profile_data;
MovegenProfile movegen_profile_data;

long long profile_elapsed_ns(std::chrono::steady_clock::time_point started) {
    // Use one shared timer helper so call sites do not each repeat chrono
    // conversion code.
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - started
    ).count();
}

void reset_search_profile() {
    search_profile_data = SearchProfile{};
}

const SearchProfile& search_profile() {
    return search_profile_data;
}

void reset_movegen_profile() {
    movegen_profile_data = MovegenProfile{};
}

const MovegenProfile& movegen_profile() {
    return movegen_profile_data;
}

}  // namespace ruto

#endif
