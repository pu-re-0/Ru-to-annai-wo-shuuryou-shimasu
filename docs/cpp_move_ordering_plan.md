# C++ Move Ordering Plan

目的は探索結果を変えずに、同じ depth へ早く到達すること。
通常探索側の ordering は、静止探索で代替しにくい previous / TT / history に絞る。
捕獲・成りの tactical ordering は通常探索から外し、葉では静止探索側で扱う。

長い測定履歴は `docs/detail/cpp_move_ordering_tuning_log2.md` を読む。

## 現在の方式

探索本体では lazy legal `MovePicker` を使う。
`MovePicker` が疑似合法手を段階生成し、`next()` で合法性フィルタを通った手だけ返す。

TT best move がある場合は、`MovePicker` 構築前にその1手だけを先に探索する。
そこで beta cutoff できれば、全疑似合法手生成と採点を避ける。

TT手でcutできなかった場合、`MovePicker` はまず捕獲・成りだけを疑似合法生成する。
このとき自駒マス一覧を保存し、quiet 段ではその一覧から盤上 quiet を生成して盤面の二重走査を避ける。
drop は tactical 段でcutしなかった時点で遅延生成する。
合法性判定は `next()` まで遅延するため、cutoff した場合は残り手の生成や合法性判定を避ける。

通常探索の返却段階:

1. `DirectPreferred`
   - TT手などの preferred move が、まだ tactical 生成に含まれていない quiet/drop なら1手だけ直接試す。
2. `Tactical`
   - 捕獲・成りを先に返す。
   - tactical 同士の MVV-LVA などは通常探索では使わない。
3. `QuietScored`
   - 自駒マス一覧から盤上 quiet を生成し、drop を追加する。
   - preferred / history で `score > 0` の quiet/drop だけを選択ソートで返す。
4. `QuietUnscored`
   - 残りの quiet/drop を生成順で返す。

## 実装済み ordering

- previous iteration best
- TT best move
- history heuristic
- PVS
- quiet/drop staged generation
- evasion dedicated pseudo-legal generation
- TT手の `MovePicker` 前探索
- 静止探索の tactical lazy generation

未実装:

- 静止探索内の捕獲 MVV-LVA
- 王手 ordering の軽量化

## スコア帯

```text
TT move / previous iteration best     +1,000,000
history heuristic                      +0..50,000
tactical / 通常 quiet                  0
```

捕獲 MVV-LVA / 成り ordering は通常探索から外した。
静止探索で tactical move を読む時に、必要なら静止探索専用の ordering として再導入する。
王手 ordering は `RUTO_ENABLE_DIRECT_CHECK_ORDERING` で実験できるが、通常ビルドでは無効。
現状の直接王手判定はノード削減より判定コストが重く、デフォルト採用していない。

## history

quiet move で beta cutoff した手へ `depth²` を加点し、その手より先に探索して
探索直前の alpha を改善できなかった quiet move へ `depth` を減点する。
値は `0..50,000` に収める。
drop は捕獲でも成りでもないため quiet move として扱う。

浅い局面では費用対効果が落ちるため、`negamax()` の `depth <= 1` では history ordering を無効化する。

以前の killer move は history と役割が重複し、静止探索でも代替しにくい独自価値が小さいため削除した。

## 静止探索

通常探索の葉では quiescence search を呼ぶ。
非王手局面では stand pat 後、捕獲・成りを専用の遅延生成で読む。
この生成は旧生成順を保ち、beta cutoff した時点で残りの tactical 候補生成を止める。

王手中の静止探索では evasion 専用疑似合法生成を使う。
両王手は王移動のみ、単王手は王移動に加えて王手駒の捕獲と合駒だけを候補化する。

浅い ply では、王周辺安定度を改善する一部の quiet move だけを追加で読む。
通常探索の quiet/drop staged generation とは別経路で、静止探索側の stability extension として扱う。

## 測定方針

```text
.\tools\benchmark_cpp_nodes.bat --depth 5 --warmups 2 --repeats 9
.\tools\benchmark_cpp_nodes.bat --depth 6 --warmups 1 --repeats 5
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 6 --warmups 1 --repeats 5
```

見る指標:

- `depth_nodes`
- `Mnps`
- `total_Mnps`
- 同じ depth まで到達する時間
- 問題局面で depth 6 まで届くか

単一局面だけで定数を決めない。最低限、標準ケースセットで比較する。

直近の quiet/drop staged generation + 自駒マス一覧再利用では、標準5局面 depth 6 で
二重走査版に対して aggregate `total_Mnps` が約12.6%改善し、同一ノード数で推定時間が約11.2%短縮した。
全疑似合法一括生成版との比較では探索木も変わるため、ノード数と時間の両方を見る。

## ordering比較debug

`RUTO_ORDERING_STATS` ビルドでは、現行 `MovePicker` と全疑似合法候補から作る参照順を比較できる。

```text
debug ordercompare limit 40
debug ordercompare limit 40 preferred 9f9e
```

見る項目:

- `missing_in_staged` / `extra_in_staged`: 返す手集合の差
- `current_duplicates` / `staged_duplicates`: 同じ手の重複返却
- `first_order_mismatch` / `move_count_mismatches` / `max_abs_order_delta`: 順序差
- `score_mismatches` / `stage_mismatches` / `quiet_mismatches`: score、stage、quiet判定の差

`order_compare_row` は同じ行番号の current/staged を左右に出す。
MovePicker を変える時は、まずこの出力で手集合差や重複がないことを確認してから探索ベンチを見る。

現行 `MovePicker` は、捕獲・成りの `score == 0` 手を quiet/drop より前に返す。
参照順は「`score > 0` の手を先に返し、残りは全疑似合法手生成順」のため、捕獲がある局面では順序差が出る。
この順序差は想定内。必ず `missing_in_staged=0` / `extra_in_staged=0` / duplicates なしを維持する。

## PVS 導入時の測定

2026-07-10 に通常探索へ PVS を導入した。
TT手を MovePicker 前に探索できた場合はその手を1手目とし、以後の候補を null window で読む。
TT手がない場合は MovePicker が返した最初の合法手を full window で読む。

標準5局面 depth 6、`warmups=0 repeats=1` の予備測定:

```text
                    nodes      qnodes     total_nodes
PVS disabled     1,771,141   1,467,026     3,238,167
PVS enabled      1,403,481   1,096,442     2,499,923
change              -20.8%      -25.3%        -22.8%
```

5局面すべてで depth 6 の score と bestmove は一致した。
問題局面 `post_bishop_exchange_bad_66pawn` の total nodes は
`2,722,877 -> 2,016,552` で約25.9%減った。

同問題局面の `RUTO_SEARCH_PROFILE` depth 6 では、null window 899,287回に対して
full-window再探索は269回、再探索率は約0.030%だった。
