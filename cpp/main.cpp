#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include "position.hpp"
#include "profile_output.hpp"
#include "search.hpp"

namespace {

// USIの"go depth 4"や"go movetime 1000"から数値引数を取り出す。
int parse_positive_int_after(const std::vector<std::string>& tokens,
                             const std::string& key,
                             int default_value) {
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (tokens[i] == key) {
            try {
                return std::max(1, std::stoi(tokens[i + 1]));
            } catch (...) {
                return default_value;
            }
        }
    }
    return default_value;
}

int parse_depth(const std::vector<std::string>& tokens) {
    return parse_positive_int_after(tokens, "depth", 1);
}

[[maybe_unused]] int parse_debug_depth(const std::vector<std::string>& tokens) {
    // Debug commands historically documented "debug searchprofile <depth>",
    // while go uses "go depth <N>". Accept both forms for profiling commands.
    const int depth = parse_depth(tokens);
    if (depth != 1) {
        return depth;
    }
    if (tokens.size() < 3) {
        return depth;
    }
    try {
        return std::max(1, std::stoi(tokens.back()));
    } catch (...) {
        return depth;
    }
}

int parse_movetime_ms(const std::vector<std::string>& tokens) {
    return parse_positive_int_after(tokens, "movetime", 0);
}

void print_info(const ruto::SearchResult& result) {
    // 将棋GUIが読めるUSI形式のinfo行として探索途中経過を出す。
    std::cout << "info depth " << result.depth
              << " score cp " << result.score
              << " nodes " << result.nodes
              << " time " << result.elapsed_ms
              << " pv " << result.bestmove << std::endl;
    std::cout << "info string search_nodes"
              << " depth=" << result.depth
              << " nodes=" << result.nodes
              << " qnodes=" << result.qnodes
              << " total_nodes=" << result.total_nodes
              << std::endl;
}

void print_search_result(const ruto::Position& position, int depth, int movetime_ms) {
    ruto::Searcher searcher;
    // 探索中の各反復深化結果はコールバックでinfo行として表示する。
    const ruto::SearchResult result = searcher.search(
        position,
        depth,
        movetime_ms,
        [](const ruto::SearchResult& info) {
            print_info(info);
        }
    );

    std::cout << "bestmove " << result.bestmove << std::endl;
}

}  // namespace

int main() {
    ruto::Position position;
    std::string line;

    // 標準入力からUSIコマンドを1行ずつ受け取り、GUIと対話する。
    while (std::getline(std::cin, line)) {
        if (line == "quit") {
            break;
        }

        if (line == "isready") {
            std::cout << "readyok" << std::endl;
            continue;
        }

        if (line == "usi") {
            // エンジン名と作者名を返し、USI初期化完了を通知する。
            std::cout << "id name Ru-to Cpp Search Prototype" << '\n';
            std::cout << "id author pure" << '\n';
            std::cout << "usiok" << std::endl;
            continue;
        }

        if (line.rfind("position", 0) == 0) {
            // "position startpos moves ..." または "position sfen ..." を盤面へ反映する。
            const std::string command = line.substr(std::string("position ").size());
            if (!position.set_position_command(command)) {
                std::cout << "info string invalid position" << std::endl;
            }
            continue;
        }

        if (line.rfind("setoption", 0) == 0) {
            continue;
        }

        if (line == "debug eval") {
            std::cout << "info string eval " << position.material_score() << std::endl;
            continue;
        }

        if (line == "debug moves") {
            // 現局面の合法手をUSI表記で列挙し、手生成の確認に使う。
            const auto moves = position.generate_legal_moves();
            std::cout << "info string moves " << moves.size();
            for (const auto& move : moves) {
                std::cout << ' ' << position.move_to_usi(move);
            }
            std::cout << std::endl;
            continue;
        }

#ifdef RUTO_ORDERING_STATS
        if (line.rfind("debug ordercompare", 0) == 0) {
            const auto tokens = ruto::split_tokens(line);
            ruto::print_order_compare(position, tokens);
            continue;
        }

        if (line.rfind("debug ordering", 0) == 0) {
            const auto tokens = ruto::split_tokens(line);
            const int depth = parse_debug_depth(tokens);
            ruto::print_ordering_profile(position, depth);
            continue;
        }
#endif

#ifdef RUTO_SEARCH_PROFILE
        if (line.rfind("debug searchprofile", 0) == 0) {
            const auto tokens = ruto::split_tokens(line);
            const int depth = parse_debug_depth(tokens);
            ruto::print_search_profile(position, depth);
            continue;
        }
#endif

        if (line.rfind("go", 0) == 0) {
            // GUIから探索開始を要求されたら、指定深さまたは指定時間で探索する。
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
