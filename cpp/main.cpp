#include <algorithm>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "position.hpp"
#include "search.hpp"

namespace {

int parse_depth(const std::vector<std::string>& tokens) {
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (tokens[i] == "depth") {
            try {
                return std::max(1, std::stoi(tokens[i + 1]));
            } catch (...) {
                return 1;
            }
        }
    }
    return 1;
}

int parse_movetime_ms(const std::vector<std::string>& tokens) {
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (tokens[i] == "movetime") {
            try {
                return std::max(1, std::stoi(tokens[i + 1]));
            } catch (...) {
                return 0;
            }
        }
    }
    return 0;
}

void print_search_result(const ruto::Position& position, int depth, int movetime_ms) {
    ruto::Searcher searcher;
    const ruto::SearchResult result = searcher.search(position, depth, movetime_ms);

    std::cout << "info depth " << result.depth
              << " score cp " << result.score
              << " nodes " << result.nodes
              << " time " << result.elapsed_ms
              << " pv " << result.bestmove << '\n';
    std::cout << "bestmove " << result.bestmove << std::endl;
}

}  // namespace

int main() {
    ruto::Position position;
    std::string line;

    while (std::getline(std::cin, line)) {
        if (line == "quit") {
            break;
        }

        if (line == "isready") {
            std::cout << "readyok" << std::endl;
            continue;
        }

        if (line == "usi") {
            std::cout << "id name Ru-to Cpp Search Prototype" << '\n';
            std::cout << "id author pure" << '\n';
            std::cout << "usiok" << std::endl;
            continue;
        }

        if (line.rfind("position", 0) == 0) {
            const std::string command = line.substr(std::string("position ").size());
            if (!position.set_position_command(command)) {
                std::cout << "info string invalid position" << std::endl;
            }
            continue;
        }

        if (line == "debug eval") {
            std::cout << "info string eval " << position.material_score() << std::endl;
            continue;
        }

        if (line == "debug moves") {
            const auto moves = position.generate_legal_moves();
            std::cout << "info string moves " << moves.size();
            for (const auto& move : moves) {
                std::cout << ' ' << position.move_to_usi(move);
            }
            std::cout << std::endl;
            continue;
        }

        if (line.rfind("go", 0) == 0) {
            const auto tokens = ruto::split_tokens(line);
            const int depth = parse_depth(tokens);
            const int movetime_ms = parse_movetime_ms(tokens);
            print_search_result(position, depth, movetime_ms);
            continue;
        }

        std::cout << "info string unsupported command: " << line << std::endl;
    }

    return 0;
}
