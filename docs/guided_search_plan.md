# 推論モデル誘導探索メモ

## 現在の状態

推論モデルを将来差し替えられるように、まずは浅い探索とヒューリスティックで候補手を絞る guided search の骨格を実装済み。

通常探索は残してあり、guided search は実験用の探索モードとして使う。

実装済みの主なファイル:

- `engine/search.py`
  - 既存の通常negamax探索
  - `RootCandidate`
  - `Searcher.search_root_candidates()`
- `engine/guided.py`
  - `GuidedSearchConfig`
  - `MovePolicy`
  - `ShallowSearchMovePolicy`
  - `ModelMovePolicy`
  - `GuidedSearcher`
- `engine/features.py`
  - `encode_move_features()`
  - `encode_candidate_features()`
  - `FEATURE_SIZE`
- `engine/model.py`
  - `.npz` 線形モデルの読み込み
  - `load_linear_predictor()`
- `main.py`
  - `SearchMode` USIオプション
  - `GuidedPolicy` USIオプション
  - `ModelPath` USIオプション
  - guided用USIオプション
  - `go guided ...` による一時的なguided探索
  - guided探索中の `stop`
  - guided探索の `info string`
- `tests/test_guided_search.py`
  - guided探索の合法手返却
  - guided探索の停止
  - root候補APIの確認
  - 捕獲・成りの検証候補追加
  - 王手の検証候補追加
  - 通常探索PVの複数手化確認
- `tests/test_features.py`
  - モデル入力特徴量の固定長エンコード
  - `ModelMovePolicy` のpredictor差し替え
- `tests/test_model.py`
  - `.npz` 線形モデル読み込み
  - 壊れたモデル形状の検出
  - predictor失敗時のフォールバック
  - USIモデルオプションの表示

## 使い方

通常探索:

```text
position startpos
go depth 4
```

1回だけguided探索:

```text
position startpos
go guided depth 4
```

USIオプションでguided探索に切り替え:

```text
setoption name SearchMode value guided
position startpos
go depth 4
```

通常探索へ戻す:

```text
setoption name SearchMode value normal
```

guided探索パラメータの調整:

```text
setoption name GuidedRootWidth value 5
setoption name GuidedBranchWidth value 2
setoption name GuidedVerifyDepth value 2
setoption name GuidedDropThreshold value 300
setoption name GuidedShallowDepth value 1
setoption name GuidedShallowPreselectWidth value 8
```

線形モデルで候補手順位付けをする:

```text
setoption name GuidedPolicy value model
setoption name ModelPath value path/to/model.npz
position startpos
go guided depth 4
```

モデルファイル形式:

```text
npz
  weights: shape (FEATURE_SIZE,) または (FEATURE_SIZE, 1) の float配列
  bias: 任意のスカラー
```

`FEATURE_SIZE` は現在 `101`。

モデルが読めない場合や推論中に例外が出た場合は、探索スレッドを落とさず `shallow` policy にフォールバックする。

## 現在の探索の流れ

```text
go guided
  ↓
ShallowSearchMovePolicy で合法手を順位付け
  ↓
root_width 手だけをルート候補として残す
  ↓
候補ごとに branch_width 本だけ深掘り
  ↓
評価値が drop_threshold_cp 以上悪化した枝を打ち切り
  ↓
残った候補を通常探索で verify_depth だけ検証
  ↓
捕獲手・成り手も検証候補に追加
  ↓
王手も検証候補に追加
  ↓
bestmove
```

## 現在のデフォルト値

`engine/guided.py` の `GuidedSearchConfig` に定義。

```text
root_width = 5
branch_width = 2
verify_depth = 2
drop_threshold_cp = 300
shallow_depth = 1
shallow_preselect_width = 8
shallow_time_limit = 0.03
shallow_time_ratio = 0.02
```

`go depth N` の `N` は guided search の深掘り上限として使う。

## 時間と深さの扱い

`main.py` の `parse_go_limits()` でUSIの `go` コマンドを `GoLimits` に変換する。

現在の方針:

- `go depth N`
  - 深さ `N` を優先する
  - 時間上限は `DEPTH_ONLY_TIME_LIMIT = 300.0` 秒
  - `stop` で止める前提
- `go movetime M`
  - `M` ミリ秒から安全マージン `50ms` を引く
  - 最低 `0.1` 秒は使う
- `go btime/wtime ...`
  - 手番側の残り時間を `TIME_DIVISOR = 30` で割る
  - `binc/winc` と `byoyomi` は80%だけ加算
  - 1手に使う時間は最大 `MAX_TIME_CONTROL_LIMIT = 10.0` 秒
  - 最後に安全マージン `50ms` を引く
- `go depth N btime/wtime ...`
  - 深さ `N` は探索深さ上限
  - 時間は持ち時間から配分
  - depth単独とは違い、300秒上限にはしない
- `go infinite`
  - 長時間上限 `INFINITE_TIME_LIMIT` を設定し、基本的に `stop` 待ち

guided探索内部の方針:

- `go depth N` の `N` は深掘り上限
- `ShallowSearchMovePolicy` の浅い探索は、全体時間の `shallow_time_ratio` か `shallow_time_limit` の小さい方を使う
- 現在のデフォルトでは、浅い探索1回あたり最大 `0.03` 秒
- 最後の検証探索は、残り時間を検証候補数で割って使う
- `verify_depth` は `go depth N` を超えない

## 各層の確認

現在の実装は、次の層に分けて確認する。

### 1. USI入出力層

対象:

- `main.py`

責務:

- `usi` / `isready` / `position` / `go` / `stop` / `quit` の処理
- `SearchMode` とguided用USIオプションの受付
- `GuidedPolicy` と `ModelPath` の受付
- 通常探索とguided探索の切り替え
- 探索スレッドの起動、停止要求、`bestmove` 出力

確認観点:

- 不正な `go` は探索を続けず `bestmove resign` で止まる
- `stop` が通常探索とguided探索の両方で効く
- `go guided ...` と `setoption name SearchMode value guided` が同じ探索経路に入る

### 2. 時間・深さ制御層

対象:

- `main.py`
- `tests/test_go_limits.py`

責務:

- `go` コマンドを `GoLimits` に変換する
- `depth`、`movetime`、`btime/wtime`、`byoyomi`、`infinite` を探索上限へ落とし込む

確認観点:

- depth単独では深さを優先し、長めの上限時間を使う
- 持ち時間指定では安全マージンを引く
- 秒読みのみでは使い切りを避ける
- guided探索の浅い順位付けと最後の検証探索に残り時間が渡る

### 3. 通常探索層

対象:

- `engine/search.py`

責務:

- negamax + alpha-beta の通常探索
- iterative deepening
- `SearchContext` による時間切れ・停止チェック
- `SearchResult.pv` の複数手化
- `search_root_candidates()` によるroot候補取得

確認観点:

- 通常探索が合法手を返す
- PVが複数手で復元される
- guided探索から検証用探索として呼んでも停止できる

### 4. 評価関数層

対象:

- `engine/evaluate.py`
- `tests/test_evaluate.py`

責務:

- 駒得評価
- 持ち駒評価
- 軽量な位置評価

確認観点:

- 初期局面は0
- 左右対称な自然手で評価が偏らない
- 駒得が評価に反映される
- 評価追加でnpsが落ちすぎていないか測る

### 5. guided探索層

対象:

- `engine/guided.py`
- `tests/test_guided_search.py`

責務:

- `MovePolicy` による候補手順位付け
- root候補の幅制限
- narrow line の深掘り
- 評価悪化時の枝打ち切り
- 捕獲・成り・王手の検証候補追加
- 最後の通常探索による軽い検証

確認観点:

- guided探索が合法手を返す
- `stop` で中断しても可能な範囲で `bestmove` を返す
- 戦術的な候補手がroot上位に無くても検証対象へ戻る
- 通常探索の検証を通すため、完全にモデル任せになっていない

### 6. 特徴量・モデル接続層

対象:

- `engine/features.py`
- `engine/guided.py` の `ModelMovePolicy`
- `engine/model.py`
- `tests/test_features.py`
- `tests/test_model.py`

責務:

- 候補手ごとの固定長特徴量を作る
- `predictor(features)` の出力で候補手を並べ替える
- predictor未指定時は浅い探索系の方針にフォールバックする
- `.npz` の線形モデルを `predictor` に変換する
- `GuidedPolicy=model` と `ModelPath` からモデル方針を選ぶ

現在の特徴量:

```text
FEATURE_SIZE = 101
```

確認観点:

- 1手の特徴量が `(101,)` の `np.float32` になる
- 複数候補は `(候補手数, 101)` になる
- drop、promotion、from/to が候補手特徴量に入る
- predictorのスコア順で `ModelMovePolicy` が候補手を並べる
- 壊れたモデル形状は `ModelLoadError` で検出する
- モデル読み込み失敗時は `info string` を出して shallow にフォールバックする

未実装:

- 実モデルの学習・推論

### 7. テスト・計測層

対象:

- `tests/`
- 今後追加するベンチスクリプト

責務:

- 壊れた入力、停止、探索結果、特徴量の退行を検出する
- 通常探索とguided探索の速度・候補品質を比較する

確認観点:

- `compileall` が通る
- `unittest discover` が通る
- `go depth` と `go guided depth` の最小手動確認ができる
- npsとノード数を継続的に見られる

## 各クラスの役割

### `Searcher`

通常negamax探索。

役割:

- 通常探索
- guided search の最後の検証
- guided search が弱い局面での比較対象
- root候補APIの提供

このクラスは今後も残す。

### `RootCandidate`

通常探索から候補手を複数返すためのデータ。

現在の主な用途:

- テストで候補手APIを確認
- 今後 `MovePolicy` の候補生成に使える

### `MovePolicy`

合法手を順位付けする差し替え口。

将来的に推論モデルを入れる場合は、このインターフェースに合わせる。

```python
class MovePolicy:
    def rank_moves(
        self,
        board: cshogi.Board,
        moves: list[int],
        stop_requested: Callable[[], bool] | None = None,
    ) -> list[ScoredMove]:
        ...
```

### `ShallowSearchMovePolicy`

現在使っている候補手順位付け。

やっていること:

- 既存の `MoveOrdering` で捕獲・成りを優先
- 上位 `shallow_preselect_width` 手だけ浅い探索で評価
- 残りの手は軽いヒューリスティック評価
- スコア順に並べる

### `ModelMovePolicy`

推論モデルを接続するための候補手順位付け。

現在は `predictor` を差し込める形だけ実装済み。

```python
def predictor(features: np.ndarray) -> np.ndarray:
    ...
```

`predictor` がない場合は `ShallowSearchMovePolicy(shallow_depth=0)` にフォールバックする。

### `engine/features.py`

モデル入力用の固定長特徴量を作る。

現在の特徴量サイズ:

```text
FEATURE_SIZE = 101
```

内訳:

```text
盤上81マスの駒コード正規化: 81
先手持ち駒: 7
後手持ち駒: 7
手番: 1
候補手特徴量: 5
```

候補手特徴量の内訳:

```text
from square
to square
drop piece
is drop
is promotion
```

複数候補は `encode_candidate_features(board, moves)` で `(候補手数, 101)` の `np.float32` 配列になる。

### `GuidedSearcher`

guided search 本体。

やっていること:

- `MovePolicy` でルート候補を複数作る
- 各候補を細く深掘りする
- 評価が大きく悪化した枝を打ち切る
- 最後に通常探索で候補を検証する
- `request_stop()` で停止できる

## `stop` 対応

guided search でも通常探索と同じように `request_stop()` を持つ。

停止チェックしている場所:

- ルート候補のループ
- 深掘り中の各局面
- `MovePolicy` の順位付け中
- 最後の検証探索前

停止時も、可能な範囲でそれまでに見つけた候補から `bestmove` を返す。

## 実装済みチェック

- `SearchResult.pv` を複数手として使う
- `Searcher.search_root_candidates()` を追加
- `MovePolicy` を追加
- `ShallowSearchMovePolicy` を追加
- `GuidedSearcher` を追加
- `GuidedSearcher` の単体テストを追加
- `main.py` で通常探索とguided探索を切り替える
- `SearchMode` USIオプションを追加
- guided用USIオプションを追加
- `go guided ...` を追加
- guided探索中の `stop` を確認
- `info string guided ...` の探索ログを追加
- 検証候補に捕獲手・成り手を追加
- 検証候補に王手を追加
- 通常探索のPVを複数手に改善
- モデル入力特徴量を追加
- `ModelMovePolicy` の土台を追加
- `.npz` 線形モデル読み込みを追加
- `GuidedPolicy` / `ModelPath` のUSIオプションを追加
- モデル読み込み失敗時のshallowフォールバックを追加

未実装:

- 実戦ログなどから学習したモデル本体
- guided探索の効果測定ベンチ

## 次にやるとよいこと

### 1. 学習用データと重み作成を追加する

現在は `.npz` 線形モデルを読み込む口だけある。

次は実戦ログ、自己対局、通常探索の教師評価などから `weights` と `bias` を作る処理を追加する。

### 2. guided探索の効果測定を追加する

通常探索とguided探索で、同じ局面・同じ時間の `bestmove`、`score`、`nodes`、`nps` を比較する簡単なベンチを作る。

### 3. モデル形式を強くするか決める

線形モデルで効果が薄い場合は、次の候補を検討する。

- `onnxruntime`
- PyTorch
- 小さい多層パーセプトロンを `numpy` で実装

## 注意点

### 最善手1つだけを深掘りしない

浅い探索や推論モデルは間違える。

最善手1つだけに絞ると、序盤で間違えた時に修正できない。

最低でもルートでは3から5手を残す。

### 評価値の符号に注意する

`evaluate()` は先手有利なら正、後手有利なら負。

通常探索では手番側から見た評価へ変換している。

guided探索の枝打ち切りは、現在 `root_turn` から見た評価で見ている。今後ロジックを変える時は、どの手番から見た評価なのかを明確にする。

### 通常探索の検証を必ず残す

推論モデルや選択探索だけで決めると、短い読み抜けが起きやすい。

最後に通常探索で検証する構造は残す。

### 通常探索は消さない

guided探索は実験的な探索。

通常探索は比較対象、検証用、フォールバックとして必要。

## 現在確認済みの動作

確認コマンド:

```text
.venv/Scripts/python.exe -m compileall -q main.py engine tests
.venv/Scripts/python.exe -m unittest discover -s tests -v
```

確認済み:

- 通常探索 `go depth 2`
- guided探索 `go guided depth 4`
- guided探索 `go guided depth 1`
- `setoption name SearchMode value guided`
- guided用USIオプション
- `info string guided ...`
- guided探索中の `stop`
- 捕獲手・成り手の検証候補追加
- 王手の検証候補追加
- モデル入力特徴量 `FEATURE_SIZE = 101`
- `ModelMovePolicy` のpredictor差し替え
- `.npz` 線形モデルの読み込み
- `GuidedPolicy=model` と `ModelPath` のUSI経由実行
- モデル読み込み失敗・推論失敗時のフォールバック

今回の層確認:

- USI入出力層: `usi`、`isready`、通常探索、guided探索の最小コマンドを確認
- 時間・深さ制御層: `tests/test_go_limits.py` を確認
- 通常探索層: root候補、PV複数手、停止を確認
- 評価関数層: 初期局面、左右対称、駒得を確認
- guided探索層: 合法手返却、停止、戦術候補追加、検証探索を確認
- 特徴量・モデル接続層: shape、dtype、drop特徴量、predictor順位付けを確認
- テスト・計測層: `compileall` と `unittest discover` を確認

guided探索中の `stop` は、実測で約0.17秒程度で `bestmove` が返った。
