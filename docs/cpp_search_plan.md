# C++探索プラン

C++探索は Python USI engine の高速な標準探索 backend。
Python 側は USI 入出力、時間配分、USI option、guided search、fallback を担当する。
C++ 側は SFEN/USI move 読み込み、合法手生成、material 評価、反復深化、negamax + alpha-beta、move ordering、置換表を担当する。

詳細な実装リファレンスは `docs/detail/cpp_search_reference.md` を読む。

## 現在の探索

- 反復深化
- negamax + alpha-beta + PVS
- quiescence search entry point (temporary material-only stub)
- material 評価
- lazy legal `MovePicker`
- previous iteration best / TT best / history ordering
- 固定サイズの置換表
- 増分 Zobrist hash
- `movetime` による時間停止

PVS は各ノードの最初の合法手を full window で読み、2手目以降を null window で確認する。
null window で alpha を超えて beta に届かなかった手だけ full window で再探索する。
比較用に `RUTO_DISABLE_PVS` で無効化できる。

時間切れなどでdepth 1も完了しなかった場合は、期限切れの探索を再実行せず、
ルートの合法手を直接1手返す。合法手がある局面で `bestmove resign` へ落ちることを防ぐ。

## 未実装

- quiescence search 本体
- quiescence search 内の capture / promotion ordering
- mate distance pruning
- full PV 復元
- repetition 判定
- 王手 ordering
- 王手 / evasion 専用生成

## 次の候補

優先度が高い順:

1. quiescence search
2. 王手 / evasion 専用生成
3. full PV 復元
4. mate distance
5. repetition 判定
6. TT の table size / replace policy / generation policy 再測定
7. guided search の verify 探索を C++ backend へ寄せる

## 守る方針

- 探索 hot path で不要な動的確保を増やさない。
- 毎 node の時計確認や文字列処理を増やさない。
- Python 版探索は比較・fallback 手段として残す。
- 実験的な root ordering を標準探索に混ぜ直さない。
