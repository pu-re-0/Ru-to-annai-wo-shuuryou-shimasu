# C++探索コスト調査メモ

2026-07-07 時点の `cpp_search` で、標準5ケースの depth 6/7 と `RUTO_SEARCH_PROFILE` を使って探索部のコスト要因を確認した。

## 測定コマンド

通常ビルド:

```text
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 6 --warmups 1 --repeats 3 --no-history
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 7 --warmups 1 --repeats 3 --no-history
```

プロファイル用ビルド:

```text
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -DRUTO_SEARCH_PROFILE \
  -o /tmp/ruto_cpp_search_profile \
  main.cpp position.cpp position_io.cpp position_movegen.cpp position_attack.cpp \
  position_rules.cpp move_ordering.cpp search.cpp search_tt.cpp search_ordering.cpp \
  profile.cpp profile_output.cpp
```

プロファイル実行例:

```text
printf 'position startpos\ndebug searchprofile depth 6\nquit\n' | /tmp/ruto_cpp_search_profile
```

`debug searchprofile 6` 形式も受け付ける。

## 通常ビルドの速度

depth 6:

```text
case,depth,nodes,Mnps,depth_nodes
startpos,6,73887,1.05,1:30;2:89;3:1059;4:2725;5:24848;6:45136
bishop_capture_after_pawn_pushes,6,113517,1.19,1:39;2:110;3:1352;4:3109;5:33386;6:75521
post_bishop_exchange_bad_66pawn,6,1055122,3.03,1:79;2:233;3:5650;4:31656;5:234662;6:782842
rook_captures_loose_pawn,6,14089,0.26,1:9;2:21;3:234;4:626;5:5676;6:7523
after_common_opening_moves,6,124442,1.25,1:40;2:114;3:1491;4:6196;5:37342;6:79259
aggregate,,1381057,2.07,
```

depth 7:

```text
case,depth,nodes,Mnps,depth_nodes
startpos,7,426792,3.04,1:30;2:89;3:1059;4:2725;5:24848;6:45136;7:352905
bishop_capture_after_pawn_pushes,7,782417,3.17,1:39;2:110;3:1352;4:3109;5:33386;6:75521;7:668900
post_bishop_exchange_bad_66pawn,7,6407533,4.31,1:79;2:233;3:5650;4:31656;5:234662;6:782842;7:5352411
rook_captures_loose_pawn,7,68373,1.15,1:9;2:21;3:234;4:626;5:5676;6:7523;7:54284
after_common_opening_moves,7,711699,3.20,1:40;2:114;3:1491;4:6196;5:37342;6:79259;7:587257
aggregate,,8396814,3.90,
```

## 支配的なコスト

現状は lazy legal `MovePicker` により、探索本体の `generate_legal_moves()` はほぼ root depth 1 の詰み確認だけになっている。支配的なのは `MovePicker` 構築で、その内側の疑似合法手生成と打ち駒生成が主な実コスト。

標準5ケース depth 6 の代表値:

```text
case                         nodes      movepicker_build_ms  movegen_pseudo_ms  drop_generation_ms
startpos                       73,887              15.6              9.8              0.4
bishop_capture_after_pawn     113,517              37.5             23.0              4.8
post_bishop_exchange        1,055,122             260.0            161.4             25.9
rook_captures_loose_pawn       14,089               2.2              1.0              0.1
after_common_opening          124,442              39.0             23.7              5.2
```

`search_make_move` / `search_unmake_move` は全ノードで呼ばれるが、単体では軽い。重い `post_bishop_exchange` でも profile build で `make=29.9ms`、`unmake=21.2ms` に対して `movepicker_build=260.0ms`。

`movepicker_next` は呼び出し回数が node とほぼ同じだが、`post_bishop_exchange` で `60.6ms`。構築側より優先度は低い。

## 枝刈りと ordering

depth 6 では beta cutoff 率はおおむね高い。

```text
case                         beta_cutoff_rate  first_move_cutoff_rate  tt_hit_rate  tt_cutoff_rate
startpos                              0.812                 0.945       0.557          0.455
bishop_capture_after_pawn             0.875                 0.986       0.437          0.337
post_bishop_exchange                  0.875                 0.968       0.382          0.322
rook_captures_loose_pawn              0.875                 0.998       0.529          0.419
after_common_opening                  0.866                 0.983       0.434          0.329
```

浅い残り深さでは first move cutoff が非常に高い。一方で depth bucket 2 や 4 では `avg_searched_moves` が 8-17 程度まで増える局面があり、中深度の ordering 改善余地が残る。

## 局面別の特徴

- `post_bishop_exchange_bad_66pawn` は nodes が突出しており、depth 6 で標準セット全体の約76%を占める。探索木の広さが主因。
- 持ち駒が増える局面では `drop_generation` が増え、疑似合法手数も増える。
- `rook_captures_loose_pawn` は総ノードが少ないため Mnps が低く出やすい。固定オーバーヘッドや短時間計測の揺れが大きいので、速度評価の主指標にはしにくい。

## 次に見るべき候補

1. `MovePicker` の staged generation
   - 現在は構築時に全疑似合法手を生成し、スコア付き手を選ぶ。cutoff が早い局面では、quiet 全体や打ち駒全体を作る前に止められる可能性がある。
2. 王手 / evasion 専用生成
   - 王手中は full legal path が必要になる。回数は多くないが、局面によっては evasion だけを生成した方が探索木と合法性判定を減らせる。
3. 中深度 ordering の改善
   - first move cutoff は全体では高いが、depth bucket 2/4 の平均探索手数が大きい。王手 ordering や capture ordering の再評価対象。
4. quiescence search
   - 速度改善ではなく評価品質対策。葉で捕獲・成りが止まる問題を緩和するが、ノードは増える可能性が高い。
5. TT 設定の再測定
   - 現在 depth 6 の `tt_hit_rate` は 0.38-0.56、`tt_cutoff_rate` は 0.32-0.46。深い探索や時間制限付きでは table size / replacement policy の影響を再確認する価値がある。

## 注意

`RUTO_SEARCH_PROFILE` は timer 呼び出しを大量に含むため絶対時間は通常ビルドと一致しない。判断には、通常ビルドの `nodes/Mnps` と profile build の相対比を分けて使う。

## TT手のMovePicker前探索

2026-07-07 に、TT best move がある場合は `MovePicker` 構築前にその1手だけを先に探索するようにした。
そこで beta cutoff できれば、全疑似合法手生成と採点を避ける。
cut できなかった場合は、後続 `MovePicker` から探索済みのTT手を除外して二重探索を避ける。

通常ビルドの標準5ケース:

```text
depth 6 before: aggregate 1,381,057 nodes / 2.07 Mnps
depth 6 after:  aggregate 1,358,556 nodes / 2.14 Mnps

depth 7 before: aggregate 8,396,814 nodes / 3.90 Mnps
depth 7 after:  aggregate 8,348,236 nodes / 4.54 Mnps
```

重い `post_bishop_exchange_bad_66pawn` の profile build depth 6:

```text
before: nodes=1,055,122 movepicker_build_calls=174,351 movegen_pseudo_calls=174,430
after:  nodes=1,035,126 movepicker_build_calls=163,536 movegen_pseudo_calls=163,615
```

この変更は完全な staged generation ではない。
TT手でcutできないノードでは、従来どおり `MovePicker` が全疑似合法手を生成する。
