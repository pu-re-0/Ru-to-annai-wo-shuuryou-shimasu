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
  -Iposition -Isearch -Iprofile \
  main.cpp position/position.cpp position/position_io.cpp position/position_movegen.cpp \
  position/position_attack.cpp position/position_rules.cpp \
  search/move_ordering.cpp search/search.cpp search/search_quiescence.cpp \
  search/search_stability.cpp search/search_tt.cpp search/search_ordering.cpp \
  profile/profile.cpp profile/profile_output.cpp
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

## 静止探索導入後のコスト

2026-07-08 に、静止探索の専用カウンタを `RUTO_SEARCH_PROFILE` へ追加した。
2026-07-09 に、通常の `info` 出力にも `qnodes` と `total_nodes` を追加した。
`nodes` は従来どおり通常探索ノード数、`qnodes` は静止探索の再帰呼び出し数、
`total_nodes = nodes + qnodes` は静止探索を含む総訪問局面数として扱う。

プロファイルビルド:

```text
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -DRUTO_SEARCH_PROFILE \
  -o /tmp/ruto_cpp_search_profile \
  -Icpp/position -Icpp/search -Icpp/profile \
  cpp/main.cpp cpp/position/position.cpp cpp/position/position_io.cpp \
  cpp/position/position_movegen.cpp cpp/position/position_attack.cpp \
  cpp/position/position_rules.cpp cpp/search/move_ordering.cpp \
  cpp/search/search.cpp cpp/search/search_quiescence.cpp \
  cpp/search/search_stability.cpp cpp/search/search_tt.cpp \
  cpp/search/search_ordering.cpp cpp/profile/profile.cpp \
  cpp/profile/profile_output.cpp
```

標準5ケースの静止探索プロファイル:

```text
python3 tools/profile_cpp_quiescence.py --depth 6 --command /tmp/ruto_cpp_search_profile
```

2026-07-09 時点の depth 6 profile build:

```text
case,nodes,qnodes,total_nodes,elapsed_ms,q_root_ms,q_calls_per_node,q_calls_per_total_node,q_calls_per_root,tactical_generated,tactical_searched,tactical_waste_rate,quiet_generated,quiet_accepted,quiet_reject_rate,stand_pat_cutoff_rate
startpos,94381,79358,173739,47,14.615,0.841,0.457,1.096,8665,6921,0.201,0,0,0.000,0.763
bishop_capture_after_pawn_pushes,107469,126330,233799,87,35.766,1.175,0.540,1.758,79425,54477,0.314,0,0,0.000,0.372
post_bishop_exchange_bad_66pawn,5235680,5040374,10276054,2038,752.289,0.963,0.490,1.036,273992,175853,0.358,0,0,0.000,0.895
rook_captures_loose_pawn,14358,9327,23685,6,1.358,0.650,0.394,1.166,1636,1326,0.189,0,0,0.000,0.577
after_common_opening_moves,178471,147098,325569,106,28.772,0.824,0.452,1.173,31312,21722,0.306,0,0,0.000,0.650
aggregate,5630359,5402487,11032846,2284,832.800
```

読み方:

- `q_root_ms` は通常探索の葉から呼ばれた静止探索サブツリー全体の時間。profile build では標準5ケース合計で 833ms。
- `q_calls_per_node` は通常探索ノード1個あたりの静止探索呼び出し数。depth 6 では 0.65-1.18 程度。
- `q_calls_per_total_node` は静止探索を含む総訪問局面数に対する静止探索比率。depth 6 では約0.39-0.54。
- `q_calls_per_root` は通常探索の葉1個あたり静止探索が何局面へ広がったか。depth 6 では 1.04-1.76 程度で、stand pat cutoff により深い静止探索はかなり止まっている。
- `tactical_waste_rate` は tactical 候補生成数のうち実際に探索されなかった割合。標準5ケースでは 31-59%。主に疑似合法だが非合法、または先行手の beta cutoff 後に残った候補。
- `quiet_generated` は今回の標準5ケース depth 6 では 0。stability quiet extension は条件がかなり狭く、このセットではコスト要因になっていない。

静止探索 ON/OFF の通常 O3 depth 6 比較:

```text
ON:  aggregate 5,630,359 nodes / 5,402,487 qnodes / 11,032,846 total_nodes / 3.29 Mnps / 6.46 total_Mnps
OFF: aggregate 6,869,212 nodes / 0 qnodes / 6,869,212 total_nodes / 6.86 Mnps / 6.86 total_Mnps
```

静止探索により通常探索ノードは約18%減るが、静止探索局面を含めると総訪問局面数は約61%増える。
通常ノード基準の Mnps は静止探索の裏側コストを過大に悪く見せるため、
静止探索 ON/OFF や静止探索内部の改善比較では `total_Mnps` も併用する。
現状の主な無駄は tactical 候補を一括生成してから legality / cutoff で捨てる部分で、次の候補は静止探索側の staged generation と capture ordering。
