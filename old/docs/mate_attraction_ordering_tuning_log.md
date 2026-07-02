# Mate Attraction Ordering Tuning Log

## 2026-06-30: Phi_open grid search v1

目的:

- `UseMateAttraction` による root ordering が、枝刈り効率を悪化させにくい `Phi_open` 重みを探す。
- まず5重みだけを対象にし、cap/距離/line詳細重みは固定した。

対象パラメータ:

```text
w_kappa
w_castle
w_escape
w_attack
w_line
```

探索範囲:

```text
w_kappa  = {1, 3, 5}
w_castle = {0, 2, 4}
w_escape = {0, 1, 2}
w_attack = {0, 1, 2, 3}
w_line   = {0, 1, 2, 4}
```

合計 `3 * 3 * 3 * 4 * 4 = 432` 通り。

コマンド:

```text
python3 tools/benchmark_cpp_ordering.py --depth 3 --grid --top 12
python3 tools/benchmark_cpp_ordering.py --depth 4 --grid --top 12
```

採点:

- lower is better
- `avg_nodes_ratio`
- `max_nodes_ratio`
- `bestmove` 差分数
- expected move warning数
- wall timeは表示のみで、現時点のscoreには強く入れていない

depth 3 上位:

```text
rank=1 score=1.0032 avg_nodes=0.9832 max_nodes=1.0000 avg_wall=1.1378 best_diffs=0 warnings=1 weights=kappa:5,castle:0,escape:1,attack:0,line:0
rank=2 score=1.0032 avg_nodes=0.9832 max_nodes=1.0000 avg_wall=1.1296 best_diffs=0 warnings=1 weights=kappa:5,castle:0,escape:2,attack:0,line:0
rank=3 score=1.0032 avg_nodes=0.9832 max_nodes=1.0000 avg_wall=1.1901 best_diffs=0 warnings=1 weights=kappa:5,castle:0,escape:2,attack:0,line:1
```

depth 4 上位:

```text
rank=1 score=1.0290 avg_nodes=0.9890 max_nodes=1.0000 avg_wall=1.1478 best_diffs=0 warnings=2 weights=kappa:5,castle:0,escape:1,attack:0,line:0
rank=2 score=1.0290 avg_nodes=0.9890 max_nodes=1.0000 avg_wall=1.1553 best_diffs=0 warnings=2 weights=kappa:5,castle:0,escape:2,attack:0,line:0
rank=3 score=1.0290 avg_nodes=0.9890 max_nodes=1.0000 avg_wall=1.2128 best_diffs=0 warnings=2 weights=kappa:5,castle:0,escape:2,attack:0,line:1
```

暫定観察:

- depth 3/4 ともに、上位は `kappa` 高め、`attack` と `line` は0寄り。
- `castle` は今回の小局面セットでは差が出にくい。
- `escape` は1または2が上位。
- 現行デフォルト `kappa=3, castle=2, escape=1, attack=1, line=1` は、悪化しにくいが上位ではない。
- ただし現在の局面セットは小さく、`attack=0, line=0` をそのまま採用するには危険。攻め駒圧やライン圧が重要な中盤局面が不足している可能性が高い。

暫定候補:

```text
kappa=5
castle=0
escape=1
attack=0
line=0
```

採用判断:

- まだデフォルト変更はしない。
- 理由:
  - ベンチ局面数が少ない。
  - `attack=0`, `line=0` は直感的には過小評価の疑いがある。
  - wall timeは増えがちで、orderingによるnodes改善幅も小さい。

次にやるべきこと:

- 中盤の攻め駒圧・ライン圧が意味を持つ局面を追加する。
- `debug ordering` で上位手の `opening` が何を拾っているか確認する。
- score関数に wall_ratio のペナルティをもう少し入れた版でも再評価する。
- 上位候補数個だけ短い自己対局で比較する。

## 2026-06-30: candidate validation with opening/midgame/endgame cases

追加局面:

```text
yagura_like_opening
  startpos moves 7g7f 3c3d 6g6f 8c8d 7i6h 7a6b 5g5f 5c5d 6i7h 3a4b 5i6i 4a3b

bishop_exchange_midgame
  startpos moves 7g7f 3c3d 2g2f 8c8d 8h2b+ 3a2b B*5e 2b3c 5e8b+

rook_pawn_midgame
  startpos moves 2g2f 8c8d 2f2e 8d8e 7g7f 3c3d 2e2d 2c2d 2h2d
```

検証候補:

```text
kappa=5
castle=0
escape=1
attack=0
line=0
```

コマンド:

```text
python3 tools/benchmark_cpp_ordering.py --depth 3 --weights 5,0,1,0,0
python3 tools/benchmark_cpp_ordering.py --depth 4 --weights 5,0,1,0,0
```

depth 3 観察:

```text
opening/midgame:
  bestmoveは全てOFFと同一
  nodes_ratioは全て1.000
  rook_pawn_midgameなどでreported timeは増える

endgame:
  mate_now_like nodes_ratio=0.883
  defender_hand nodes_ratio=1.000弱
```

depth 4 観察:

```text
opening/midgame:
  bestmoveは全てOFFと同一
  nodes_ratioは全て1.000
  bishop_exchange_midgame, rook_pawn_midgameではreported/wall timeが増える

endgame:
  mate_now_like nodes_ratio=0.923
  defender_hand nodes_ratio=0.999
```

判断:

- 候補 `5,0,1,0,0` は、追加した序盤・中盤・終盤局面でbestmoveを壊さなかった。
- nodes改善は主に `mate_now_like` に限定される。
- 中盤では枝刈り改善はほぼなく、計算固定費だけが残る。
- まだデフォルト変更は保留。

次の判断基準:

- `UseMateAttraction` を実運用ONに近づけるなら、root全手で `Phi_open` を計算せず、候補手をさらに絞る必要がある。
- `attack=0,line=0` は中盤圧力を捨てるため、局面セット追加後に再評価する。

## 2026-06-30: ordering detail inspection

目的:

- `debug ordering` の内訳で、`Phi_open` が実際にroot手順序へ効いているか確認する。
- 序盤・中盤・終盤の代表局面で、上位手の `opening` / `mphi_score` / candidate flags を見る。

追加ツール:

```text
python3 tools/inspect_cpp_ordering.py --case yagura_like_opening --case rook_pawn_midgame --case mate_now_like --limit 8
python3 tools/inspect_cpp_ordering.py --case yagura_like_opening --limit 120
python3 tools/inspect_cpp_ordering.py --case rook_pawn_midgame --limit 120
python3 tools/inspect_cpp_ordering.py --case bishop_exchange_midgame --limit 120
```

観察:

```text
yagura_like_opening:
  active_rows=0/35
  mphi_rows=0/35

rook_pawn_midgame:
  active_rows=0/45
  mphi_rows=0/45

bishop_exchange_midgame:
  active_rows=0/71
  mphi_rows=0/71

mate_now_like:
  active_rows=8/8
  mphi_rows=8/8
  上位手は mphi_score=30000 / status=mate_now
```

判断:

- 序盤・中盤では `Phi_open` の差が `OPENING_ORDER_THRESHOLD=2000` に届かず、全手 `opening=0` になっている。
- そのため、現状の `Phi_open` グリッドリサーチで序中盤のnodes差が出ない主因は「重みの良し悪し」ではなく、ordering scoreへ届いていないこと。
- 終盤の `MΦ` は `mate_now_like` で実際にroot orderingへ接続されている。

次に検討する調整:

- `OPENING_ORDER_THRESHOLD` を小さくする、または USI option 化して grid 対象に入れる。
- `opening_score` の倍率を上げる前に、閾値を下げた場合の bestmove 差分と nodes_ratio を見る。
- 序中盤で全root手へ `Phi_open` を計算する固定費は残るため、閾値調整後も wall time 悪化を別途評価する。

## 2026-06-30: PhiOpenOrderThreshold validation

実装:

- `PhiOpenOrderThreshold` を C++ USI option として追加した。
- Python adapter / Python USI / benchmark tools からも指定できるようにした。
- 既定値は従来挙動維持の `2000`。

確認コマンド:

```text
python3 -B tools/inspect_cpp_ordering.py --case yagura_like_opening --case rook_pawn_midgame --limit 12 --opening-threshold 80
python3 -B tools/inspect_cpp_ordering.py --case yagura_like_opening --case rook_pawn_midgame --limit 12 --opening-threshold 160
python3 -B tools/benchmark_cpp_ordering.py --depth 5 --opening-threshold 80
python3 -B tools/benchmark_cpp_ordering.py --depth 5 --opening-threshold 160
```

detail inspection:

```text
threshold=80:
  yagura_like_opening active_rows=3/12
  rook_pawn_midgame active_rows=12/12

threshold=160:
  yagura_like_opening active_rows=0/12
  rook_pawn_midgame active_rows=10/12
```

depth 5 / threshold=80 観察:

```text
after_common_opening_moves nodes_ratio=0.472 best=same
bishop_exchange_midgame nodes_ratio=0.822 best=same
rook_pawn_midgame nodes_ratio=0.808 best=same
mate_now_like nodes_ratio=0.933 best=same
yagura_like_opening best=diff
rook_pressure best=diff
defender_hand best=diff
```

depth 5 / threshold=160 観察:

```text
after_common_opening_moves nodes_ratio=0.472 best=same
yagura_like_opening nodes_ratio=0.999 best=same
bishop_exchange_midgame nodes_ratio=0.822 best=same
rook_pawn_midgame nodes_ratio=0.808 best=same
mate_now_like nodes_ratio=0.933 best=same
rook_pressure best=diff
defender_hand best=diff
```

判断:

- `threshold=0` は startpos で nodes が大きく悪化したため危険。
- `threshold=80` は序中盤の並び替えを強く動かし、nodes削減も出るが、bestmove差分が増える。
- `threshold=160` は現在の小規模局面セットでは `80` より安定寄り。矢倉風序盤の不要な小差を抑えつつ、角交換・飛車先交換系の中盤では nodes削減が残る。
- ただし終盤の `rook_pressure` / `defender_hand` では bestmove差分が残る。material同点手の差分か品質差かは、自己対局または詰み/勝敗ベンチが必要。

暫定推奨:

```text
PhiOpenOrderThreshold=160
```

採用判断:

- まだデフォルト変更はしない。
- `UseMateAttraction=true` の実験設定として `PhiOpenOrderThreshold=160` を優先候補にする。

## 2026-06-30: opening expected-move ordering audit

目的:

- 序盤で「本来上に来てほしい手」が root ordering 上で何位になるかを確認する。
- `depth 5` の Mate Attraction OFF 探索 bestmove と、手動で置いた自然候補を追跡対象にした。

追加ツール:

```text
python3 -B tools/audit_opening_ordering.py --opening-threshold 160
python3 -B tools/audit_opening_ordering.py --opening-threshold 80
python3 -B tools/audit_opening_ordering.py --opening-threshold 2000
python3 -B tools/audit_opening_ordering.py --opening-threshold 160 --weights 5,0,1,0,0
```

対象局面:

```text
startpos
bishop_opened
  startpos moves 7g7f 3c3d
after_common_opening_moves
  startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e
yagura_like_opening
  startpos moves 7g7f 3c3d 6g6f 8c8d 7i6h 7a6b 5g5f 5c5d 6i7h 3a4b 5i6i 4a3b
```

threshold=2000:

```text
全局面 active_rows=0
bishop_opened off_depth_best=8h2b rank=16
after_common_opening_moves off_depth_best=2b8h rank=30
yagura_like_opening off_depth_best=8h7i rank=11
```

判断:

- 完全neutralなので、期待手は手生成順に埋もれる。
- capture / promotion に通常の root ordering bonus が無いため、角交換のような自然な捕獲手も上がらない。

threshold=160 / default weights:

```text
startpos:
  expected candidates remain neutral
  7g7f rank=3, 2g2f rank=8, 5g5f rank=5

bishop_opened:
  off_depth_best=8h2b rank=4 opening=520
  8h2b+ rank=5 opening=520
  top is 8h3c / 8h3c+ opening=1800

after_common_opening_moves:
  off_depth_best=2b8h rank=4 opening=520
  2b8h+ rank=5 opening=520
  top is 2b7g / 2b7g+ opening=1800

yagura_like_opening:
  off_depth_best=8h7i rank=10 opening=0
  pawn pushes 7f7e / 6f6e / 5f5e remain top by generator order
```

判断:

- `threshold=160` は角交換系の期待手を rank 30 -> rank 4 程度まで上げるので、序盤でも機能している。
- ただし `Phi_open` は「玉近傍へ角が接近する手」をかなり高く評価するため、`2b7g` / `8h3c` のような接近手が角交換より上に来る。
- 矢倉風局面では `8h7i` を上げられていない。ここは `Phi_open` の対象概念と「駒組みの自然さ」が一致していない。

threshold=80:

```text
after_common_opening_moves:
  2b8h rank=4
  4a3b rank=8
  8d8e rank=18

yagura_like_opening:
  8h7i rank=28 opening=-80
  7f7e / 6f6e / 5f5e opening=80
```

判断:

- `80` は細かい差まで拾うが、矢倉風局面で期待手を下げる副作用が出る。
- `threshold=160` の方が序盤では安定寄り。

weights=5,0,1,0,0 / threshold=160:

```text
bishop_opened:
  8h2b rank=16

after_common_opening_moves:
  2b8h rank=25
```

判断:

- 以前のグリッド上位候補 `5,0,1,0,0` は、序盤の期待手順位を悪化させる。
- nodesだけを見ると有望に見えたが、opening expected-move audit では採用候補から落とすべき。

次の実装候補:

- root ordering に `capture` / `promotion` / `check` の軽い通常bonusを追加し、`Phi_open` より前に最低限の戦術手を上げる。
- `Phi_open` だけで序盤の駒組み手を拾うのは難しいため、駒組み評価は別特徴に分離する。
- `Phi_open` は序盤全般ではなく、角・飛車の攻め筋が玉近傍に届く局面に限定して使う方が安全。

## 2026-07-01: exact kappa min-cut comparison

目的:

- `Phi_open` の仮実装 `approximate_escape_cut_size()` と、コメントに残していた本来案の局所逃げ道グラフ min-cut 版で、ordering / nodes / bestmove がどの程度変わるか確認する。

実装:

- `PhiOpenExactKappa` USI option を追加した。既定は `false` で従来挙動維持。
- `true` のときだけ `opening_potential()` 内の `kappa` を exact min-cut 版へ切り替える。
- exact 版は玉から距離2までの安全マスを局所グラフにし、各マスを in/out に分割して頂点容量1、合法な玉移動辺を大容量、距離1の安全マスをsource、距離2の安全マスをsinkにつなぐ。
- score scale を既存の重みと比較しやすくするため、返り値は近似版と同じく `min(4, cut)` に丸めた。

確認コマンド:

```text
make -C cpp
python3 -B tools/inspect_cpp_ordering.py --case after_common_opening_moves --case yagura_like_opening --case rook_pawn_midgame --limit 10 --opening-threshold 160
python3 -B tools/inspect_cpp_ordering.py --case after_common_opening_moves --case yagura_like_opening --case rook_pawn_midgame --limit 10 --opening-threshold 160 --exact-kappa
python3 -B tools/benchmark_cpp_ordering.py --depth 5 --opening-threshold 160
python3 -B tools/benchmark_cpp_ordering.py --depth 5 --opening-threshold 160 --exact-kappa
```

ordering detail:

```text
after_common_opening_moves:
  approx: 2b7g/2b7g+ open=1800, 2b8h/2b8h+ open=520
  exact : 2b7g/2b7g+ open=1720, 2b8h+ open=760, 2b8h open=520

yagura_like_opening:
  approx: active_rows=0/10
  exact : active_rows=4/10, top=6i5h open=240, 6h7g/6h6g/6h5g open=160

rook_pawn_midgame:
  approx: 2b7g/2b7g+ open=1800, 2b8h/2b8h+ open=520
  exact : 2b7g/2b7g+ open=1640, 2b8h+ open=760, 2b8h open=520
```

depth 5 / threshold=160:

```text
approx:
  bestmove diffs vs OFF: 2/10
  notable nodes_ratio: after_common=0.472, bishop_exchange=0.822, rook_pawn=0.808, yagura=0.999
  startpos unchanged

exact:
  bestmove diffs vs OFF: 5/10
  notable nodes_ratio: after_common=0.467, bishop_exchange=0.822, rook_pawn=0.778, yagura=0.752
  startpos unchanged in bestmove/nodes, but time increased from exact-kappa overhead
```

判断:

- exact kappa は近似版より差分が出る。特に矢倉風局面で、近似版では `opening=0` だった囲い周辺の手に `160-240` の score が付く。
- nodes は exact 版の方が少し良い局面がある。`rook_pawn_midgame` は `0.808 -> 0.778`、`yagura_like_opening` は `0.999 -> 0.752`。
- 一方で bestmove 差分が `2/10 -> 5/10` に増えた。多くは同score帯の成/不成やmaterial同点手だが、矢倉風局面では `8h7i -> 6h7g` に変わるため、棋力面の採用判断には追加検証が必要。
- exact 版は startpos の nodes を変えない場合でも wall/reported time が増える。root全手で exact min-cut を計算する固定費が見えている。

暫定結論:

- 本来版 exact kappa は signal が強く、仮実装より `Phi_open` の影響は明確に増える。
- ただしそのまま常時ONにするには bestmove差分と固定費が大きい。
- 次に進めるなら、exact kappa は全root手ではなく `capture` / `promotion` / `check` / long-range piece が相手玉方面へ利く候補に限定して計算するのが安全。

## 2026-07-01: exact kappa output-preserving lightening

目的:

- exact kappa の ordering 出力を変えず、1回の `opening_potential()` 内の重複計算を減らす。
- `UseMateAttraction=false` との性能差を再確認する。

実装:

- exact kappa 有効時だけ、`E1` / `E2` / `kappa` を `exact_open_escape_metrics()` でまとめて計算するようにした。
- `is_safe_king_destination()` の結果を同一局面・同一 `opening_potential()` 内で lazy cache する。
- min-cut 用 Dinic グラフを 81マス固定ではなく、実際に使う局所安全マスだけの compact graph にした。
- 近似版および `PhiOpenExactKappa=false` の挙動は変更しない。

出力維持確認:

```text
python3 -B tools/inspect_cpp_ordering.py --case after_common_opening_moves --case yagura_like_opening --case rook_pawn_midgame --limit 10 --opening-threshold 160 --exact-kappa
```

前回 exact と同じ主要 ordering:

```text
after_common_opening_moves:
  2b7g/2b7g+ open=1720, 2b8h+ open=760, 2b8h open=520

yagura_like_opening:
  active_rows=4/10, top=6i5h open=240, 6h7g/6h6g/6h5g open=160

rook_pawn_midgame:
  2b7g/2b7g+ open=1640, 2b8h+ open=760, 2b8h open=520
```

depth 5 / `PhiOpenOrderThreshold=160` / exact kappa:

```text
startpos                  nodes_ratio=1.000 wall_ratio=0.955 reported_time_ratio=1.077 best=same
bishop_capture_after...   nodes_ratio=0.965 wall_ratio=0.889 reported_time_ratio=0.914 best=diff
rook_captures_loose_pawn  nodes_ratio=0.707 wall_ratio=1.250 reported_time_ratio=1.000 best=same
after_common_opening      nodes_ratio=0.467 wall_ratio=0.478 reported_time_ratio=0.470 best=diff
yagura_like_opening       nodes_ratio=0.752 wall_ratio=1.296 reported_time_ratio=0.870 best=diff
bishop_exchange_midgame   nodes_ratio=0.822 wall_ratio=0.600 reported_time_ratio=0.587 best=same
rook_pawn_midgame         nodes_ratio=0.778 wall_ratio=0.729 reported_time_ratio=0.723 best=diff
mate_now_like             nodes_ratio=0.933 wall_ratio=1.667 reported_time_ratio=2.333 best=same
rook_pressure             nodes_ratio=0.960 wall_ratio=2.000 reported_time_ratio=3.000 best=diff
defender_hand             nodes_ratio=0.985 wall_ratio=1.150 reported_time_ratio=1.156 best=diff
```

同条件の近似 kappa:

```text
after_common_opening      nodes_ratio=0.472 reported_time_ratio=0.470 best=same
yagura_like_opening       nodes_ratio=0.999 reported_time_ratio=1.043 best=same
rook_pawn_midgame         nodes_ratio=0.808 reported_time_ratio=0.758 best=same
```

判断:

- exact kappa は出力を維持したまま、重複安全判定と max-flow の固定ノード数を削れた。
- `UseMateAttraction=false` 比では、exact kappa は序中盤で nodes を削る局面がある一方、終盤小局面では `M_phi` / exact overhead が reported time に出やすい。
- 単発 wall time は環境ノイズが大きい。採用判断には repeat/median ベンチを追加した方がよい。

## 2026-07-01: current opening pruning efficiency

目的:

- ShogiHome 実対戦設定に近い現状値で、序盤の枝刈り効率を見る。
- 比較対象は `UseMateAttraction=false`、近似kappa、exact kappa。

現状設定:

```text
UseMateAttraction=true
PhiOpenExactKappa=true
PhiOpenOrderThreshold=160
weights=3,2,1,1,1
```

追加ツール:

```text
python3 -B tools/benchmark_opening_pruning.py --depth 5 --repeat 5 --opening-threshold 160
python3 -B tools/benchmark_opening_pruning.py --depth 6 --repeat 3 --opening-threshold 160 --timeout 60
```

depth 5 / median:

```text
startpos:
  approx nodes_ratio=1.000 best=9g9f
  exact  nodes_ratio=1.000 best=9g9f

bishop_opened:
  approx nodes_ratio=0.979 best=8h2b
  exact  nodes_ratio=0.965 best=8h2b+

after_common_opening_moves:
  approx nodes_ratio=0.472 best=2b8h
  exact  nodes_ratio=0.467 best=2b8h+

yagura_like_opening:
  approx nodes_ratio=0.999 best=8h7i
  exact  nodes_ratio=0.752 best=6h7g
```

depth 6 / median:

```text
startpos:
  approx nodes_ratio=1.000 best=9g9f
  exact  nodes_ratio=1.000 best=9g9f

bishop_opened:
  approx nodes_ratio=0.480 best=8h2b
  exact  nodes_ratio=0.380 best=8h2b+

after_common_opening_moves:
  approx nodes_ratio=0.685 best=2b8h
  exact  nodes_ratio=0.650 best=2b8h+

yagura_like_opening:
  approx nodes_ratio=1.000 best=7f7e
  exact  nodes_ratio=0.977 best=6i5h
```

ordering audit:

```text
startpos:
  top candidates remain total=0; no practical pruning change.

bishop_opened / after_common_opening_moves:
  exact raises promoted bishop capture:
    8h2b+ / 2b8h+ rank=3 total=760
  but also keeps near-king bishop moves at the top:
    8h3c, 2b7g total=1720

yagura_like_opening:
  exact gives castle-area king-safety scores:
    6i5h total=240
    6h7g, 6h6g, 6h5g total=160
  OFF depth-5 best 8h7i remains total=0 and rank=14.
```

判断:

- 現状の exact kappa は、序盤でも枝刈り効率を改善する局面がある。
- 特に角道が開いた局面では効果が大きい。depth 6 の `bishop_opened` は nodes が約62%削減、`after_common_opening_moves` は約35%削減。
- startpos は実質neutralで、初手の枝刈り効率には影響しない。
- 矢倉風局面は depth 5 では大きく削るが、depth 6 では効果が小さい。さらに bestmove が `8h7i/7f7e` から `6h7g/6i5h` に変わるため、棋力面の評価が必要。
- exact kappa は「序盤全般を改善する」というより、「角・飛車の利きや玉周辺の逃げ道構造が動く序盤」で枝刈りが効く。

## 2026-07-01: PhiOpen component-delta scoring

目的:

- `PhiOpen` を合計値の before/after 差分ではなく、`kappa/castle/escape/attack/line` のコンポーネント差分として扱えるようにする。
- `debug ordering` で、どの成分が root ordering score を押し上げているか確認できるようにする。

実装:

- `OpeningPotentialComponents` を追加。
- `MateAttractionAnalyzer::opening_components()` で以下を返す:

```text
e1, e2, kappa, castle, escape, attack, line, potential
```

- root ordering は component delta から score を作る。

```text
opp side:
  kappa/castle/escape は減少を加点
  attack/line は増加を加点

self side:
  kappa/castle/escape は増加を加点
  attack/line は減少を加点
```

- `debug ordering` に以下を追加:

```text
open_opp
open_self
open_kappa
open_castle
open_escape
open_attack
open_line
```

確認:

```text
make -C cpp
python3 -B tools/inspect_cpp_ordering.py --case after_common_opening_moves --case yagura_like_opening --limit 8 --opening-threshold 160 --exact-kappa
python3 -B tools/benchmark_opening_pruning.py --depth 5 --repeat 5 --opening-threshold 160
python3 -B tools/benchmark_opening_pruning.py --depth 6 --repeat 3 --opening-threshold 160 --timeout 60
.venv-wsl/bin/python -m unittest tests.test_cpp_search_protocol tests.test_usi_protocol
```

観察:

```text
after_common_opening_moves / exact:
  2b7g total=1800
    open_opp=1760 open_self=40
    kappa=240 escape=200 attack=720 line=640
  2b8h+ total=760
    open_opp=720 open_self=40
    kappa=240 escape=40 attack=480 line=0

yagura_like_opening / exact:
  6i5h total=240
    open_opp=0 open_self=240
    kappa=240 escape=120 attack=-120 line=0
  6h7g total=160
    open_opp=0 open_self=160
    kappa=120 escape=40 attack=0 line=0
```

depth 5 / median:

```text
startpos exact nodes_ratio=1.000 best=9g9f
bishop_opened exact nodes_ratio=0.965 best=8h2b+
after_common_opening_moves exact nodes_ratio=0.467 best=2b8h+
yagura_like_opening exact nodes_ratio=0.752 best=6h7g
```

depth 6 / median:

```text
startpos exact nodes_ratio=1.000 best=9g9f
bishop_opened exact nodes_ratio=0.380 best=8h2b+
after_common_opening_moves exact nodes_ratio=0.650 best=2b8h+
yagura_like_opening exact nodes_ratio=0.977 best=6i5h
```

判断:

- component delta 化後も pruning 効率は概ね維持された。
- `2b7g` / `8h3c` 系の過大上位化は、`attack` と `line` が主因。
- 矢倉風局面で bestmove が動く主因は `self` 側の `kappa/escape` 改善。
- 次の調整候補は `self` 側 scale を下げる、または `attack/line` に駒得・成り・守り条件の gate を入れること。

## 2026-07-01: PhiOpen coefficient grid after component delta

目的:

- gate 追加前に、component delta 化した `PhiOpen` の5係数だけを調整する。
- ShogiHome 実験設定として使う候補を選ぶ。

探索:

```text
python3 -B tools/benchmark_opening_pruning.py --grid --depth 4 --repeat 1 --opening-threshold 160 --top 15 --timeout 30
python3 -B tools/benchmark_cpp_ordering.py --depth 4 --grid --top 15 --opening-threshold 160 --exact-kappa --timeout 30
```

序盤grid上位:

```text
rank=1 avg_nodes=0.8613 weights=2,0,1,2,0
rank=2 avg_nodes=0.8613 weights=2,0,1,2,1
rank=3 avg_nodes=0.8613 weights=2,0,1,2,2
```

全ケースgrid上位:

```text
rank=1 avg_nodes=0.7649 weights=3,2,2,3,2
rank=5 avg_nodes=0.7662 weights=3,2,1,2,1
```

検証:

```text
python3 -B tools/benchmark_opening_pruning.py --depth 5 --repeat 5 --opening-threshold 160 --weights 2,0,1,2,0 --timeout 60
python3 -B tools/benchmark_cpp_ordering.py --depth 5 --opening-threshold 160 --weights 2,0,1,2,0 --exact-kappa --timeout 60
python3 -B tools/benchmark_cpp_ordering.py --depth 5 --opening-threshold 160 --weights 3,2,1,2,1 --exact-kappa --timeout 60
python3 -B tools/benchmark_opening_pruning.py --depth 6 --repeat 3 --opening-threshold 160 --weights 3,2,1,2,1 --timeout 90
```

観察:

```text
weights=2,0,1,2,0:
  opening:
    after_common depth5 exact nodes_ratio=0.467
    yagura depth5/depth6 exact nodes_ratio=1.000, best stable
  all cases:
    rook_captures_loose_pawn nodes_ratio=1.071
  => 序盤専用としては良いが、全ケースでは材料手のorderingを悪化させる。

weights=3,2,1,2,1:
  all cases depth5:
    bishop_opened nodes_ratio=0.965
    rook_captures_loose_pawn nodes_ratio=0.707
    after_common nodes_ratio=0.467
    yagura depth5 nodes_ratio=0.766
    bishop_exchange_midgame nodes_ratio=0.837
    rook_pawn_midgame nodes_ratio=0.778
  opening depth6:
    bishop_opened nodes_ratio=0.380
    after_common nodes_ratio=0.650
    yagura nodes_ratio=0.992, best=7f7e
```

暫定採用:

```text
PhiOpenKappaWeight=3
PhiOpenCastleWeight=2
PhiOpenEscapeWeight=1
PhiOpenAttackWeight=2
PhiOpenLineWeight=1
```

## 2026-07-01: PhiOpen future components

目的:

- `kappa/castle/escape/attack/line` が現在局面の静的特徴に寄りすぎているため、root ordering に「次に悪化・回復しやすいか」を入れる。
- 全幅探索ではなく、玉周辺に触る局所候補だけを見ることで、通常探索より軽い予見性を足す。

追加成分:

```text
future_kappa
future_escape
future_attack
latent_line
```

設計:

- `future_kappa`: 守備側が次に局所手で kappa をどれだけ回復できるか。
- `future_escape`: 守備側が次に逃げ道をどれだけ増やせるか。
- `future_attack`: 攻め側が次に玉周辺へ利きをどれだけ増やせるか。
- `latent_line`: 現在は遮られているが、守備駒をどかすと通りそうな飛角香の筋。

実装メモ:

- `OpeningPotentialComponents` に4成分を追加。
- USI option を追加:

```text
PhiOpenFutureKappaWeight
PhiOpenFutureEscapeWeight
PhiOpenFutureAttackWeight
PhiOpenLatentLineWeight
```

- 既定値はすべて `0`。明示的に有効化しない限り、追加成分は計算しない。
- `debug ordering` に以下を追加:

```text
open_future_kappa
open_future_escape
open_future_attack
open_latent_line
```

確認:

```bash
make -C cpp
.venv-wsl/bin/python -m unittest tests.test_cpp_search_protocol tests.test_cpp_search_adapter tests.test_usi_protocol
.venv-wsl/bin/python -B tools/inspect_cpp_ordering.py --case after_common_opening_moves --limit 5 --opening-threshold 160 --weights 3,2,1,2,1,1,1,1,1 --timeout 20
.venv-wsl/bin/python -B tools/benchmark_opening_pruning.py --depth 4 --repeat 1 --opening-threshold 160 --weights 3,2,1,2,1 --timeout 30
.venv-wsl/bin/python -B tools/benchmark_opening_pruning.py --depth 4 --repeat 1 --opening-threshold 160 --weights 3,2,1,2,1,1,1,1,1 --timeout 30
```

結果メモ:

- 38 tests OK。
- 5係数指定では `open_future_*` はすべて0になり、追加成分は計算されない。
- 9係数指定では `after_common_opening_moves` の上位手で `open_future_attack` が寄与した。
- depth4 / repeat1 の粗い比較では、9係数は `startpos` や `yagura_like_opening` の nodes を減らす一方、局所ミニ探索のため reported time / wall time は増えた。係数は別途グリッドで詰める必要がある。

## 2026-07-01: future-only pruning check

条件:

```text
PhiOpenOrderThreshold=160
従来係数: kappa,castle,escape,attack,line = 0,0,0,0,0
future係数: future_kappa,future_escape,future_attack,latent_line = 1,1,1,1
```

比較対象:

```text
従来5係数のみ = 3,2,1,2,1
```

depth4 / repeat3:

```text
future-only:
startpos                 approx/exact nodes_ratio=0.565 / 0.565
bishop_opened            approx/exact nodes_ratio=0.905 / 0.905
after_common_opening     approx/exact nodes_ratio=0.829 / 0.813
yagura_like_opening      approx/exact nodes_ratio=0.971 / 0.971

traditional-only:
startpos                 approx/exact nodes_ratio=1.000 / 1.000
bishop_opened            approx/exact nodes_ratio=0.892 / 0.758
after_common_opening     approx/exact nodes_ratio=0.737 / 0.701
yagura_like_opening      approx/exact nodes_ratio=1.000 / 1.000
```

depth5 / repeat3:

```text
future-only:
startpos                 approx/exact nodes_ratio=0.981 / 0.981
bishop_opened            approx/exact nodes_ratio=0.981 / 0.981
after_common_opening     approx/exact nodes_ratio=0.474 / 0.473
yagura_like_opening      approx/exact nodes_ratio=0.884 / 0.884

traditional-only:
startpos                 approx/exact nodes_ratio=1.000 / 1.000
bishop_opened            approx/exact nodes_ratio=0.979 / 0.965
after_common_opening     approx/exact nodes_ratio=0.472 / 0.467
yagura_like_opening      approx/exact nodes_ratio=0.999 / 0.766
```

観察:

- future-only は `startpos` depth4 で従来5係数より明確に動くが、depth5 では効果がほぼ消えた。
- `after_common_opening` は future-only でも従来5係数と同程度に強く枝数を削る。
- `yagura_like_opening` depth5 は future-only approx/exact とも 0.884 で、従来 approx より良いが、従来 exact の 0.766 には負ける。
- future-only は局所ミニ探索コストが大きく、枝数が大きく減らない局面では wall/reported time が悪化しやすい。

追記:

- `future_kappa` の軽量化で古い `approximate_escape_cut_size()` を exact mode でも使う案は品質面で弱い。
- exact mode の `future_kappa` は候補上限8の exact min-cut 差分に戻した。
- ただし `future_kappa` 込みの future-only は依然重く、完全代替の本命は `future_attack` 単独寄り。

再測定 depth5 / repeat3:

```text
future all = 0,0,0,0,0,1,1,1,1
startpos                 approx/exact wall_ratio=1.867 / 2.000
bishop_opened            approx/exact wall_ratio=1.353 / 1.431
after_common_opening     approx/exact wall_ratio=0.623 / 0.623
yagura_like_opening      approx/exact wall_ratio=1.700 / 2.000

future_attack only = 0,0,0,0,0,0,0,1,0
startpos                 approx/exact wall_ratio=1.000 / 1.133
bishop_opened            approx/exact wall_ratio=1.020 / 1.078
after_common_opening     approx/exact wall_ratio=0.486 / 0.493
yagura_like_opening      approx/exact wall_ratio=1.158 / 1.158
```

## 2026-07-01: future probe limit check

注意:

- ここで試した値は探索木の深さではなく、future 成分が見る局所候補数 `PhiOpenFutureProbeLimit`。
- 現状の future は再帰探索ではなく、root 後局面から局所候補を1手だけプローブする。

追加:

```text
PhiOpenFutureProbeLimit type spin default 40 min 1 max 80
```

depth5 / repeat3 / `PhiOpenOrderThreshold=160`

### future_attack only

weights:

```text
0,0,0,0,0,0,0,1,0
```

```text
probe=4
startpos                 approx/exact nodes_ratio=0.981 / 0.981
bishop_opened            approx/exact nodes_ratio=0.979 / 0.979
after_common_opening     approx/exact nodes_ratio=1.217 / 1.217
yagura_like_opening      approx/exact nodes_ratio=0.994 / 0.994

probe=6
startpos                 approx/exact nodes_ratio=0.981 / 0.981
bishop_opened            approx/exact nodes_ratio=0.979 / 0.979
after_common_opening     approx/exact nodes_ratio=0.472 / 0.472
yagura_like_opening      approx/exact nodes_ratio=1.027 / 1.027

probe=8
startpos                 approx/exact nodes_ratio=0.981 / 0.981
bishop_opened            approx/exact nodes_ratio=0.979 / 0.979
after_common_opening     approx/exact nodes_ratio=0.473 / 0.473
yagura_like_opening      approx/exact nodes_ratio=1.027 / 1.027

probe=10
startpos                 approx/exact nodes_ratio=0.981 / 0.981
bishop_opened            approx/exact nodes_ratio=0.979 / 0.979
after_common_opening     approx/exact nodes_ratio=0.473 / 0.473
yagura_like_opening      approx/exact nodes_ratio=1.027 / 1.027
```

観察:

- probe=4 は浅すぎて `after_common_opening` が悪化した。
- probe=6 で主要な改善が出て、8/10へ増やしても nodes はほぼ変わらない。
- `future_attack` 単独なら probe=6 がコスパの良い候補。

### future all

weights:

```text
0,0,0,0,0,1,1,1,1
```

```text
probe=4
after_common_opening     approx/exact nodes_ratio=1.217 / 1.217

probe=6
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467

probe=8
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467

probe=10
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467
```

観察:

- all future でも probe=4 は浅すぎる。
- probe=6 以降の nodes はほぼ飽和。
- exact kappa 有効時の future all は `future_kappa` の exact差分が残るため、probeを上げるほど wall/reported が悪化しやすい。

## 2026-07-01: true future depth check

背景:

- これまでの `PhiOpenFutureProbeLimit` は探索深度ではなく、局所候補数だった。
- 本来試したかった「数手先の盤面を見る」挙動として、`future_attack` に局所 minimax を追加した。

追加:

```text
PhiOpenFutureDepth type spin default 1 min 1 max 10
```

実装:

- `future_attack` のみ true depth 対応。
- root後局面から、手番側の玉周辺局所候補を指して盤面を進める。
- 攻め側手番は attack pressure 最大化、守備側手番は最小化。
- `PhiOpenFutureProbeLimit` は幅の上限として使う。
- 深さ2までは最大6候補、深さ3以上は最大2候補に絞り、depth10でも破綻しないようにした。

条件:

```text
weights=0,0,0,0,0,0,0,1,0
PhiOpenFutureProbeLimit=6
PhiOpenOrderThreshold=160
depth5 / repeat3
```

結果:

```text
future_depth=2
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.125 / 1.125
bishop_opened            approx/exact nodes_ratio=0.971 / 0.971 wall_ratio=1.145 / 1.182
after_common_opening     approx/exact nodes_ratio=0.466 / 0.466 wall_ratio=0.531 / 0.517
yagura_like_opening      approx/exact nodes_ratio=0.860 / 0.860 wall_ratio=1.053 / 1.105

future_depth=4
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.250 / 1.188
bishop_opened            approx/exact nodes_ratio=0.971 / 0.971 wall_ratio=1.220 / 1.254
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467 wall_ratio=0.565 / 0.571
yagura_like_opening      approx/exact nodes_ratio=0.860 / 0.860 wall_ratio=1.526 / 1.579

future_depth=6
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467 wall_ratio=0.747 / 0.767
yagura_like_opening      approx/exact nodes_ratio=0.860 / 0.860 wall_ratio=2.842 / 2.947

future_depth=8
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467 wall_ratio=1.212 / 1.178
yagura_like_opening      approx/exact nodes_ratio=0.860 / 0.860 wall_ratio=5.632 / 5.684

future_depth=10
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467 wall_ratio=2.231 / 2.224
yagura_like_opening      approx/exact nodes_ratio=0.860 / 0.860 wall_ratio=9.773 / 9.909
```

観察:

- nodes は depth2 でほぼ飽和した。
- depth4 以上は枝数の改善がほぼ増えず、時間だけ増える。
- 今の局所探索設計では、`future_attack` の実用候補は `PhiOpenFutureDepth=2`。
- depth6/8/10 は root ordering 用としては重すぎる。

## 2026-07-01: true future depth for non-attack components

追加:

- `future_kappa/future_escape` も `PhiOpenFutureDepth > 1` で局所minimaxを使う。
- `latent_line` も `PhiOpenFutureDepth > 1` で局所minimaxを使う。
- depth=1 は従来の軽量評価を維持する。

設計:

- `future_kappa/future_escape`: 守備側手番なら回復量を最大化、攻め側手番なら最小化。
- `latent_line`: 攻め側手番ならライン圧を最大化、守備側手番なら最小化。
- 候補幅は `future_attack` と同じく、depth2までは最大6候補、depth3以降は最大2候補。

条件:

```text
PhiOpenFutureDepth=2
PhiOpenFutureProbeLimit=6
PhiOpenOrderThreshold=160
depth5 / repeat3
```

結果:

```text
future all = 0,0,0,0,0,1,1,1,1
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.312 / 1.750
bishop_opened            approx/exact nodes_ratio=0.971 / 0.971 wall_ratio=1.865 / 2.827
after_common_opening     approx/exact nodes_ratio=0.465 / 0.465 wall_ratio=0.828 / 1.209
yagura_like_opening      approx/exact nodes_ratio=0.773 / 0.770 wall_ratio=1.833 / 2.944

latent_line only = 0,0,0,0,0,0,0,0,1
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=0.941 / 0.941
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.118 / 1.157
after_common_opening     approx/exact nodes_ratio=0.932 / 0.932 wall_ratio=0.985 / 0.978
yagura_like_opening      approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.150 / 1.150

future_kappa+future_escape only = 0,0,0,0,0,1,1,0,0
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.429 / 1.857
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.698 / 2.528
after_common_opening     approx/exact nodes_ratio=1.000 / 0.473 wall_ratio=1.250 / 1.132
yagura_like_opening      approx/exact nodes_ratio=1.019 / 1.019 wall_ratio=1.722 / 2.889
```

観察:

- non-attack成分の真深さ対応は実装できたが、単独ではコストが重い。
- `latent_line` は軽めだが、枝数削減は限定的。
- `future_kappa/future_escape` は exact では効く局面があるが、コストが大きい。
- `future all` は枝数だけ見ると `yagura_like_opening` も改善するが、wall timeは悪化しやすい。
- 現時点の実用本命は引き続き `future_attack depth=2`。non-attackは係数低め、または局面条件付きが妥当。

## 2026-07-01: non-attack future depth 4/6 check

条件:

```text
PhiOpenFutureProbeLimit=6
PhiOpenOrderThreshold=160
search depth=5
repeat=3
```

### future_kappa + future_escape only

weights:

```text
0,0,0,0,0,1,1,0,0
```

```text
future_depth=4
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.500 / 1.688
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=2.268 / 3.929
after_common_opening     approx/exact nodes_ratio=1.000 / 0.473 wall_ratio=1.603 / 2.106
yagura_like_opening      approx/exact nodes_ratio=1.019 / 1.019 wall_ratio=2.550 / 5.700

future_depth=6
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.111 / 1.611
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=3.286 / 5.946
after_common_opening     approx/exact nodes_ratio=1.000 / 0.473 wall_ratio=2.393 / 3.957
yagura_like_opening      approx/exact nodes_ratio=1.019 / 1.019 wall_ratio=4.227 / 10.318
```

### latent_line only

weights:

```text
0,0,0,0,0,0,0,0,1
```

```text
future_depth=4
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.059 / 1.000
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.264 / 1.208
after_common_opening     approx/exact nodes_ratio=0.932 / 0.932 wall_ratio=1.014 / 1.007
yagura_like_opening      approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.474 / 1.474

future_depth=6
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.133 / 1.200
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.370 / 1.407
after_common_opening     approx/exact nodes_ratio=0.932 / 0.932 wall_ratio=1.113 / 1.099
yagura_like_opening      approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=2.111 / 2.222
```

### future_kappa + future_escape + latent_line

weights:

```text
0,0,0,0,0,1,1,0,1
```

```text
future_depth=4
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.353 / 1.647
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=2.500 / 4.346
after_common_opening     approx/exact nodes_ratio=0.932 / 0.473 wall_ratio=1.706 / 2.250
yagura_like_opening      approx/exact nodes_ratio=1.019 / 1.019 wall_ratio=3.053 / 6.368

future_depth=6
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.353 / 1.706
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=3.660 / 6.566
after_common_opening     approx/exact nodes_ratio=0.932 / 0.473 wall_ratio=2.537 / 4.235
yagura_like_opening      approx/exact nodes_ratio=1.019 / 1.019 wall_ratio=4.864 / 11.136
```

観察:

- non-attack の depth4/6 は、depth2から枝数改善がほぼ増えない。
- `future_kappa+escape` は exact の `after_common_opening` だけ枝数が減るが、wall は depth4で2倍超、depth6で4倍近い。
- `latent_line` は比較的軽いが、枝数削減は `after_common_opening` の 0.932 程度で限定的。
- attack以外を深く読むなら、現状は実用候補にしにくい。

判断:

- 現行 `3,2,1,1,1` から `attack` だけを 1 -> 2 に上げる。
- 序盤の角道系 pruning を維持しつつ、材料手ケースの悪化を避けやすい。
- `2,0,1,2,0` は矢倉風のbestmove差分を抑えるが、全ケースで `rook_captures_loose_pawn` を悪化させるため採用しない。
- `3,2,2,3,2` は全ケースgrid最上位だが、よりaggressiveなので、まずは変更量の小さい `3,2,1,2,1` をShogiHome実験値にする。

## 局所 minimax の葉評価を複合化

変更:

- `future_attack_search` の葉を `nearby_attack_pressure` 単独から、`attack + line + latent_line + escape_loss * 2` に変更。
- `future_attack_search` の候補手ソートも、着手後局面を作って同じ複合評価を見るように変更。
- `future_defense_search` は `kappa/escape` を主評価にしたまま、`attack + line + latent_line` を小さくする受けを補助評価として加点。

狙い:

- 深さを伸ばしても最後が浅い特徴量に戻る問題を避ける。
- 攻めは「玉周辺の利きが増える」だけでなく、「逃げ場を減らす」「飛び利きや潜在筋を通す」手を評価する。
- 守りは「逃げ資源を増やす」だけでなく、相手の圧が残る危険な受けを少し落とす。

ベンチ条件:

```text
tools/benchmark_opening_pruning.py --depth 5 --repeat 3 --opening-threshold 160 --future-probe-limit 6
```

### future_attack only, depth=4

weights:

```text
0,0,0,0,0,0,0,1,0
```

```text
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.562 / 1.625
bishop_opened            approx/exact nodes_ratio=0.971 / 0.971 wall_ratio=1.796 / 1.815
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467 wall_ratio=0.857 / 0.910
yagura_like_opening      approx/exact nodes_ratio=0.856 / 0.856 wall_ratio=3.500 / 3.556
```

### future_kappa + future_escape only, depth=4

weights:

```text
0,0,0,0,0,1,1,0,0
```

```text
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=2.071 / 2.000
bishop_opened            approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=2.327 / 4.327
after_common_opening     approx/exact nodes_ratio=1.000 / 0.500 wall_ratio=1.752 / 2.326
yagura_like_opening      approx/exact nodes_ratio=1.019 / 1.019 wall_ratio=3.053 / 6.158
```

観察:

- 攻め側は複合葉評価にしても、枝数削減の出方は従来の future_attack と大きくは変わらない。
- ただし候補手ごとに着手後局面を評価するため、depth=4 の矢倉系では wall が大きい。
- 守り側は exact kappa なら `after_common_opening` で枝数が半減するが、approx kappa ではほぼ効かない。
- 「本当に良い攻め/守り」の方向性としては複合葉評価が必要だが、実用化には depth/probe の自動制限か、候補手ソートの軽量版が必要。

## future_attack 候補手ソートの軽量化

変更:

- `future_attack_search` の葉評価は複合評価のまま維持。
- 候補手ソートだけ、着手後局面の `future_attack_state_score` ではなく静的近似に変更。
- 攻め側候補は、移動先の攻め圧、長射程駒が玉へ近づくか、同筋・同斜線に入るか、守備駒を取るかを見る。
- 守備側候補は、玉近傍へ移動するか、攻め駒を取るかを見る。

狙い:

- minimax の最終評価を壊さず、ソートだけのために `make_move/unmake_move` と `escape/line/latent` 再計算を行うコストを削る。

ベンチ条件:

```text
tools/benchmark_opening_pruning.py --depth 5 --repeat 3 --opening-threshold 160 --future-probe-limit 6
```

### future_attack only, depth=2

weights:

```text
0,0,0,0,0,0,0,1,0
```

```text
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.111 / 1.167
bishop_opened            approx/exact nodes_ratio=0.971 / 0.971 wall_ratio=1.175 / 1.193
after_common_opening     approx/exact nodes_ratio=0.466 / 0.466 wall_ratio=0.532 / 0.589
yagura_like_opening      approx/exact nodes_ratio=0.856 / 0.856 wall_ratio=1.087 / 1.174
```

### future_attack only, depth=4

weights:

```text
0,0,0,0,0,0,0,1,0
```

```text
startpos                 approx/exact nodes_ratio=1.000 / 1.000 wall_ratio=1.250 / 1.688
bishop_opened            approx/exact nodes_ratio=0.971 / 0.971 wall_ratio=1.321 / 1.304
after_common_opening     approx/exact nodes_ratio=0.467 / 0.467 wall_ratio=0.693 / 0.701
yagura_like_opening      approx/exact nodes_ratio=0.860 / 0.860 wall_ratio=2.000 / 1.900
```

軽量化前との比較:

- depth=4 `bishop_opened`: wall approx `1.796 -> 1.321`。
- depth=4 `after_common_opening`: wall approx `0.857 -> 0.693`。
- depth=4 `yagura_like_opening`: wall approx `3.500 -> 2.000`。
- 枝数はほぼ維持。`yagura_like_opening` は `0.856 -> 0.860` と微増するが、wall は大幅に改善。
