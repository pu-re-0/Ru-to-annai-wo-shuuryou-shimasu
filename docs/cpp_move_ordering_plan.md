# C++ Move Ordering Plan

目的は探索結果を変えずに、同じ depth へ早く到達すること。
評価関数改善や静止探索は別課題として扱う。

長い測定履歴は `docs/cpp_move_ordering_tuning_log.md` を読む。

## 現在の方式

探索本体では lazy legal `MovePicker` を使う。
`MovePicker` が疑似合法手を内部生成し、`next()` で合法性フィルタを通った手だけ返す。

優先対象だけ staged selection ordering で取り出し、quiet move は必要になるまで重い採点をしない。
cutoff した場合は残り手の合法性判定を避ける。

## 実装済み ordering

- previous iteration best
- TT best move
- 捕獲 MVV-LVA
- 成り
- killer move
- history heuristic

未実装:

- 王手 ordering

## スコア帯

```text
TT move / previous iteration best     +1,000,000
捕獲 MVV-LVA                           +500,000 + captured_value * 16 - attacker_value
成り                                   +80,000 + promoted_gain
killer move                            +60,000
history heuristic                      +0..50,000
通常手                                 0
```

王手 ordering は未実装。手を一度指して確認すると重いため、ベンチを見てから入れる。

## killer / history

quiet move で beta cutoff した手だけを対象にする。
drop は捕獲でも成りでもないため quiet move として扱う。

浅い局面では費用対効果が落ちるため、`negamax()` の `depth <= 1` では killer/history ordering を無効化する。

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
