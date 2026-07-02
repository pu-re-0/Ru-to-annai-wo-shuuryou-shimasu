#pragma once

#include <string>
#include <vector>

#include "position.hpp"

namespace ruto {

// Mate Attraction の調整パラメータ。
//
// 終盤用の項目は、重めの M-phi 王手探索を制御する。
// PhiOpen 系の項目は、終盤以外で使う軽量な root ordering スコアを制御する。
struct MateAttractionConfig {
    int max_checks = 4;
    int e1_skip = 4;
    int nearby_piece_cap = 4;
    int hand_type_cap = 4;
    int endgame_piece_threshold = 20;
    int open_kappa_weight = 3;
    int open_castle_weight = 2;
    int open_escape_weight = 1;
    int open_attack_weight = 1;
    int open_line_weight = 1;
    int open_future_kappa_weight = 0;
    int open_future_escape_weight = 0;
    int open_future_attack_weight = 0;
    int open_latent_line_weight = 0;
    int open_future_probe_limit = 40;
    int open_future_depth = 1;
    int open_order_threshold = 2000;
    int open_guard_weight = 2;
    int open_reserve_weight = 1;
    bool use_exact_open_kappa = false;
};

// 終盤用の「詰みやすさ」を高速に近似した値。
// phi が小さいほど、守備側の玉に残っている即時の逃げ資源が少ない。
struct PhiComponents {
    int e1 = 0;
    int e2 = 0;
    int r_approx = 0;
    int phi_fast = 0;
    int opening_potential = 0;
};

// root ordering 用に分解した PhiOpen の特徴量。
//
// kappa/escape/castle は守備側玉の逃げやすさと囲い形を表す。
// future_kappa/future_escape は、守備側が次に逃げ資源を回復できる余地を表す。
// attack/line/future_attack/latent_line は守備側玉周辺への現在・将来の攻め圧を表す。
// potential は、旧来の単一値インターフェースとの互換用に残している。
struct OpeningPotentialComponents {
    int e1 = 0;
    int e2 = 0;
    int kappa = 0;
    int castle = 0;
    int escape = 0;
    int attack = 0;
    int line = 0;
    int future_kappa = 0;
    int future_escape = 0;
    int future_attack = 0;
    int latent_line = 0;
    int potential = 0;
};

// M-phi 解析で調べる合法な王手候補。
struct MateAttractionCheckCandidate {
    Move move;
    int score = 0;
};

// M-phi 解析の診断・結果情報。
//
// 現在使う status:
// - safe: 解析をスキップ、または有効な王手候補なし
// - mate_now: 候補王手に対する合法応手がない
// - forced_decrease: すべての応手後に phi が下がる
// - not_forced: 王手はあるが、守備側に悪化しない応手がある
struct MateAttractionResult {
    std::string status = "safe";
    int m_phi = 0;
    std::string best_check = "none";
    int phi_before = 0;
    std::string worst_response = "none";
    int phi_after_worst = 0;
    int checked_checks = 0;
    int checked_responses = 0;
    int e1 = 0;
    int e2 = 0;
    int r_approx = 0;
    int phi_fast = 0;
};

// 関連はあるが別物である 2 つの評価を扱う解析器。
//
// 1. M-phi: 候補王手と応手を試す終盤向け診断。
// 2. PhiOpen: 序盤・中盤の非終端局面で root move を並べ替える特徴量。
class MateAttractionAnalyzer {
public:
    explicit MateAttractionAnalyzer(MateAttractionConfig config = {});

    MateAttractionResult analyze(Position& position);
    MateAttractionResult analyze_for_attacker(Position& position, Color attacker);
    OpeningPotentialComponents opening_components(Position& position, Color defender) const;
    int opening_potential(Position& position, Color defender) const;
    bool use_endgame_attraction(Position& position) const;

private:
    struct FutureDefenseValues {
        int kappa = 0;
        int escape = 0;
        int danger = 0;
    };

    MateAttractionConfig config_;

    PhiComponents phi_fast(Position& position, Color defender) const;
    int count_safe_king_escapes(Position& position, Color defender) const;
    int count_safe_king_reach_two(Position& position, Color defender) const;
    int approximate_response_resources(Position& position, Color defender, int e1) const;
    bool is_safe_king_destination(Position& position, Color defender, int from, int to) const;
    int approximate_escape_cut_size(Position& position, Color defender) const;
    int exact_escape_cut_size(Position& position, Color defender) const;
    void exact_open_escape_metrics(Position& position, Color defender, int& e1, int& e2,
                                   int& kappa) const;
    int castle_connectivity(Position& position, Color defender) const;
    int king_guard_strength(Position& position, Color defender) const;
    void future_defense_reserves(Position& position, Color defender, bool need_kappa,
                                 bool need_escape, int current_kappa,
                                 int& future_kappa, int& future_escape) const;
    FutureDefenseValues future_defense_values(Position& position, Color defender,
                                              bool need_kappa, bool need_escape) const;
    FutureDefenseValues future_defense_search(Position& position, Color defender,
                                              bool need_kappa, bool need_escape,
                                              int depth, int alpha, int beta) const;
    int future_defense_score(const FutureDefenseValues& values, bool need_kappa,
                             bool need_escape) const;
    int future_defense_danger_score(Position& position, Color defender) const;
    int future_attack_pressure(Position& position, Color defender) const;
    int future_attack_search(Position& position, Color defender, int base_escape,
                             int depth, int alpha, int beta) const;
    int future_attack_state_score(Position& position, Color defender,
                                  int base_escape) const;
    int static_future_attack_move_score(Position& position, const Move& move,
                                        Color mover, Color defender) const;
    int latent_line_pressure(Position& position, Color defender) const;
    int raw_latent_line_pressure(Position& position, Color defender) const;
    int latent_line_search(Position& position, Color defender, int depth,
                           int alpha, int beta) const;
    int escape_value(Position& position, Color defender) const;
    MoveList local_future_moves(Position& position, Color mover, int king, int radius) const;
    int attack_pressure_from_square(Position& position, Color attacker, PieceType type,
                                    int square, int defender_king) const;
    int nearby_attack_pressure(Position& position, Color defender) const;
    int line_pressure(Position& position, Color defender) const;
    std::vector<MateAttractionCheckCandidate> collect_check_candidates(Position& position) const;
    MoveList generate_check_candidate_moves(Position& position, Color attacker,
                                            int defender_king) const;
    void add_board_check_candidate_moves(Position& position, MoveList& moves,
                                         Color attacker) const;
    void add_drop_check_candidate_moves(Position& position, MoveList& moves,
                                        Color attacker, int defender_king) const;
    int check_order_score(const Position& position, const Move& move, Color attacker,
                          int defender_king) const;
};

}  // namespace ruto
