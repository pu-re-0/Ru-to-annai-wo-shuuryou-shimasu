#include "mate_attraction.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <vector>

namespace ruto {
namespace {

Color other(Color color) {
    return color == Black ? White : Black;
}

int file_of(int square) {
    return square % 9;
}

int rank_of(int square) {
    return square / 9;
}

int chebyshev_distance(int a, int b) {
    return std::max(std::abs(file_of(a) - file_of(b)),
                    std::abs(rank_of(a) - rank_of(b)));
}

bool is_long_range(PieceType type) {
    return type == Lance || type == Bishop || type == Rook ||
           type == PromBishop || type == PromRook;
}

// exact PhiOpen kappa 専用の小さな max-flow 実装。
// グラフは局所的な玉の逃げマスだけで、各マスを in/out 頂点に分割する。
struct FlowEdge {
    int to = 0;
    int rev = 0;
    int cap = 0;
};

class Dinic {
public:
    explicit Dinic(int node_count) : graph_(node_count), level_(node_count), iter_(node_count) {}

    void add_edge(int from, int to, int cap) {
        FlowEdge forward{to, static_cast<int>(graph_[to].size()), cap};
        FlowEdge reverse{from, static_cast<int>(graph_[from].size()), 0};
        graph_[from].push_back(forward);
        graph_[to].push_back(reverse);
    }

    int max_flow(int source, int sink) {
        int flow = 0;
        constexpr int INF = 1'000'000;
        while (build_levels(source, sink)) {
            std::fill(iter_.begin(), iter_.end(), 0);
            while (true) {
                const int pushed = dfs(source, sink, INF);
                if (pushed == 0) {
                    break;
                }
                flow += pushed;
            }
        }
        return flow;
    }

private:
    std::vector<std::vector<FlowEdge>> graph_;
    std::vector<int> level_;
    std::vector<int> iter_;

    bool build_levels(int source, int sink) {
        std::fill(level_.begin(), level_.end(), -1);
        std::vector<int> queue(graph_.size());
        int head = 0;
        int tail = 0;
        level_[source] = 0;
        queue[tail++] = source;
        while (head < tail) {
            const int node = queue[head++];
            for (const FlowEdge& edge : graph_[node]) {
                if (edge.cap > 0 && level_[edge.to] < 0) {
                    level_[edge.to] = level_[node] + 1;
                    queue[tail++] = edge.to;
                }
            }
        }
        return level_[sink] >= 0;
    }

    int dfs(int node, int sink, int flow) {
        if (node == sink) {
            return flow;
        }
        for (int& i = iter_[node]; i < static_cast<int>(graph_[node].size()); ++i) {
            FlowEdge& edge = graph_[node][i];
            if (edge.cap <= 0 || level_[node] >= level_[edge.to]) {
                continue;
            }
            const int pushed = dfs(edge.to, sink, std::min(flow, edge.cap));
            if (pushed == 0) {
                continue;
            }
            edge.cap -= pushed;
            graph_[edge.to][edge.rev].cap += pushed;
            return pushed;
        }
        return 0;
    }
};

}  // namespace

MateAttractionAnalyzer::MateAttractionAnalyzer(MateAttractionConfig config)
    : config_(config) {
    config_.max_checks = std::max(1, config_.max_checks);
    config_.e1_skip = std::max(0, config_.e1_skip);
    config_.nearby_piece_cap = std::max(0, config_.nearby_piece_cap);
    config_.hand_type_cap = std::max(0, config_.hand_type_cap);
    config_.endgame_piece_threshold = std::max(0, config_.endgame_piece_threshold);
    config_.open_kappa_weight = std::max(0, config_.open_kappa_weight);
    config_.open_castle_weight = std::max(0, config_.open_castle_weight);
    config_.open_escape_weight = std::max(0, config_.open_escape_weight);
    config_.open_attack_weight = std::max(0, config_.open_attack_weight);
    config_.open_line_weight = std::max(0, config_.open_line_weight);
    config_.open_future_kappa_weight = std::max(0, config_.open_future_kappa_weight);
    config_.open_future_escape_weight = std::max(0, config_.open_future_escape_weight);
    config_.open_future_attack_weight = std::max(0, config_.open_future_attack_weight);
    config_.open_latent_line_weight = std::max(0, config_.open_latent_line_weight);
    config_.open_future_probe_limit = std::max(1, config_.open_future_probe_limit);
    config_.open_future_depth = std::max(1, config_.open_future_depth);
}

// 終盤用の M-phi 解析。
//
// 攻め側は少数の合法王手候補だけを試す。
// 全応手で phi_fast が下がる、または応手が存在しない王手を「詰みに近い」と見る。
MateAttractionResult MateAttractionAnalyzer::analyze(Position& position) {
    MateAttractionResult result;
    const Color attacker = position.side_to_move();
    const Color defender = other(attacker);

    const PhiComponents before = phi_fast(position, defender);
    result.phi_before = before.phi_fast;
    result.phi_after_worst = before.phi_fast;
    result.e1 = before.e1;
    result.e2 = before.e2;
    result.r_approx = before.r_approx;
    result.phi_fast = before.phi_fast;

    if (before.e1 >= config_.e1_skip) {
        result.status = "safe";
        return result;
    }

    const std::vector<MateAttractionCheckCandidate> checks =
        collect_check_candidates(position);
    if (checks.empty()) {
        result.status = "safe";
        return result;
    }

    int best_m_phi = std::numeric_limits<int>::max();
    int best_phi_after = before.phi_fast;
    std::string best_check = "none";
    std::string best_response = "none";

    for (const MateAttractionCheckCandidate& candidate : checks) {
        ++result.checked_checks;

        UndoState check_undo;
        if (!position.make_move(candidate.move, check_undo)) {
            continue;
        }

        const MoveList responses = position.generate_legal_moves();
        if (responses.empty()) {
            result.status = "mate_now";
            result.m_phi = -before.phi_fast;
            result.best_check = position.move_to_usi(candidate.move);
            result.worst_response = "none";
            result.phi_after_worst = 0;
            position.unmake_move(candidate.move, check_undo);
            return result;
        }

        bool forced_decrease = true;
        int max_delta = std::numeric_limits<int>::min();
        int local_worst_phi = 0;
        std::string local_worst_response = "none";

        for (int i = 0; i < responses.count; ++i) {
            const Move& response = responses.moves[i];
            UndoState response_undo;
            if (!position.make_move(response, response_undo)) {
                continue;
            }
            ++result.checked_responses;

            const PhiComponents after = phi_fast(position, defender);
            const int delta = after.phi_fast - before.phi_fast;
            if (delta > max_delta) {
                max_delta = delta;
                local_worst_phi = after.phi_fast;
                local_worst_response = position.move_to_usi(response);
            }
            position.unmake_move(response, response_undo);

            if (delta >= 0) {
                forced_decrease = false;
                break;
            }
        }

        position.unmake_move(candidate.move, check_undo);

        if (max_delta == std::numeric_limits<int>::min()) {
            continue;
        }

        if (max_delta < best_m_phi) {
            best_m_phi = max_delta;
            best_phi_after = local_worst_phi;
            best_check = position.move_to_usi(candidate.move);
            best_response = local_worst_response;
        }

        if (forced_decrease) {
            result.status = "forced_decrease";
            result.m_phi = max_delta;
            result.best_check = position.move_to_usi(candidate.move);
            result.worst_response = local_worst_response;
            result.phi_after_worst = local_worst_phi;
            return result;
        }
    }

    result.status = "not_forced";
    result.m_phi = best_m_phi == std::numeric_limits<int>::max() ? 0 : best_m_phi;
    result.best_check = best_check;
    result.worst_response = best_response;
    result.phi_after_worst = best_phi_after;
    return result;
}

MateAttractionResult MateAttractionAnalyzer::analyze_for_attacker(Position& position,
                                                                  Color attacker) {
    const Color old_side = position.side_to_move_;
    position.side_to_move_ = attacker;
    MateAttractionResult result = analyze(position);
    position.side_to_move_ = old_side;
    return result;
}

// root ordering 用の軽量な序盤・中盤特徴量セット。
//
// kappa、逃げ道、囲い形、近接攻め圧、ライン圧を個別に調整・確認できるよう、
// あえて成分を分けて返す。
OpeningPotentialComponents
MateAttractionAnalyzer::opening_components(Position& position, Color defender) const {
    OpeningPotentialComponents components;
    if (config_.use_exact_open_kappa) {
        exact_open_escape_metrics(position, defender, components.e1, components.e2,
                                  components.kappa);
    } else {
        components.e1 = count_safe_king_escapes(position, defender);
        components.e2 = count_safe_king_reach_two(position, defender);
        components.kappa = approximate_escape_cut_size(position, defender);
    }
    components.castle = std::min(6, castle_connectivity(position, defender));
    components.escape = components.e1 + components.e2 / 2;
    components.attack = nearby_attack_pressure(position, defender);
    components.line = line_pressure(position, defender);
    if (config_.open_future_kappa_weight > 0 || config_.open_future_escape_weight > 0) {
        future_defense_reserves(position, defender,
                                config_.open_future_kappa_weight > 0,
                                config_.open_future_escape_weight > 0,
                                components.kappa,
                                components.future_kappa,
                                components.future_escape);
    }
    if (config_.open_future_attack_weight > 0) {
        components.future_attack = future_attack_pressure(position, defender);
    }
    if (config_.open_latent_line_weight > 0) {
        components.latent_line = latent_line_pressure(position, defender);
    }
    components.potential =
        std::max(0,
                 config_.open_kappa_weight * components.kappa +
                 config_.open_castle_weight * components.castle +
                 config_.open_escape_weight * components.escape -
                 config_.open_attack_weight * components.attack -
                 config_.open_line_weight * components.line +
                 config_.open_future_kappa_weight * components.future_kappa +
                 config_.open_future_escape_weight * components.future_escape -
                 config_.open_future_attack_weight * components.future_attack -
                 config_.open_latent_line_weight * components.latent_line);
    return components;
}

int MateAttractionAnalyzer::opening_potential(Position& position, Color defender) const {
    return opening_components(position, defender).potential;
}

// M-phi の計算コストを抑えるためのガード。
// 重い王手・応手解析は、詰み筋が現実的で計算も軽い駒数の少ない局面に限定する。
bool MateAttractionAnalyzer::use_endgame_attraction(Position& position) const {
    int non_king_pieces = 0;
    for (int square = 0; square < 81; ++square) {
        const Piece piece = position.board_[square];
        if (piece.type() != Empty && piece.type() != King) {
            ++non_king_pieces;
        }
    }

    int hand_pieces = 0;
    for (int i = 0; i < 8; ++i) {
        hand_pieces += position.black_hand_[i];
        hand_pieces += position.white_hand_[i];
    }

    return non_king_pieces + hand_pieces <= config_.endgame_piece_threshold;
}

// M-phi で使う高速 phi。
// 厳密な詰み探索ではなく、即時逃げ、2 手以内の玉移動範囲、粗い応手資源で近似する。
PhiComponents MateAttractionAnalyzer::phi_fast(Position& position, Color defender) const {
    PhiComponents components;
    components.e1 = count_safe_king_escapes(position, defender);
    components.e2 = count_safe_king_reach_two(position, defender);
    components.r_approx = approximate_response_resources(position, defender, components.e1);
    components.phi_fast = 2 * components.e1 + components.e2 + components.r_approx;
    return components;
}

// 王が 1 手で逃げられそうで、かつ攻撃されていないマス数を数える。
int MateAttractionAnalyzer::count_safe_king_escapes(Position& position, Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    int count = 0;
    for (int dr = -1; dr <= 1; ++dr) {
        for (int df = -1; df <= 1; ++df) {
            if (df == 0 && dr == 0) {
                continue;
            }
            const int file = file_of(king) + df;
            const int rank = rank_of(king) + dr;
            if (!position.is_inside(file, rank)) {
                continue;
            }
            const int to = rank * 9 + file;
            if (is_safe_king_destination(position, defender, king, to)) {
                ++count;
            }
        }
    }
    return count;
}

// 玉が 2 手以内に到達できる安全マス数を数える。
// 完全なゲーム木探索ではなく、局所的な可動性の近似。
int MateAttractionAnalyzer::count_safe_king_reach_two(Position& position, Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    std::array<bool, 81> visited{};
    std::array<int, 81> frontier{};
    std::array<int, 81> next{};
    int frontier_count = 1;
    frontier[0] = king;

    for (int depth = 0; depth < 2; ++depth) {
        int next_count = 0;
        for (int i = 0; i < frontier_count; ++i) {
            const int from = frontier[i];
            for (int dr = -1; dr <= 1; ++dr) {
                for (int df = -1; df <= 1; ++df) {
                    if (df == 0 && dr == 0) {
                        continue;
                    }
                    const int file = file_of(from) + df;
                    const int rank = rank_of(from) + dr;
                    if (!position.is_inside(file, rank)) {
                        continue;
                    }
                    const int to = rank * 9 + file;
                    if (to == king || visited[to]) {
                        continue;
                    }
                    if (!is_safe_king_destination(position, defender, from, to)) {
                        continue;
                    }
                    visited[to] = true;
                    next[next_count++] = to;
                }
            }
        }
        frontier_count = next_count;
        for (int i = 0; i < next_count; ++i) {
            frontier[i] = next[i];
        }
        if (frontier_count == 0) {
            break;
        }
    }

    return static_cast<int>(std::count(visited.begin(), visited.end(), true));
}

// 玉周辺の守備資源。近くの味方駒と持ち駒種類数で粗く見る。
int MateAttractionAnalyzer::approximate_response_resources(Position& position, Color defender,
                                                           int e1) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    int nearby = 0;
    for (int square = 0; square < 81; ++square) {
        const Piece piece = position.board_[square];
        if (piece.type() == Empty || piece.type() == King || piece.color() != defender) {
            continue;
        }
        if (chebyshev_distance(square, king) <= 2) {
            ++nearby;
        }
    }
    nearby = std::min(nearby, config_.nearby_piece_cap);

    const auto& hand = defender == Black ? position.black_hand_ : position.white_hand_;
    int hand_types = 0;
    for (int i = 0; i < 8; ++i) {
        if (hand[i] > 0) {
            ++hand_types;
        }
    }
    hand_types = std::min(hand_types, config_.hand_type_cap);

    return e1 + nearby + hand_types;
}

// 旧来の軽量 kappa 近似。
// exact min-cut グラフを作らず、局所逃げマスをどれだけ塞ぐ必要があるかを推定する。
int MateAttractionAnalyzer::approximate_escape_cut_size(Position& position,
                                                        Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    int safe_ring = 0;
    int outer_exits = 0;
    std::array<bool, 81> counted_outer{};
    for (int dr = -1; dr <= 1; ++dr) {
        for (int df = -1; df <= 1; ++df) {
            if (df == 0 && dr == 0) {
                continue;
            }
            const int file = file_of(king) + df;
            const int rank = rank_of(king) + dr;
            if (!position.is_inside(file, rank)) {
                continue;
            }
            const int ring_square = rank * 9 + file;
            if (!is_safe_king_destination(position, defender, king, ring_square)) {
                continue;
            }

            ++safe_ring;
            for (int outer_dr = -1; outer_dr <= 1; ++outer_dr) {
                for (int outer_df = -1; outer_df <= 1; ++outer_df) {
                    if (outer_df == 0 && outer_dr == 0) {
                        continue;
                    }
                    const int outer_file = file + outer_df;
                    const int outer_rank = rank + outer_dr;
                    if (!position.is_inside(outer_file, outer_rank)) {
                        continue;
                    }
                    const int outer_square = outer_rank * 9 + outer_file;
                    if (outer_square == king || counted_outer[outer_square]) {
                        continue;
                    }
                    if (is_safe_king_destination(position, defender, ring_square, outer_square)) {
                        counted_outer[outer_square] = true;
                        ++outer_exits;
                    }
                }
            }
        }
    }

    // これは kappa の最終定義ではなく、軽量な近似値。
    // exact 版の考え方:
    //   1. 守備側玉の周囲に局所的な逃げグラフを作る。
    //   2. 各マスを in/out 頂点に分割し、頂点容量を 1 にする。
    //   3. 合法で安全な玉移動を INF 容量で接続する。
    //   4. 玉から隣接安全マスへ source を張り、境界・安全逃げ領域から sink へ張る。
    //   5. Dinic などの max-flow/min-cut で、玉を封じるのに必要な最小マス数を得る。
    // 近似版を差し替えやすいよう、この関数境界は維持する。
    return std::min(4, safe_ring + outer_exits / 2);
}

// cut size だけが必要な呼び出し元向けの exact kappa ラッパー。
int MateAttractionAnalyzer::exact_escape_cut_size(Position& position, Color defender) const {
    int e1 = 0;
    int e2 = 0;
    int kappa = 0;
    exact_open_escape_metrics(position, defender, e1, e2, kappa);
    return kappa;
}

// PhiOpen 用の exact な局所逃げ指標。
//
// kappa は、安全な玉逃げマス上の頂点 min-cut:
// - source は玉から距離 1 の安全マスへ接続する
// - sink は距離 2 の境界安全マスから接続する
// - 各マスは in/out 分割により容量 1 にする
// 同じ局所安全移動キャッシュを e1/e2 にも使い、盤面書き換えの重複を避ける。
void MateAttractionAnalyzer::exact_open_escape_metrics(Position& position, Color defender,
                                                       int& e1, int& e2, int& kappa) const {
    e1 = 0;
    e2 = 0;
    kappa = 0;
    const int king = position.king_square(defender);
    if (king < 0) {
        return;
    }

    constexpr int SquareCount = 81;
    constexpr int INF = 1000;

    std::array<bool, SquareCount> safe_from_king{};
    std::array<std::array<std::int8_t, SquareCount>, SquareCount> safe_transition{};
    for (auto& row : safe_transition) {
        row.fill(-1);
    }

    for (int square = 0; square < SquareCount; ++square) {
        if (square == king || chebyshev_distance(square, king) > 2) {
            continue;
        }
        safe_from_king[square] = is_safe_king_destination(position, defender, king, square);
        if (chebyshev_distance(square, king) == 1 && safe_from_king[square]) {
            ++e1;
        }
    }

    auto safe_move = [&](int from, int to) {
        if (from == king) {
            return safe_from_king[to];
        }
        std::int8_t& cached = safe_transition[from][to];
        if (cached < 0) {
            cached = is_safe_king_destination(position, defender, from, to) ? 1 : 0;
        }
        return cached != 0;
    };

    std::array<bool, SquareCount> visited{};
    std::array<int, SquareCount> frontier{};
    std::array<int, SquareCount> next{};
    int frontier_count = 1;
    frontier[0] = king;
    for (int depth = 0; depth < 2; ++depth) {
        int next_count = 0;
        for (int i = 0; i < frontier_count; ++i) {
            const int from = frontier[i];
            for (int dr = -1; dr <= 1; ++dr) {
                for (int df = -1; df <= 1; ++df) {
                    if (df == 0 && dr == 0) {
                        continue;
                    }
                    const int file = file_of(from) + df;
                    const int rank = rank_of(from) + dr;
                    if (!position.is_inside(file, rank)) {
                        continue;
                    }
                    const int to = rank * 9 + file;
                    if (to == king || visited[to] || chebyshev_distance(to, king) > 2 ||
                        !safe_move(from, to)) {
                        continue;
                    }
                    visited[to] = true;
                    next[next_count++] = to;
                }
            }
        }
        frontier_count = next_count;
        for (int i = 0; i < next_count; ++i) {
            frontier[i] = next[i];
        }
        if (frontier_count == 0) {
            break;
        }
    }
    e2 = static_cast<int>(std::count(visited.begin(), visited.end(), true));

    std::array<int, SquareCount> local_index{};
    local_index.fill(-1);
    std::array<int, SquareCount> local_squares{};
    std::array<bool, SquareCount> source_ring{};
    std::array<bool, SquareCount> boundary{};
    int local_count = 0;

    for (int square = 0; square < SquareCount; ++square) {
        if (square == king) {
            continue;
        }
        const int distance = chebyshev_distance(square, king);
        if (distance < 1 || distance > 2) {
            continue;
        }
        if (!safe_from_king[square]) {
            continue;
        }
        local_index[square] = local_count;
        local_squares[local_count++] = square;
        source_ring[square] = distance == 1;
        boundary[square] = distance == 2;
    }

    const int source = local_count * 2;
    const int sink = source + 1;
    auto in_node = [&](int square) { return local_index[square] * 2; };
    auto out_node = [&](int square) { return local_index[square] * 2 + 1; };

    Dinic graph(sink + 1);
    for (int i = 0; i < local_count; ++i) {
        const int square = local_squares[i];
        graph.add_edge(in_node(square), out_node(square), 1);
        if (source_ring[square]) {
            graph.add_edge(source, in_node(square), INF);
        }
        if (boundary[square]) {
            graph.add_edge(out_node(square), sink, INF);
        }
    }

    const int directions[][2] = {
        {-1, -1}, {0, -1}, {1, -1},
        {-1, 0},           {1, 0},
        {-1, 1},  {0, 1},  {1, 1},
    };
    for (int i = 0; i < local_count; ++i) {
        const int from = local_squares[i];
        for (const auto& direction : directions) {
            const int file = file_of(from) + direction[0];
            const int rank = rank_of(from) + direction[1];
            if (!position.is_inside(file, rank)) {
                continue;
            }
            const int to = rank * 9 + file;
            if (local_index[to] < 0) {
                continue;
            }
            if (safe_move(from, to)) {
                graph.add_edge(out_node(from), in_node(to), INF);
            }
        }
    }

    kappa = std::min(4, graph.max_flow(source, sink));
}

// 玉周辺にある守備側駒の局所的な密度。
int MateAttractionAnalyzer::castle_connectivity(Position& position, Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    std::array<int, 16> nearby{};
    int count = 0;
    for (int square = 0; square < 81; ++square) {
        const Piece piece = position.board_[square];
        if (piece.type() == Empty || piece.type() == King || piece.color() != defender) {
            continue;
        }
        if (chebyshev_distance(square, king) <= 2 && count < static_cast<int>(nearby.size())) {
            nearby[count++] = square;
        }
    }

    int links = 0;
    for (int i = 0; i < count; ++i) {
        for (int j = i + 1; j < count; ++j) {
            if (chebyshev_distance(nearby[i], nearby[j]) <= 1) {
                ++links;
            }
        }
    }
    return links;
}

int MateAttractionAnalyzer::escape_value(Position& position, Color defender) const {
    return count_safe_king_escapes(position, defender) +
           count_safe_king_reach_two(position, defender) / 2;
}

MateAttractionAnalyzer::FutureDefenseValues
MateAttractionAnalyzer::future_defense_values(Position& position, Color defender,
                                              bool need_kappa, bool need_escape) const {
    FutureDefenseValues values;
    if (need_kappa) {
        values.kappa = config_.use_exact_open_kappa
            ? exact_escape_cut_size(position, defender)
            : approximate_escape_cut_size(position, defender);
    }
    if (need_escape) {
        values.escape = escape_value(position, defender);
    }
    values.danger = future_defense_danger_score(position, defender);
    return values;
}

int MateAttractionAnalyzer::future_defense_danger_score(Position& position,
                                                        Color defender) const {
    // 逃げ場だけ増えても、飛び利きや近接圧が残る受けは次に悪化しやすい。
    // 守備側 minimax では、この値が小さい局面を「本当に良い受け」として扱う。
    return nearby_attack_pressure(position, defender) +
           line_pressure(position, defender) +
           raw_latent_line_pressure(position, defender);
}

int MateAttractionAnalyzer::future_defense_score(const FutureDefenseValues& values,
                                                 bool need_kappa,
                                                 bool need_escape) const {
    int score = 0;
    if (need_kappa) {
        score += values.kappa * 8;
    }
    if (need_escape) {
        score += values.escape * 2;
    }
    score -= std::min(8, values.danger);
    return score;
}

// 玉周辺に影響する手だけを拾う、PhiOpen 将来成分用の局所候補生成。
MoveList MateAttractionAnalyzer::local_future_moves(Position& position, Color mover,
                                                    int king, int radius) const {
    const Color old_side = position.side_to_move_;
    position.side_to_move_ = mover;
    const MoveList pseudo_moves = position.generate_pseudo_legal_moves();
    position.side_to_move_ = old_side;

    MoveList moves;
    for (int i = 0; i < pseudo_moves.count; ++i) {
        const Move& move = pseudo_moves.moves[i];
        if (move.to < 0 || move.to >= 81) {
            continue;
        }
        const bool to_near_king = chebyshev_distance(move.to, king) <= radius;
        const bool from_near_king =
            !move.is_drop() && move.from >= 0 && move.from < 81 &&
            chebyshev_distance(move.from, king) <= radius + 1;
        if (to_near_king || from_near_king) {
            moves.push(move);
        }
    }
    return moves;
}

// 守備側が次に kappa / escape をどれだけ回復できるかを、同じ局所候補でまとめて見る。
void MateAttractionAnalyzer::future_defense_reserves(Position& position, Color defender,
                                                     bool need_kappa, bool need_escape,
                                                     int current_kappa,
                                                     int& future_kappa,
                                                     int& future_escape) const {
    future_kappa = 0;
    future_escape = 0;
    const int king = position.king_square(defender);
    if (king < 0) {
        return;
    }

    const int current_escape = need_escape ? escape_value(position, defender) : 0;
    if (config_.open_future_depth > 1) {
        const FutureDefenseValues values =
            future_defense_search(position, defender, need_kappa, need_escape,
                                  config_.open_future_depth, -100000, 100000);
        if (need_kappa) {
            future_kappa = std::min(4, std::max(0, values.kappa - current_kappa));
        }
        if (need_escape) {
            future_escape = std::min(8, std::max(0, values.escape - current_escape));
        }
        return;
    }

    const MoveList moves = local_future_moves(position, defender, king, 3);
    const Color old_side = position.side_to_move_;
    position.side_to_move_ = defender;
    int checked = 0;
    const int check_limit = config_.open_future_probe_limit;
    for (int i = 0; i < moves.count && checked < check_limit; ++i) {
        const Move& move = moves.moves[i];
        if (!position.is_legal_candidate(move, true)) {
            continue;
        }
        ++checked;
        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }
        if (need_kappa) {
            const int next_kappa = config_.use_exact_open_kappa
                ? exact_escape_cut_size(position, defender)
                : approximate_escape_cut_size(position, defender);
            future_kappa = std::max(future_kappa,
                                    next_kappa - current_kappa);
        }
        if (need_escape) {
            future_escape = std::max(future_escape,
                                     escape_value(position, defender) - current_escape);
        }
        position.unmake_move(move, undo);
    }
    position.side_to_move_ = old_side;
    future_kappa = std::min(4, future_kappa);
    future_escape = std::min(8, future_escape);
}

MateAttractionAnalyzer::FutureDefenseValues
MateAttractionAnalyzer::future_defense_search(Position& position, Color defender,
                                              bool need_kappa, bool need_escape,
                                              int depth, int alpha, int beta) const {
    const FutureDefenseValues current =
        future_defense_values(position, defender, need_kappa, need_escape);
    if (depth <= 0) {
        return current;
    }

    const int king = position.king_square(defender);
    if (king < 0) {
        return current;
    }

    const Color mover = position.side_to_move_;
    const bool maximizing = mover == defender;
    const MoveList moves = local_future_moves(position, mover, king, 3);

    struct ScoredCandidate {
        Move move;
        int score = 0;
    };
    std::array<ScoredCandidate, MaxMoves> candidates{};
    int candidate_count = 0;
    int checked = 0;
    for (int i = 0; i < moves.count && checked < config_.open_future_probe_limit; ++i) {
        const Move& move = moves.moves[i];
        if (!position.is_legal_candidate(move, true)) {
            continue;
        }
        ++checked;
        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }
        const FutureDefenseValues values =
            future_defense_values(position, defender, need_kappa, need_escape);
        position.unmake_move(move, undo);
        candidates[candidate_count++] = ScoredCandidate{
            move,
            future_defense_score(values, need_kappa, need_escape),
        };
    }
    if (candidate_count == 0) {
        return current;
    }

    std::stable_sort(candidates.begin(), candidates.begin() + candidate_count,
                     [maximizing](const ScoredCandidate& left,
                                  const ScoredCandidate& right) {
                         return maximizing
                             ? left.score > right.score
                             : left.score < right.score;
                     });

    const int branch_limit = depth <= 2
        ? std::min(candidate_count, std::min(config_.open_future_probe_limit, 6))
        : std::min(candidate_count, std::min(config_.open_future_probe_limit, 2));

    FutureDefenseValues best = current;
    int best_score = future_defense_score(best, need_kappa, need_escape);
    for (int i = 0; i < branch_limit; ++i) {
        const Move& move = candidates[i].move;
        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }
        const FutureDefenseValues values =
            future_defense_search(position, defender, need_kappa, need_escape,
                                  depth - 1, alpha, beta);
        position.unmake_move(move, undo);
        const int score = future_defense_score(values, need_kappa, need_escape);

        if (maximizing) {
            if (score > best_score) {
                best = values;
                best_score = score;
            }
            alpha = std::max(alpha, best_score);
        } else {
            if (score < best_score) {
                best = values;
                best_score = score;
            }
            beta = std::min(beta, best_score);
        }
        if (alpha >= beta) {
            break;
        }
    }
    return best;
}

int MateAttractionAnalyzer::attack_pressure_from_square(Position& position, Color attacker,
                                                        PieceType type, int square,
                                                        int defender_king) const {
    if (square < 0 || square >= 81) {
        return 0;
    }

    int pressure = 0;
    const int distance = chebyshev_distance(square, defender_king);
    if (distance <= 4) {
        int weight = 1;
        if (type == Rook || type == Bishop || type == PromRook || type == PromBishop) {
            weight = 3;
        } else if (type == Gold || type == Silver ||
                   type == PromPawn || type == PromLance ||
                   type == PromKnight || type == PromSilver) {
            weight = 2;
        }
        pressure += std::max(1, 5 - distance) * weight;
    }

    for (int dr = -2; dr <= 2; ++dr) {
        for (int df = -2; df <= 2; ++df) {
            const int file = file_of(defender_king) + df;
            const int rank = rank_of(defender_king) + dr;
            if (!position.is_inside(file, rank)) {
                continue;
            }
            const int target = rank * 9 + file;
            if (position.attacks_square_from(square, Piece{attacker, type}, target)) {
                pressure += chebyshev_distance(target, defender_king) <= 1 ? 3 : 1;
            }
        }
    }
    return pressure;
}

int MateAttractionAnalyzer::future_attack_state_score(Position& position, Color defender,
                                                      int base_escape) const {
    const int attack = nearby_attack_pressure(position, defender);
    const int line = line_pressure(position, defender);
    const int latent = raw_latent_line_pressure(position, defender);
    const int escape_loss = std::max(0, base_escape - escape_value(position, defender));

    // 局所 minimax の葉で浅い attack だけに戻ると、玉を狭くする好手を見落とす。
    // ここでは「今の利き」「通っている筋」「次に通りそうな筋」「逃げ場の減少」をまとめて見る。
    return std::min(24, attack + line + latent + escape_loss * 2);
}

int MateAttractionAnalyzer::static_future_attack_move_score(Position& position,
                                                            const Move& move,
                                                            Color mover,
                                                            Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0 || move.to < 0 || move.to >= 81) {
        return 0;
    }

    const Color attacker = other(defender);
    if (mover != attacker) {
        // 守備側の候補ソートは「攻めを消しそうな手」を先に読むための軽い近似に留める。
        // 葉では複合評価を使うので、ここで着手後局面を作って再評価しない。
        int score = 12;
        const int distance = chebyshev_distance(move.to, king);
        score -= std::max(0, 4 - distance) * 2;
        if (position.board_[move.to].type() != Empty &&
            position.board_[move.to].color() == attacker) {
            score -= 4;
        }
        return std::max(0, score);
    }

    PieceType type = move.drop_type;
    if (!move.is_drop()) {
        if (move.from < 0 || move.from >= 81) {
            return 0;
        }
        const Piece piece = position.board_[move.from];
        if (piece.type() == Empty || piece.color() != attacker) {
            return 0;
        }
        type = move.promote ? position.promote(piece.type()) : piece.type();
    }

    int score = attack_pressure_from_square(position, attacker, type, move.to, king);
    if (is_long_range(type)) {
        const int from_distance = move.is_drop() || move.from < 0 || move.from >= 81
            ? 9
            : chebyshev_distance(move.from, king);
        const int to_distance = chebyshev_distance(move.to, king);
        if (to_distance < from_distance) {
            score += 2;
        }
        if (file_of(move.to) == file_of(king) ||
            rank_of(move.to) == rank_of(king) ||
            std::abs(file_of(move.to) - file_of(king)) ==
                std::abs(rank_of(move.to) - rank_of(king))) {
            score += 2;
        }
    }
    if (position.board_[move.to].type() != Empty &&
        position.board_[move.to].color() == defender) {
        score += 2;
    }
    return std::min(24, score);
}

int MateAttractionAnalyzer::future_attack_search(Position& position, Color defender,
                                                 int base_escape, int depth,
                                                 int alpha, int beta) const {
    const int current = future_attack_state_score(position, defender, base_escape);
    if (depth <= 0) {
        return current;
    }

    const int king = position.king_square(defender);
    if (king < 0) {
        return current;
    }

    const Color mover = position.side_to_move_;
    const Color attacker = other(defender);
    const bool maximizing = mover == attacker;
    const MoveList moves = local_future_moves(position, mover, king, 4);

    struct ScoredCandidate {
        Move move;
        int score = 0;
    };
    std::array<ScoredCandidate, MaxMoves> candidates{};
    int candidate_count = 0;
    int checked = 0;
    for (int i = 0; i < moves.count && checked < config_.open_future_probe_limit; ++i) {
        const Move& move = moves.moves[i];
        if (!position.is_legal_candidate(move, true)) {
            continue;
        }
        ++checked;
        candidates[candidate_count++] = ScoredCandidate{
            move,
            static_future_attack_move_score(position, move, mover, defender),
        };
    }
    if (candidate_count == 0) {
        return current;
    }

    std::stable_sort(candidates.begin(), candidates.begin() + candidate_count,
                     [maximizing](const ScoredCandidate& left,
                                  const ScoredCandidate& right) {
                         return maximizing
                             ? left.score > right.score
                             : left.score < right.score;
                     });

    const int branch_limit = depth <= 2
        ? std::min(candidate_count, std::min(config_.open_future_probe_limit, 6))
        : std::min(candidate_count, std::min(config_.open_future_probe_limit, 2));

    int best = maximizing ? current : current;
    for (int i = 0; i < branch_limit; ++i) {
        const Move& move = candidates[i].move;
        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }
        const int score = future_attack_search(position, defender, base_escape,
                                               depth - 1, alpha, beta);
        position.unmake_move(move, undo);

        if (maximizing) {
            best = std::max(best, score);
            alpha = std::max(alpha, best);
        } else {
            best = std::min(best, score);
            beta = std::min(beta, best);
        }
        if (alpha >= beta) {
            break;
        }
    }
    return best;
}

// 攻め側が数手先までに玉周辺へ利きを増やせる量。
int MateAttractionAnalyzer::future_attack_pressure(Position& position, Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    if (config_.open_future_depth > 1) {
        const int base_escape = escape_value(position, defender);
        return std::min(24, future_attack_search(position, defender,
                                                 base_escape,
                                                 config_.open_future_depth, 0, 24));
    }

    const Color attacker = other(defender);
    const MoveList moves = local_future_moves(position, attacker, king, 4);
    int best = 0;
    int checked = 0;
    for (int i = 0; i < moves.count && checked < config_.open_future_probe_limit; ++i) {
        const Move& move = moves.moves[i];
        PieceType type = move.drop_type;
        if (!move.is_drop()) {
            if (move.from < 0 || move.from >= 81) {
                continue;
            }
            const Piece piece = position.board_[move.from];
            if (piece.type() == Empty || piece.color() != attacker) {
                continue;
            }
            type = move.promote ? position.promote(piece.type()) : piece.type();
        }
        ++checked;
        best = std::max(best, attack_pressure_from_square(position, attacker, type,
                                                          move.to, king));
    }
    return std::min(24, best);
}

int MateAttractionAnalyzer::latent_line_search(Position& position, Color defender,
                                               int depth, int alpha, int beta) const {
    const int current = raw_latent_line_pressure(position, defender);
    if (depth <= 0) {
        return current;
    }

    const int king = position.king_square(defender);
    if (king < 0) {
        return current;
    }

    const Color mover = position.side_to_move_;
    const Color attacker = other(defender);
    const bool maximizing = mover == attacker;
    const MoveList moves = local_future_moves(position, mover, king, 4);

    struct ScoredCandidate {
        Move move;
        int score = 0;
    };
    std::array<ScoredCandidate, MaxMoves> candidates{};
    int candidate_count = 0;
    int checked = 0;
    for (int i = 0; i < moves.count && checked < config_.open_future_probe_limit; ++i) {
        const Move& move = moves.moves[i];
        if (!position.is_legal_candidate(move, true)) {
            continue;
        }
        ++checked;
        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }
        const int score = raw_latent_line_pressure(position, defender);
        position.unmake_move(move, undo);
        candidates[candidate_count++] = ScoredCandidate{move, score};
    }
    if (candidate_count == 0) {
        return current;
    }

    std::stable_sort(candidates.begin(), candidates.begin() + candidate_count,
                     [maximizing](const ScoredCandidate& left,
                                  const ScoredCandidate& right) {
                         return maximizing
                             ? left.score > right.score
                             : left.score < right.score;
                     });

    const int branch_limit = depth <= 2
        ? std::min(candidate_count, std::min(config_.open_future_probe_limit, 6))
        : std::min(candidate_count, std::min(config_.open_future_probe_limit, 2));

    int best = current;
    for (int i = 0; i < branch_limit; ++i) {
        const Move& move = candidates[i].move;
        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }
        const int score = latent_line_search(position, defender, depth - 1, alpha, beta);
        position.unmake_move(move, undo);

        if (maximizing) {
            best = std::max(best, score);
            alpha = std::max(alpha, best);
        } else {
            best = std::min(best, score);
            beta = std::min(beta, best);
        }
        if (alpha >= beta) {
            break;
        }
    }
    return best;
}

int MateAttractionAnalyzer::latent_line_pressure(Position& position, Color defender) const {
    if (config_.open_future_depth > 1) {
        return std::min(24, latent_line_search(position, defender,
                                               config_.open_future_depth, 0, 24));
    }
    return raw_latent_line_pressure(position, defender);
}

// 今はまだ通っていないが、守備駒をどかすと通りそうな飛び利き。
int MateAttractionAnalyzer::raw_latent_line_pressure(Position& position, Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    const Color attacker = other(defender);
    const int directions[][2] = {
        {-1, -1}, {0, -1}, {1, -1},
        {-1, 0},           {1, 0},
        {-1, 1},  {0, 1},  {1, 1},
    };

    int pressure = 0;
    for (const auto& direction : directions) {
        int file = file_of(king) + direction[0];
        int rank = rank_of(king) + direction[1];
        int first_defender = -1;
        int defender_blockers = 0;
        while (position.is_inside(file, rank)) {
            const int square = rank * 9 + file;
            const Piece piece = position.board_[square];
            if (piece.type() != Empty) {
                if (piece.color() == defender) {
                    ++defender_blockers;
                    if (defender_blockers == 1) {
                        first_defender = square;
                    } else if (defender_blockers > 2) {
                        break;
                    }
                } else if (piece.color() == attacker) {
                    if (position.is_pin_slider(piece.type(), attacker,
                                               direction[0], direction[1])) {
                        if (defender_blockers == 1) {
                            pressure += position.is_square_attacked(first_defender, attacker)
                                ? 7
                                : 3;
                        } else if (defender_blockers == 2) {
                            pressure += 2;
                        }
                    }
                    break;
                }
            }
            file += direction[0];
            rank += direction[1];
        }
    }
    return std::min(24, pressure);
}

// 守備側玉の近くにある攻め駒の圧力。
// 戦術的・局所的な指標として、大駒と近い駒を重く数える。
int MateAttractionAnalyzer::nearby_attack_pressure(Position& position, Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    const Color attacker = other(defender);
    int pressure = 0;
    for (int square = 0; square < 81; ++square) {
        const Piece piece = position.board_[square];
        if (piece.type() == Empty || piece.color() != attacker) {
            continue;
        }
        const int distance = chebyshev_distance(square, king);
        if (distance > 4) {
            continue;
        }
        int weight = 1;
        if (piece.type() == Rook || piece.type() == Bishop ||
            piece.type() == PromRook || piece.type() == PromBishop) {
            weight = 3;
        } else if (piece.type() == Gold || piece.type() == Silver ||
                   piece.type() == PromPawn || piece.type() == PromLance ||
                   piece.type() == PromKnight || piece.type() == PromSilver) {
            weight = 2;
        }
        pressure += std::max(1, 5 - distance) * weight;
    }
    return std::min(24, pressure);
}

// 守備側玉から伸びる利き筋上の長射程圧力。
// 遮蔽物なしの飛び利きは、守備駒 1 枚越しの飛び利きより強く見る。
int MateAttractionAnalyzer::line_pressure(Position& position, Color defender) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 0;
    }

    const Color attacker = other(defender);
    const int directions[][2] = {
        {-1, -1}, {0, -1}, {1, -1},
        {-1, 0},           {1, 0},
        {-1, 1},  {0, 1},  {1, 1},
    };
    int pressure = 0;
    for (const auto& direction : directions) {
        int file = file_of(king) + direction[0];
        int rank = rank_of(king) + direction[1];
        int blockers = 0;
        while (position.is_inside(file, rank)) {
            const int square = rank * 9 + file;
            const Piece piece = position.board_[square];
            if (piece.type() != Empty) {
                if (piece.color() == defender) {
                    ++blockers;
                    if (blockers > 1) {
                        break;
                    }
                } else if (piece.color() == attacker) {
                    if (position.is_pin_slider(piece.type(), attacker, direction[0], direction[1])) {
                        pressure += blockers == 0 ? 8 : 3;
                    }
                    break;
                }
            }
            file += direction[0];
            rank += direction[1];
        }
    }
    return pressure;
}

// 盤面上で守備側玉を一時的に移動し、移動先が攻撃されているかを調べる。
// 玉の合法手一覧を丸ごと生成せずに、安全マス判定を行うための関数。
bool MateAttractionAnalyzer::is_safe_king_destination(Position& position, Color defender,
                                                      int from, int to) const {
    if (from < 0 || from >= 81 || to < 0 || to >= 81) {
        return false;
    }

    const int actual_king_square = position.king_square(defender);
    if (actual_king_square < 0) {
        return false;
    }

    const Piece king = position.board_[actual_king_square];
    const Piece target = position.board_[to];
    if (king.type() != King || king.color() != defender) {
        return false;
    }
    if (target.type() != Empty && target.color() == defender) {
        return false;
    }
    if (target.type() == King) {
        return false;
    }

    const std::int8_t old_black_king = position.black_king_square_;
    const std::int8_t old_white_king = position.white_king_square_;
    const Piece old_actual = position.board_[actual_king_square];
    const Piece old_from = position.board_[from];
    const Piece old_to = position.board_[to];
    position.board_[actual_king_square] = Piece{};
    position.board_[from] = Piece{};
    position.board_[to] = king;
    if (defender == Black) {
        position.black_king_square_ = static_cast<std::int8_t>(to);
    } else {
        position.white_king_square_ = static_cast<std::int8_t>(to);
    }

    const bool safe = !position.is_square_attacked(to, other(defender));

    position.board_[actual_king_square] = old_actual;
    position.board_[from] = old_from;
    position.board_[to] = old_to;
    position.black_king_square_ = old_black_king;
    position.white_king_square_ = old_white_king;
    return safe;
}

// M-phi 用の王手候補を作り、優先順に並べる。
// あり得そうな王手だけを生成し、その後で合法性と実際に王手かどうかを検証する。
std::vector<MateAttractionCheckCandidate>
MateAttractionAnalyzer::collect_check_candidates(Position& position) const {
    std::vector<MateAttractionCheckCandidate> candidates;
    const Color attacker = position.side_to_move();
    const Color defender = other(attacker);
    const int defender_king = position.king_square(defender);
    if (defender_king < 0) {
        return candidates;
    }

    const MoveList moves = generate_check_candidate_moves(position, attacker, defender_king);
    for (int i = 0; i < moves.count; ++i) {
        const Move& move = moves.moves[i];
        if (!position.is_legal_candidate(move, true)) {
            continue;
        }
        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }
        const bool gives_check = position.is_in_check(defender);
        position.unmake_move(move, undo);
        if (!gives_check) {
            continue;
        }
        candidates.push_back(MateAttractionCheckCandidate{
            move,
            check_order_score(position, move, attacker, defender_king),
        });
    }

    std::sort(candidates.begin(), candidates.end(),
              [](const MateAttractionCheckCandidate& left,
                 const MateAttractionCheckCandidate& right) {
                  return left.score > right.score;
              });
    if (static_cast<int>(candidates.size()) > config_.max_checks) {
        candidates.resize(config_.max_checks);
    }
    return candidates;
}

// 全合法手を走査せず、王手候補を直接生成する。
MoveList MateAttractionAnalyzer::generate_check_candidate_moves(Position& position,
                                                                Color attacker,
                                                                int defender_king) const {
    MoveList moves;
    add_board_check_candidate_moves(position, moves, attacker);
    add_drop_check_candidate_moves(position, moves, attacker, defender_king);
    return moves;
}

// 盤上の駒を動かして王手になり得る手を生成する。
void MateAttractionAnalyzer::add_board_check_candidate_moves(Position& position,
                                                             MoveList& moves,
                                                             Color attacker) const {
    for (int square = 0; square < 81; ++square) {
        const Piece piece = position.board_[square];
        if (piece.type() == Empty || piece.color() != attacker) {
            continue;
        }

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                position.add_step_move(moves, square, 0, forward);
                break;
            case Lance:
                position.add_slide_moves(moves, square, 0, forward);
                break;
            case Knight:
                position.add_step_move(moves, square, -1, forward * 2);
                position.add_step_move(moves, square, 1, forward * 2);
                break;
            case Silver:
                position.add_step_move(moves, square, -1, forward);
                position.add_step_move(moves, square, 0, forward);
                position.add_step_move(moves, square, 1, forward);
                position.add_step_move(moves, square, -1, -forward);
                position.add_step_move(moves, square, 1, -forward);
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                position.add_step_move(moves, square, -1, forward);
                position.add_step_move(moves, square, 0, forward);
                position.add_step_move(moves, square, 1, forward);
                position.add_step_move(moves, square, -1, 0);
                position.add_step_move(moves, square, 1, 0);
                position.add_step_move(moves, square, 0, -forward);
                break;
            case Bishop:
            case PromBishop:
                position.add_slide_moves(moves, square, -1, -1);
                position.add_slide_moves(moves, square, -1, 1);
                position.add_slide_moves(moves, square, 1, -1);
                position.add_slide_moves(moves, square, 1, 1);
                if (piece.type() == PromBishop) {
                    position.add_step_move(moves, square, -1, 0);
                    position.add_step_move(moves, square, 1, 0);
                    position.add_step_move(moves, square, 0, -1);
                    position.add_step_move(moves, square, 0, 1);
                }
                break;
            case Rook:
            case PromRook:
                position.add_slide_moves(moves, square, -1, 0);
                position.add_slide_moves(moves, square, 1, 0);
                position.add_slide_moves(moves, square, 0, -1);
                position.add_slide_moves(moves, square, 0, 1);
                if (piece.type() == PromRook) {
                    position.add_step_move(moves, square, -1, -1);
                    position.add_step_move(moves, square, -1, 1);
                    position.add_step_move(moves, square, 1, -1);
                    position.add_step_move(moves, square, 1, 1);
                }
                break;
            case King:
                position.add_step_move(moves, square, -1, -1);
                position.add_step_move(moves, square, -1, 0);
                position.add_step_move(moves, square, -1, 1);
                position.add_step_move(moves, square, 0, -1);
                position.add_step_move(moves, square, 0, 1);
                position.add_step_move(moves, square, 1, -1);
                position.add_step_move(moves, square, 1, 0);
                position.add_step_move(moves, square, 1, 1);
                break;
            default:
                break;
        }
    }
}

// 守備側玉へ直接利く打ち手を生成する。
void MateAttractionAnalyzer::add_drop_check_candidate_moves(Position& position,
                                                            MoveList& moves,
                                                            Color attacker,
                                                            int defender_king) const {
    const auto& hand = attacker == Black ? position.black_hand_ : position.white_hand_;
    const PieceType drop_types[] = {
        Pawn, Lance, Knight, Silver, Gold, Bishop, Rook,
    };

    for (PieceType type : drop_types) {
        const int index = position.hand_index(type);
        if (index < 0 || hand[index] == 0) {
            continue;
        }
        for (int square = 0; square < 81; ++square) {
            if (position.board_[square].type() != Empty) {
                continue;
            }
            Move move{-1, square, type, false};
            if (position.violates_drop_rules(move)) {
                continue;
            }
            if (!position.attacks_square_from(square, Piece{attacker, type}, defender_king)) {
                continue;
            }
            moves.push(move);
        }
    }
}

// M-phi が応手探索コストを払う前に、王手候補を並べるためのキー。
int MateAttractionAnalyzer::check_order_score(const Position& position, const Move& move,
                                              Color attacker, int defender_king) const {
    int score = 0;
    PieceType moved_type = move.drop_type;
    const int check_square = move.to;

    if (!move.is_drop() && move.from >= 0 && move.from < 81) {
        moved_type = position.board_[move.from].type();
        const Piece captured = position.board_[move.to];
        if (captured.type() != Empty) {
            score += 1000 + position.piece_value(captured.type());
        }
    }

    if (move.promote) {
        score += 600;
        moved_type = position.promote(moved_type);
    }
    if (move.is_drop()) {
        score += 120;
    }
    if (is_long_range(moved_type)) {
        score += 80;
    }
    score += std::max(0, 80 - chebyshev_distance(check_square, defender_king) * 12);
    score += attacker == Black ? 1 : 0;
    return score;
}

}  // namespace ruto
