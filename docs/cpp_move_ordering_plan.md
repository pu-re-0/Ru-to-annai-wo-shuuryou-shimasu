# C++ Move Ordering Plan

目的は探索結果を変えずに、同じ depth へ早く到達すること。
静止探索導入に備えて、通常探索側の ordering は静止探索で代替しにくいものに絞る。

長い測定履歴は `docs/detail/cpp_move_ordering_tuning_log.md` を読む。

## 現在の方式

探索本体では lazy legal `MovePicker` を使う。
`MovePicker` が疑似合法手を内部生成し、`next()` で合法性フィルタを通った手だけ返す。

TT best move がある場合は、`MovePicker` 構築前にその1手だけを先に探索する。
そこで beta cutoff できれば、全疑似合法手生成と採点を避ける。

TT手でcutできなかった場合、現状の `MovePicker` は全疑似合法手を生成する。
合法性判定は `next()` まで遅延するため、cutoff した場合は残り手の合法性判定を避ける。
通常探索では previous / TT / history だけを採点し、捕獲・成りの tactical ordering は静止探索側へ寄せる。

## 実装済み ordering

- previous iteration best
- TT best move
- history heuristic

未実装:

- 静止探索
- 静止探索内の捕獲 MVV-LVA
- 静止探索内の成り扱い
- 王手 ordering

## スコア帯

```text
TT move / previous iteration best     +1,000,000
history heuristic                      +0..50,000
通常手                                 0
```

捕獲 MVV-LVA / 成り ordering は通常探索から外した。
静止探索で tactical move を読む時に、静止探索専用の ordering として再導入する。
王手 ordering は未実装。手を一度指して確認すると重いため、ベンチを見てから入れる。

## history

quiet move で beta cutoff した手だけを対象にする。
drop は捕獲でも成りでもないため quiet move として扱う。

浅い局面では費用対効果が落ちるため、`negamax()` の `depth <= 1` では history ordering を無効化する。

以前の killer move は history と役割が重複し、静止探索でも代替しにくい独自価値が小さいため削除した。

## 測定方針

```text
.\tools\benchmark_cpp_nodes.bat --depth 5 --warmups 2 --repeats 9
.\tools\benchmark_cpp_nodes.bat --depth 6 --warmups 1 --repeats 5
```

見る指標:

- `depth_nodes`
- `Mnps`
- 同じ depth まで到達する時間
- 問題局面で depth 6 まで届くか

単一局面だけで定数を決めない。最低限、標準ケースセットで比較する。

## ordering比較debug

`RUTO_ORDERING_STATS` ビルドでは、現行 `MovePicker` と staged 候補の返却順を比較できる。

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
staged 候補を変える時は、まずこの出力で旧順序との差分を確認してから探索ベンチを見る。

staged 候補でも、旧 `MovePicker` の順序規則を守る。
具体的には `score > 0` の手だけをスコア順に返し、`score == 0` の手は疑似合法手生成順のまま返す。
この規則を破ると、無加点の打ち手が無加点の盤上quietより前に出て探索木が大きく変わる。
