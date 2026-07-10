# C++ Move Ordering / Tuning Log 1

このファイルは長い測定ログ。通常作業では `docs/cpp_move_ordering_plan.md` を先に読む。

## 目的

現在のC++探索は合法手生成順のままalpha-betaを回している。
そのため角交換後のように合法手が多い局面で枝刈りが弱く、depth 6に届きにくい。

まずは探索結果を変えずに、同じdepthへ早く到達することを目的にする。
評価関数の改善や静止探索は別課題として扱う。

## 方針

初期実装では `MoveList` 生成後に優先対象の手だけ `ScoredMove` の固定長配列へ詰め替え、探索ループ内で高スコア手から順に取り出した。
現在は探索本体では lazy legal `MovePicker` を使い、`MovePicker` が疑似合法手を内部生成して `next()` で合法性フィルタを通った手だけ返す。
quiet move は採点せず、優先対象を読み終わってから元の生成順で返す。
全体ソートではなく、優先対象だけ残り最大スコアを探してswapする staged selection ordering にする。

理由:

- `MaxMoves` が小さく、追加メモリ確保なしで実装できる
- beta cutoff が出た時点で残りを並べる必要がない
- quiet move を必要になるまで採点しない
- killer/history/TT move をあとから同じスコア関数に足せる
- `Position::generate_legal_moves()` の責務を増やさずに済む

## ファイル構成

```text
cpp/
  move_ordering.hpp   ScoredMove / MovePicker 宣言
  move_ordering.cpp   move scoring と次手取り出し
  search.hpp          TT/killer/history/previous best の状態を持つ
  search.cpp          root/negamax で MovePicker を使う
  search_ordering.cpp killer/history更新、quiet move判定
  search_tt.cpp       TT probe/store
```

`Position` は `Searcher` をfriendにしているため、初期実装では `Searcher` 側から `board_` と `piece_value()` を見て捕獲価値を計算できる。
将来、境界を綺麗にしたくなったら `Position::piece_at()` と `Position::piece_value_for_ordering()` を公開する。

## スコア設計

スコアは大きいほど先に読む。

```text
TT move / previous iteration best     +1,000,000
王手                                   +700,000
捕獲 MVV-LVA                           +500,000 + captured_value * 16 - attacker_value
成り                                   +80,000 + promoted_gain
killer move                            +60,000
history heuristic                      +0..50,000
通常手                                 0
危険そうな手                           small penalty
```

この数値は棋力的な評価値ではなく、探索順を決めるための暫定スコア。
意味があるのは絶対値ではなく帯域の分離。

```text
1,000,000帯  必ず最初に試したい手
500,000帯    捕獲手
80,000帯     成り手
60,000帯     quiet moveの経験則
0帯          通常手
```

帯域を分ける理由:

- `previous iteration best` は前回depthで最善だった手なので、rootでは最優先したい
- 捕獲はmaterial-only評価と相性がよく、alpha-betaのcutoff候補になりやすい
- 成りはmaterial差分に直結するが、捕獲より常に優先すべきとは限らない
- killer/historyは捕獲より弱い経験則として扱う

例えば `captured_value * 16 - attacker_value` の最大はおおむね数万点以内なので、`500,000` 帯から外れない。
これにより「捕獲手同士ではMVV-LVAで並ぶが、捕獲手全体はquiet moveより前」という性質を保てる。

ただし、これらはチューニング済み定数ではない。
最初は安全な優先順位を入れるための初期値で、複数ケースのベンチで調整する。

実装済み:

1. previous iteration best
2. TT best move
3. 捕獲 MVV-LVA
4. 成り
5. killer move
6. history heuristic

未実装:

1. 王手

王手は手を一度指してから確認すると重いため、ベンチを見てから入れる。

## MovePicker

現在のAPI抜粋:

```cpp
struct ScoredMove {
    Move move;
    int score = 0;
};

class MovePicker {
public:
    MovePicker(Position& position,
               const Move* preferred_move,
               const Move* killer1,
               const Move* killer2,
               const HistoryTable* history);

    MovePicker(const Position& position,
               const MoveList& moves,
               const Move* preferred_move,
               const Move* killer1,
               const Move* killer2,
               const HistoryTable* history);

    bool next(Move& move);

private:
    std::array<ScoredMove, MaxMoves> moves_{};
    int current_ = 0;
    int count_ = 0;
};
```

探索本体で使うコンストラクタは `Position&` から疑似合法手を生成し、`next()` で合法性チェックを通った手だけ返す。
`MoveList` を受ける旧コンストラクタは、合法手リストが既にある用途のために残している。

`next()` はまず優先対象の最大スコア手を探してswapし、1手返す。
優先対象が尽きたら、quiet moveを元の生成順で返す。
これで全ソートせずに良い手から試せる。

## previous iteration best

今回の7手目 `6g6f` 問題では、depth 5からdepth 6へ早く到達することが重要。
反復深化では前回depthのbest moveを次depthのrootで最初に読む。

`Searcher::search()`:

```text
previous_best = none
for depth in 1..max_depth:
    current = search_depth(position, depth, previous_best)
    previous_best = current.bestmove
```

文字列比較は遅いので、内部では `Move` を保持する。
`SearchResult` はUSI文字列のままでよい。

## 捕獲 MVV-LVA

通常移動で `to` に相手駒がいる場合:

```text
score += 500000 + value(captured) * 16 - value(attacker)
```

将棋では取った駒が持ち駒になるので、捕獲価値はかなり重要。
高価値駒を安い駒で取る手を優先する。

## 成り

`move.promote` の場合:

```text
gain = value(promote(piece)) - value(piece)
score += 80000 + gain
```

特に角成・飛成・歩成を早めに読む。

## 王手

手を一度 `make_move` し、相手玉が王手か確認すると正確だが重い。
初期実装では root と浅いdepthだけで入れるか、王手判定は第2段階に回してよい。

安全な段階実装:

1. まず王手なしで MVV-LVA + 成り + previous best
2. ベンチでノードが減ることを確認
3. 必要なら王手スコアを追加

## killer heuristic

quiet move で beta cutoff した手を plyごとに2本保存する。

```text
killer_[ply][0]
killer_[ply][1]
```

捕獲でも成りでもない手が cutoff した場合だけ更新する。
同じplyで再登場したら `+60000`。

実装済み。
dropは捕獲でも成りでもないためquiet moveとして扱う。

## history heuristic

quiet move が beta cutoff したら:

```text
history_[side][from][to] += depth * depth
```

drop は `from = 81 + hand_index(drop_type)` のように別枠へ入れる。
MovePickerでは `history` をスコアに加える。

実装済み。
通常手は `from = 0..80`、打ちは `from = 81..87` に割り当てる。
スコアは最大 `50000` に制限し、killerの `60000` より弱い経験則として扱う。

## 実装順

### Step 1: root previous best

- `search_depth()` に `preferred_move` を渡す
- rootだけ preferred move を先頭にする
- 期待効果: 反復深化で深い探索が安定する
- リスク: 低い
- 状態: 実装済み

### Step 2: MVV-LVA + promotion

- `MovePicker` を追加
- root と `negamax()` の両方で使う
- 期待効果: 角交換後の枝刈り改善
- リスク: 中。スコア計算でdrop/capture/promoteを取り違えないこと
- 状態: 実装済み

### Step 3: killer

- `Searcher` に `ply` を渡す
- beta cutoff時に killer 更新
- quiet move判定を追加
- 期待効果: 中盤以降の枝刈り改善
- 状態: 実装済み

### Step 4: history

- cutoff頻度を蓄積
- killerと同じquiet moveだけ対象
- 期待効果: 長い探索で改善
- 状態: 実装済み

実測メモ:

```text
post_bishop_exchange_bad_66pawn depth 7
  killerまで: 22.0M nodes前後
  history後:  13.9M nodes前後
```

historyはノード削減には効くが、quiet moveの採点が増えるためMnpsは下がる。
depth 8の問題局面はhistory後も30秒以内には完了しない。

## quiet ordering軽量化

history/killerはquiet move向けの処理なので、残り深さが浅いノードでは費用対効果が落ちる。
現在は `negamax()` の `depth <= 1` では killer/history ordering を無効化する。

理由:

- 次で葉評価になるため、quiet orderingによるcutoff効果が薄い
- history lookup と killer比較はquiet moveの大半に発生する
- capture/promotion orderingは維持する

実測メモ:

```text
depth 6 標準5ケース
  before: 2.17M nodes / 1.72 Mnps前後
  after:  1.89M nodes / 1.77 Mnps前後

ordering operation count
  history_lookups: 30.3M -> 2.43M
  killer_checks:   59.3M -> 4.79M
  selection_cmp:    6.71M -> 1.40M
```

問題局面 `post_bishop_exchange_bad_66pawn depth 6`:

```text
nodes=1.38M
bestmove=9f9e
```

### killer key実験

`same_move()` の4フィールド比較を整数key比較へ置き換える実験を行った。
結果は標準5ケース depth 6 の中央値でわずかに悪化したため採用しない。

```text
before: 1.83 Mnps / 1.20s前後
after:  1.80 Mnps / 1.22s前後
```

`move_key()` の生成コストがあり、現在の `same_move()` より明確には安くならなかった。

### piece value / history index テーブル化の実験

`score_move()` 内の実装コスト削減として、以下を試した。

- `ordering_piece_value()` / promotion gain を `switch` から `std::array` 参照へ変更
- quiet 非成り手では `move.from` の駒を読まないように変更
- `history_from_index()` の駒打ち `switch` をテーブル参照へ変更

標準5ケース depth 6、`warmups=1 repeats=9` ではノード数は完全一致したが、速度改善は出なかったため採用しない。

```text
before: aggregate 1,894,124 nodes / 1.79 Mnps
after:  aggregate 1,894,124 nodes / 1.78 Mnps
```

現在のコンパイラ最適化では `switch` のままでも十分軽く、テーブル参照化はメモリアクセスや分岐予測面で明確に有利ではなかった。

### 探索内コストの比較

`RUTO_SEARCH_PROFILE` 付きの専用ビルドで、標準5ケース depth 6 の探索内カテゴリを計測した。
タイマー入りビルドなので絶対時間ではなく、重さの比率を見るための値。

```text
nodes: 1,894,124
elapsed: 1,254 ms

category              calls       ms       calls/node
generate_legal_moves  475,492    898.7    0.251
MovePicker build      475,266    113.2    0.251
MovePicker next     1,932,844     41.7    1.020
search make_move    1,894,124     43.8    1.000
search unmake_move  1,894,124     36.2    1.000
```

最も重いのは `generate_legal_moves()`。
`MovePicker` は構築と `next()` を合わせても合法手生成よりかなり小さい。
探索木側の `make_move()` / `unmake_move()` も、1ノード1回ずつ呼ばれるが単体コストは小さい。

注意点:

- `generate_legal_moves()` の時間には、疑似合法手生成、王手・pin 判定、合法性判定、打ち歩詰め判定が含まれる。
- `generate_legal_moves()` 内部で必要に応じて `make_move()` / `unmake_move()` も使うため、上記の `search make_move` とは重ならない。
- `make_failed=0` だったため、探索側で生成後に不合法手を弾くコストは現状ほぼない。

軽量化の優先度:

1. `generate_legal_moves()` の呼び出し回数を減らす、または全合法手生成を遅延化する。
2. `generate_legal_moves()` 内部の打ち駒生成・打ち歩詰め判定・王手時合法性判定を局面別に計測する。
3. `MovePicker` は次点。構築時に全手を採点する構造をさらに遅延化できるが、主因ではない。
4. 探索側 `make/unmake` の単体最適化は優先度低め。

### 合法手生成内部の比較

`RUTO_SEARCH_PROFILE` に `MovegenProfile` を追加し、標準5ケース depth 6 で `generate_legal_moves()` 内部を分解した。
候補ごとのタイマーが多数入るため絶対時間は大きく歪む。
ここでは主に呼び出し回数と相対的な重さを見る。

```text
nodes: 1,894,124

item                         calls / count      ms
legal_calls                  475,633
pseudo_moves              32,062,879
legal_moves               31,091,730
movegen_pseudo               475,633        396.1
movegen_king_safety          475,633         93.5
movegen_candidate_fast    30,906,157      1,337.0
movegen_candidate_full     1,156,722        161.9
movegen_drop_generation      475,633         68.4
movegen_pawn_drop_mate    13,784,214        232.4
pawn_drop_mate_recursive         141
```

読み取り:

- `candidate_fast` が最大。非王手局面でも疑似合法手すべてに対して合法性チェックをしているため、回数が非常に多い。
- `pawn_drop_mate` はほとんど早期returnだが、呼び出し回数が多い。駒打ちが増える局面では無視できない。
- `candidate_full` は王手局面などで `make/is_in_check/unmake` を使う重い経路だが、回数は fast よりかなり少ない。
- `drop_generation` 自体は主因ではないが、持ち駒あり局面では疑似合法手数を大きく増やし、その後の `candidate_fast` と `pawn_drop_mate` を増やしている。

次の改善候補:

1. `is_legal_candidate_fast()` の中で、`move.is_drop()` かつ歩打ち以外は `is_pawn_drop_mate()` を呼ばない形を明示し、歩打ちだけに絞る。
2. `add_drop_moves()` 側で歩打ち候補だけを別扱いし、歩以外の打ち駒が `pawn_drop_mate` 経路に入らない構造へ寄せる。
3. `MovePicker` と合法手生成を統合する遅延生成は効果が大きい可能性があるが、設計変更が大きい。
4. 王手局面の `candidate_full` は、回数が少ないため現時点の最優先ではない。

### 歩打ち以外の打ち歩詰め判定をスキップ

`is_legal_candidate_fast()` の駒打ち分岐で、歩打ち以外は `is_pawn_drop_mate()` を呼ばないようにした。
打ち歩詰めは歩打ちだけの禁則なので、探索結果とノード数は変わらない。

通常ビルドの標準5ケース depth 6、`warmups=1 repeats=9`:

```text
before: aggregate 1,894,124 nodes / 1.82 Mnps
after:  aggregate 1,894,124 nodes / 1.88 Mnps
```

`RUTO_SEARCH_PROFILE` 付きの標準5ケース depth 6:

```text
movegen_pawn_drop_mate calls:
before 13,784,214
after     106,446

movegen_candidate_fast measured time:
before 1,337.0 ms
after    842.1 ms
```

問題局面 `post_bishop_exchange_bad_66pawn` では、`movegen_pawn_drop_mate` 呼び出しが `7,937,061` から `71,739` まで減った。

### 歩打ち判定削減後の残コスト

同じ標準5ケース depth 6 を再計測した。

```text
nodes: 1,894,124

item                         calls / count      ms
legal_calls                  475,633
pseudo_moves              32,062,879
legal_moves               31,001,730
movegen_pseudo               475,633        396.1
movegen_king_safety          475,633         93.5
movegen_candidate_fast    30,906,157        847.4
movegen_candidate_full     1,156,722        154.2
movegen_drop_generation      475,633         67.8
movegen_pawn_drop_mate       106,446          2.3
pawn_drop_mate_recursive         141
```

次の最大要因は `movegen_candidate_fast`。
`pawn_drop_mate` はほぼ消えたが、疑似合法手を約3,206万件生成し、そのうち約3,091万件を fast path で後段検査している。

候補:

1. `add_move_with_optional_promotion()` で強制成りの非成り手を最初から生成しない。
2. `is_legal_candidate_fast()` は疑似合法手生成直後にしか使わないため、範囲チェック・移動元駒チェック・自駒捕獲チェックなど、生成側が保証している確認を削る。
3. `target.type() == King` の拒否は残す。疑似合法手生成では相手玉への移動が出得るため、ここを消すなら生成側で相手玉を捕獲対象にしない変更が必要。
4. pin 判定は残コストとして小さくないが、削ると合法性に直結するため後回し。

### 強制成りの非成り手を生成しない

`add_move_with_optional_promotion()` で、移動先が強制成りになる歩・香・桂について非成り手を生成しないようにした。
合法手リストと探索ノード数は変わらない。

通常ビルドの標準5ケース depth 6、`warmups=1 repeats=9`:

```text
before: aggregate 1,894,124 nodes / 1.83 Mnps
after:  aggregate 1,894,124 nodes / 1.85 Mnps
```

`RUTO_SEARCH_PROFILE` 付きの標準5ケース depth 6:

```text
pseudo_moves:
before 32,062,879
after  32,062,734

movegen_candidate_fast calls:
before 30,906,157
after  30,906,012
```

標準5ケースでは削減数が145手だけなので、効果は小さい。
ただし生成時点で明らかな不合法手を作らない形になり、実装としては自然。

次に見るべき主因は変わらず `is_legal_candidate_fast()` 内の重複チェック。

### `is_legal_candidate_fast()` の重複チェック削除

`is_legal_candidate_fast()` は `generate_pseudo_legal_moves()` 直後にだけ使うため、生成側が保証しているチェックを削った。

削ったもの:

- `move.from` / `move.to` の範囲チェック
- 移動元が空でないこと
- 移動元が手番側の駒であること
- 自駒捕獲でないこと
- 強制成りの非成り手チェック

残したもの:

- 相手玉を取る手の拒否
- 玉移動後の自玉安全確認
- pin されている駒の移動方向確認
- 歩打ちの打ち歩詰め判定

通常ビルドの標準5ケース depth 6、`warmups=1 repeats=9`:

```text
before: aggregate 1,894,124 nodes / 1.86 Mnps
after:  aggregate 1,894,124 nodes / 1.96 Mnps
```

`RUTO_SEARCH_PROFILE` 付きの標準5ケース depth 6:

```text
movegen_candidate_fast calls:
before 30,906,012
after  30,906,012

movegen_candidate_fast measured time:
before 847.8 ms
after  799.3 ms
```

追加実験として、非玉手では `board_[move.from]` を読まず、`move.from == king_square(side_to_move_)` で玉移動判定する形も試した。
通常ベンチでは `1.91 Mnps` から `1.90 Mnps` と改善しなかったため採用しない。

## MovePicker と合法手生成の統合

根本対策として、探索側で毎ノード `generate_legal_moves()` を呼んでから `MovePicker` に渡す構造をやめた。
`MovePicker` が疑似合法手を内部生成し、`next()` で合法性フィルタを通った手だけ返す。

狙い:

- cutoff したノードで、残り全手の合法性判定をしない。
- 合法手リスト用 `MoveList` への二重生成を避ける。
- 探索側の「合法手が空なら詰み」は、`MovePicker` が1手も返さなかった場合に判定する。

変更:

- `MovePicker(Position& position, ...)` を追加
- 既存の `MovePicker(const Position&, const MoveList&, ...)` は残す
- `search_depth()` / `negamax()` は新しい lazy legal `MovePicker` を使う
- `MovePicker::next()` は ordered moves / quiet moves を選んだあと、合法でなければスキップして次へ進む

標準5ケース depth 6、`warmups=1 repeats=3`:

```text
before: aggregate 1,894,124 nodes / 1.91 Mnps
after:  aggregate 1,894,124 nodes / 2.94 Mnps
```

標準5ケース depth 7、`warmups=1 repeats=3`:

```text
before: aggregate 17,904,843 nodes / 3.95 Mnps
after:  aggregate 17,904,843 nodes / 5.58 Mnps
```

ノード数は一致。
move ordering の探索順は維持できている。

`RUTO_SEARCH_PROFILE` では探索本体の `generate_legal_moves()` 呼び出しがほぼ消えた。
残っている呼び出しは主に depth 1 root の mate 確認など。

次の課題:

- `MovePicker build` に疑似合法手生成と scoring が集約されたため、次の主戦場は `MovePicker` 内部。
- capture/promotion/killer/history の段階的生成に進めると、cutoff 前に quiet 全体を採点するコストも減らせる。
- 王手局面ではまだ `is_legal_candidate()` の full path が混ざるため、将来的には evasion generator が有効。

### cutoff 統計

`RUTO_SEARCH_PROFILE` に alpha-beta cutoff 統計を追加した。

出力:

- `negamax_calls`
- `leaf_nodes`
- `interior_nodes`
- `searched_moves`
- `avg_searched_moves`
- `beta_cutoffs`
- `beta_cutoff_rate`
- `first_move_beta_cutoffs`
- `first_move_cutoff_rate`
- `cutoff_profile depth=N ...`

`startpos depth 6`:

```text
interior_nodes=34,398
searched_moves=126,664
avg_searched_moves=3.68
beta_cutoffs=30,578
beta_cutoff_rate=0.889
first_move_cutoff_rate=0.972

depth=1 avg_searched_moves=3.04  beta_cutoff_rate=0.910 first_move_cutoff_rate=1.000
depth=2 avg_searched_moves=10.59 beta_cutoff_rate=0.656 first_move_cutoff_rate=0.563
depth=3 avg_searched_moves=2.85  beta_cutoff_rate=0.937 first_move_cutoff_rate=0.968
depth=4 avg_searched_moves=10.87 beta_cutoff_rate=0.640 first_move_cutoff_rate=0.982
depth=5 avg_searched_moves=1.97  beta_cutoff_rate=0.967 first_move_cutoff_rate=1.000
```

`post_bishop_exchange_bad_66pawn depth 6`:

```text
interior_nodes=324,883
searched_moves=1,384,261
avg_searched_moves=4.26
beta_cutoffs=299,756
beta_cutoff_rate=0.923
first_move_cutoff_rate=0.983

depth=1 avg_searched_moves=3.58  beta_cutoff_rate=0.937 first_move_cutoff_rate=0.996
depth=2 avg_searched_moves=13.13 beta_cutoff_rate=0.733 first_move_cutoff_rate=0.807
depth=3 avg_searched_moves=3.96  beta_cutoff_rate=0.943 first_move_cutoff_rate=0.871
depth=4 avg_searched_moves=17.22 beta_cutoff_rate=0.714 first_move_cutoff_rate=0.694
depth=5 avg_searched_moves=3.11  beta_cutoff_rate=0.975 first_move_cutoff_rate=0.896
```

読み取り:

- cutoff率自体は高い。
- 奇数/偶数の膨らみは、残り深さ `2` と `4` のノードで平均探索手数が大きいことと対応している。
- 特に問題局面の `depth=4` は平均 `17.22` 手を読まされ、first-move cutoff 率も `0.694` まで落ちる。
- 次の改善は「cut node の1手目命中率を上げる」こと。具体的には check ordering、静止探索、evasion生成、TT調整が候補。

## 置換表

まずはシンプルな固定サイズ置換表を実装した。

仕様:

- 既定サイズ: `1 << RUTO_TT_BITS` entries
- 現在の既定値: `RUTO_TT_BITS=22`
- key: 局面が保持する 64bit Zobrist hash
- flag: `EXACT` / `LOWER` / `UPPER`
- 保存: `depth`, `score`, `best_move`
- probe:
  - 深さ十分な `EXACT` は即返す
  - `LOWER >= beta` は cutoff
  - `UPPER <= alpha` は cutoff
  - 深さ不足でも `best_move` は `MovePicker` の preferred move に使う

標準5ケース depth 6:

```text
before: 1,894,124 nodes / 3.07 Mnps  ※lazy MovePicker後のユーザー測定
after:  1,391,325 nodes / 3.15 Mnps
```

標準5ケース depth 7:

```text
before: 17,904,843 nodes / 5.58 Mnps
after:   8,403,040 nodes / 4.48 Mnps
```

depth 7 ではノード数が半分以下になった。
Mnps は毎ノード hash を再計算しているため落ちるが、総時間は短い。

標準5ケース depth 8、`warmups=0 repeats=1`:

```text
aggregate: 56,097,386 nodes / 2.63 Mnps
post_bishop_exchange_bad_66pawn depth 8: 39,851,239 nodes
```

`post_bishop_exchange_bad_66pawn depth 6` の TT 統計:

```text
tt_probes=257,179
tt_hits=96,748
tt_hit_rate=0.376
tt_cutoffs=81,538
tt_cutoff_rate=0.317
tt_stores=172,483
tt_best_move_uses=96,748
```

次の課題:

- 現在は増分 Zobrist hash 済み。
- TT best move は効いているが、cut node の残り深さ `2` / `4` の平均探索手数はまだ大きい。
- 置換表サイズ、replace policy、世代管理はさらに測定余地がある。

## 増分ハッシュ

`Position` に `hash_key_` を追加し、探索中は `make_move()` / `unmake_move()` で差分更新するようにした。

仕様:

- 初期局面/SFEN読み込み後は `refresh_hash_key()` で一度だけ再計算
- `apply_move()` / `make_move()` は、盤面・持ち駒・手番の変更分だけ XOR 更新
- `unmake_move()` は `UndoState::hash_key` に保存した値へ戻す
- TT の `hash_position()` は `position.hash_key_` を返すだけ

標準5ケース depth 6:

```text
before full hash TT: aggregate 1,391,325 nodes / 3.15 Mnps
after incremental:  aggregate 1,390,311 nodes / 3.42 Mnps
```

標準5ケース depth 7:

```text
before full hash TT: aggregate 8,403,040 nodes / 4.48 Mnps
after incremental:  aggregate 8,413,362 nodes / 4.79 Mnps
```

標準5ケース depth 8、`warmups=0 repeats=1`:

```text
before full hash TT: aggregate 56,097,386 nodes / 2.63 Mnps
after incremental:  aggregate 57,445,770 nodes / 2.94 Mnps
```

ノード数は hash key の分布と衝突位置が変わった影響で少し変動する。
Mnps は改善し、depth 8 の総時間も短くなった。

`post_bishop_exchange_bad_66pawn depth 6` の TT 統計:

```text
tt_probes=257,009
tt_hits=96,696
tt_hit_rate=0.376
tt_cutoffs=81,504
tt_cutoff_rate=0.317
```

TT の効き方は維持できている。

次の課題:

- 現在は piece/hand/side の Zobrist テーブル化済み。
- TT replace policy は深さ優先のみ。世代管理や always-replace との比較余地がある。
- TT によってノード数は減ったが、depth 8 の問題局面はまだ大きい。次は静止探索か王手/evasion生成が候補。

### Zobrist key のテーブル化

`make_move()` / `apply_move()` 中に毎回 `splitmix64(tag)` を呼んでいたため、起動時に作る Zobrist テーブル参照へ変更した。

テーブル:

```text
piece: [81][32]
hand:  [2][8][256]
side:  1 key
```

通常の探索中は `piece_hash()` / `hand_hash()` がテーブル参照だけになる。

標準5ケース:

```text
depth 6, warmups=1 repeats=5
before incremental splitmix: aggregate 1,390,311 nodes / 3.42 Mnps
after table:                 aggregate 1,390,311 nodes / 3.37 Mnps

depth 7, warmups=1 repeats=3
before incremental splitmix: aggregate 8,413,362 nodes / 4.74 Mnps
after table:                 aggregate 8,413,362 nodes / 4.90 Mnps

depth 8, warmups=0 repeats=1
before incremental splitmix: aggregate 57,445,770 nodes / 2.94 Mnps
after table:                 aggregate 57,445,770 nodes / 2.89 Mnps
```

ノード数は一致。
速度は小さくばらつくが、depth 7 では改善、depth 6/8 ではほぼ同等から微減。
テーブル参照にしたことで実装上の見通しはよくなったが、ここは主因ではない。

次に TT で大きく効きそうなのは hash より replace policy / table size / generation 管理。

### generation と 1GB級 table size

TT entry に `generation` を追加した。
反復深化の各深さで `tt_generation_` を進める。

replace policy:

- 同じ世代では深い entry を優先
- 古い世代は上書きしやすい
- ただし古い entry でも新規よりかなり深い場合は残す

table size は `RUTO_TT_BITS` で切り替え可能にした。

```text
default: RUTO_TT_BITS=22
entries: 1 << 22 = 4,194,304
```

実験として 1GB級テーブルも試した。

1GB級テーブル、標準5ケース depth 6:

```text
RUTO_TT_BITS=25
aggregate 1,389,519 nodes / 0.55 Mnps
```

ノード数は少し減るが、速度が大きく落ちた。
原因は大きすぎるTTによる cache/TLB miss とメモリアクセスコスト。
現状の探索規模では1GB級は逆効果。

同じ generation 付きで20bitに戻した場合:

```text
RUTO_TT_BITS=20, depth 6
aggregate 1,381,828 nodes / 3.41 Mnps

RUTO_TT_BITS=20, depth 7
aggregate 8,442,775 nodes / 4.86 Mnps
```

結論:

- generation は残してよい。
- `25bit` は深い探索や長時間探索で再評価する価値はあるが、短時間・depth 6/7 では明確に遅い。
- 現在の既定値は `22bit`。`20bit` 実験は軽量テーブルの比較ログとして残す。

## 測定方法

各stepで以下を比較する。

```text
.\tools\benchmark_cpp_nodes.bat --depth 5 --warmups 2 --repeats 9
.\tools\benchmark_cpp_nodes.bat --depth 6 --warmups 1 --repeats 5
```

見る指標:

- `depth_nodes` の特に最終depth
- `Mnps`
- 同じdepthまで到達する時間
- 実戦局面で depth 6 まで届くか

問題局面:

```text
position startpos moves 9g9f 3c3d 7g7f 8c8d 8h2b 3a2b
```

期待:

- depth 5ではまだ `6g6f` になる可能性がある
- depth 6へ到達しやすくなり、`6g6f` を避ける

## 複数ケーステスト

スコア定数は単一局面で決めない。
最低限、次の局面セットで比較する。

```text
startpos
startpos moves 9g9f 3c3d 7g7f 8c8d 8h2b 3a2b
startpos moves 7g7f 3c3d
startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e
sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1
```

比較する候補:

```text
baseline
previous_best_only
capture_300k_promo_50k
capture_500k_promo_80k
capture_800k_promo_120k
capture_500k_promo_80k_check_700k
```

合格条件:

- 同じdepthで `nodes` または `depth_nodes` が減る
- `Mnps` が大きく落ちない
- 問題局面でdepth 6に届きやすくなる
- 明らかなbestmove悪化が増えない

bestmoveは完全には固定しない。
move orderingは同じdepthを読み切れば原理上は評価を変えないが、時間制限付きでは完了depthが変わるため指し手も変わり得る。
したがって、まずは `nodes` と到達depthを主指標にし、問題局面の `6g6f` 回避を副指標にする。

## PVS

2026-07-10 に通常探索へ PVS を追加した。
各ノードの最初の合法手は従来どおり full window で探索し、2手目以降は null window で探索する。
null window の結果が `alpha < score < beta` の場合だけ full window で再探索する。
MovePicker前にTT手を探索した場合、そのTT手を1手目として扱う。

標準5局面 depth 6、`warmups=0 repeats=1`:

```text
                    nodes      qnodes     total_nodes
RUTO_DISABLE_PVS 1,771,141   1,467,026     3,238,167
PVS enabled      1,403,481   1,096,442     2,499,923
change              -20.8%      -25.3%        -22.8%
```

全5局面でscoreとbestmoveは一致。
`post_bishop_exchange_bad_66pawn` は `2,722,877 -> 2,016,552 total_nodes`、約25.9%減。

同局面の `RUTO_SEARCH_PROFILE` depth 6:

```text
null_window_searches=899287
researches=269
research_rate=0.000299126
```

再探索率は約0.030%で、現行orderingでは後続手の大半をnull windowだけで棄却できている。

### depth 1未完了時のresign回避

次のSFENで、合法手があるにもかかわらず `bestmove resign` になったとの報告があった。

```text
lnsg4s/4k4/p1pp1p3/6pPp/4r4/P8/2PPPPP1P/1pS1G4/LN1GKGSNL b Pr2bnl2p 52
```

現行バイナリでは合法手31手を確認でき、通常のdepth探索では再現しなかった。
ただし、depth 1完了前に期限切れとなる経路では、`stopped_` を保持したままfallbackの
depth 1探索を再実行していたため、fallbackも即停止して `resign` を返し得た。

fallbackでは探索を再実行せず、合法手があればその先頭を直接返すように修正した。
指定SFENと1ms制限を使うプロトコル回帰テストも追加した。

## 注意点

move ordering は探索順だけを変える。
同じdepthを完全探索できるなら、理論上の最終評価は変わらない。
ただし時間制限付き探索では、到達depthと完了済みdepthが変わるため実戦の指し手は変わる。

`6g6f` の根本対策としては、move orderingだけでは不十分な場合がある。
その場合は静止探索で捕獲・成り・王手を葉で延長する必要がある。
