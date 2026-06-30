# C++探索移行計画

## 背景

Python版の通常探索は、次の改善を入れても深さ5前後で速度限界が見えている。

- negamax + alpha-beta
- material score の delta 更新
- TT best move ordering
- killer move
- transposition table の score/depth/bound 再利用

Python実装では、再帰、合法手ループ、`push`/`pop`、dict参照、関数呼び出しのオーバーヘッドが大きい。今後の主な速度改善は、通常探索本体をC++へ移す方が効果が大きい。

## 方針

一気に全体をC++化しない。まず探索本体だけをC++バイナリとして分離する。

Python側に残すもの:

- `main.py` のUSI入出力
- `parse_go_limits()` などの時間制御
- guided search の実験コード
- モデル読み込み、特徴量、推論policy
- benchmark/test スクリプト

C++側へ移すもの:

- 通常探索 `Searcher`
- move ordering
- material delta
- transposition table
- killer move
- 評価関数

## 最初のゴール

C++バイナリ `cpp_search` を作り、1局面に対して通常探索の `bestmove` を返せるようにする。

最初はPythonから子プロセスとして呼ぶ。

```text
Python main/guided
  -> cpp_search
       input: position, depth/time limit
       output: info lines + bestmove
```

pybind11などのバインディングは最初は使わない。ビルドとABIの問題を避け、C++単体でも動作確認しやすくするため。

## 最小プロトコル

C++探索バイナリは標準入力から簡易コマンドを読む。

```text
position startpos
position startpos moves 7g7f 3c3d
go depth 5
quit
```

出力はUSI風にする。

```text
info depth 1 score cp 0 nodes 30 time 1 pv 7g7f
info depth 2 score cp 0 nodes 500 time 5 pv 7g7f 3c3d
bestmove 7g7f
```

この形にしておくと、将来C++側をそのままUSIエンジン化しやすい。

## Python側の接続案

最初は `engine/cpp_search.py` のような薄いadapterを作る。

責務:

- C++バイナリのパス管理
- `position` と `go` の送信
- `info` と `bestmove` の読み取り
- timeout時のプロセス終了
- 失敗時はPython版 `Searcher` にフォールバック

Python版 `Searcher` はすぐ消さない。比較・フォールバック・テスト用に残す。

## 合法手生成について

合法手生成を自作しない。ここが一番バグりやすく、時間がかかる。

候補:

- 既存の将棋エンジン実装を参考にする
- やねうら王系のmove generationを調査する
- cshogiのC++コアを直接使えるか調査する
- 最初は既存実装を利用できる形を優先する

判断基準:

- Windows上でビルドしやすい
- SFEN/USI moveを扱いやすい
- ライセンスがプロジェクト方針に合う
- 最小探索を作るまでの工数が小さい

## 段階的な作業

### Phase 1: 仕様固定

- `docs/cpp_search_migration_plan.md` を作る
- C++バイナリの入出力プロトコルを決める
- Python版 benchmark の局面セットを移行検証に使う

### Phase 2: C++探索プロトタイプ

- `cpp/` ディレクトリを作る
- C++ビルド方法を決める
  - 最初は単純な `g++` または `CMake`
- `cpp_search` が `position` と `go depth N` を受ける
- depth 1-2 で合法手を返す

現在の到達点:

- `cpp_search` の標準入出力プロトコルを実装済み
- `position startpos` / `position sfen ...` / `moves ...` の読み込みを実装済み
- 駒得評価 `material_score()` を実装済み
- 擬似合法手生成を実装済み
  - 歩、香、桂、銀、金、角、飛、王
  - 成り手
  - 持ち駒からの打ち手
- 合法手フィルタを実装済み
  - 王手放置除外
  - 二歩、行き所のない駒、打ち歩詰め除外
  - 強制成り
- depth 1 以上の negamax + alpha-beta を実装済み
  - leaf評価は手番側から見た `material_score()`
  - 現時点のPV出力はrootのbestmoveのみ

未実装:

- C++側のTT、killer move、material delta
- full PV復元

### Phase 3: Python版との比較

- `tools/benchmark_positions.py` と同じ局面で比較
- 比較項目:
  - `bestmove`
  - `score`
  - `depth`
  - `nodes`
  - `time_ms`
- 完全一致を必須にしない。合法手、明らかな捕獲、速度を優先して見る。

現在の到達点:

- `tools/compare_cpp_search.py` を追加済み
- Python通常探索とC++探索を同じ局面、同じdepthで比較可能
- 比較項目:
  - `bestmove`
  - `score`
  - `depth`
  - `nodes`
  - `time_ms`
  - `pv`
- depth 3 / depth 4 の比較で全ケースPASS
  - scoreは全ケース一致
  - bestmoveは同点局面で差が出る
  - C++側のPVは現時点ではrootのbestmoveのみ

実行例:

```text
.venv/Scripts/python.exe tools/compare_cpp_search.py --depth 3 --time 2.0
```

WSL上のC++バイナリをWindows venvから呼ぶ場合、スクリプトは `wsl.exe` 経由で `cpp/cpp_search` を起動する。

### Phase 4: Python adapter

- `engine/cpp_search.py` を追加
- `main.py` の通常探索でC++探索を選べるようにする
- 失敗時はPython探索へフォールバック

想定USIオプション:

```text
option name SearchBackend type combo default python var python var cpp
option name CppSearchPath type string default
```

現在の到達点:

- `engine/cpp_search.py` を追加済み
- `setoption name SearchBackend value cpp` で通常探索をC++ backendに切り替え可能
- `setoption name CppSearchPath value ...` でC++探索バイナリのパスを指定可能
- `CppSearchPath` 未指定時:
  - Windows側では `cpp/cpp_search.exe` があれば直接起動
  - なければ `wsl.exe` 経由で `cpp/cpp_search` を起動
  - Unix側では `cpp/cpp_search` を起動
- C++探索プロセスは `CppSearcher` 内で常駐し、通常探索の `go` 間で再利用
- `stop` や異常終了時はC++プロセスを終了し、次回探索で再起動
- C++探索の失敗時はPython通常探索へフォールバック
- C++側は `go depth N movetime M` に対応済み
  - iterative deepening で `depth 1..N` を順に読む
  - 時間切れ時は探索中のdepthを破棄し、完了済みの最後のdepthのbestmoveを返す
  - `nodes` は完了済みdepthの累積値として出力
- guided search は現時点ではPython backendのまま

Windows実行経路の注意:

- Windows の `.venv/Scripts/python.exe` から `SearchBackend cpp` を使う場合、`cpp/cpp_search.exe` が存在すれば直接起動
- `cpp/cpp_search.exe` が存在しない場合、`engine/cpp_search.py` は `wsl.exe` 経由でLinux版 `cpp/cpp_search` を起動

```text
Windows Python
  -> engine/cpp_search.py
  -> wsl.exe bash -lc "cd '/mnt/c/.../cpp' && ./cpp_search"
```

- この経路で WSL が不安定な場合、`WSL ERROR: UtilBindVsockAnyPort:307: socket failed 1` が出ることがある
- 回避策:
  - `set RUTO_SEARCH_BACKEND=python`
  - Windowsネイティブの `cpp_search.exe` を用意して `RUTO_CPP_SEARCH_PATH` に指定
  - `wsl --shutdown` でWSLを再起動

性能改善:

- `Position` に玉位置をキャッシュし、王手判定時の81マス走査を削減済み
- 玉の安全判定を「全駒から玉を見る」方式から「玉から周囲・射線を見る」方式へ変更済み
- `Position` に `material_score_` を持たせ、`apply_move()` で差分更新済み
- pin情報を使った非王手時の高速合法手フィルタを実装済み
- `is_in_check()` と `pinned_pieces()` の合法手生成用スキャンを `KingSafety` に統合済み
- 探索側を `Position` コピーから `make_move()` / `unmake_move()` に変更済み
- `make_move()` は探索向けに直接更新し、`apply_move()` 経由を避けるように変更済み
- 王移動の合法性チェックは `make_move()` を通さず、盤面2マスと玉位置だけを一時変更して判定済み
- `std::vector<Move>` による毎nodeの手リスト生成をやめ、固定長 `MoveList` に変更済み
- 歩打ち詰め判定は、歩打ちが相手玉へ直接王手する場合だけ重い判定へ進むように早期return済み
- 持ち駒あり局面のdrop生成を高速化済み
  - 手駒なしは即return
  - 空きマスと自歩筋を1回だけ収集
  - 二歩、歩/香の最終段、桂の最終二段を生成前に除外
- timed search の時間確認は modulo ではなく countdown 方式へ変更済み
- 盤面表現を圧縮済み
  - `Piece` は packed `uint8_t code` 化で 1 byte
  - `Move` は 4 bytes
  - `MoveList` は `Move[640] + count` で 2564 bytes
  - `UndoState` は 12 bytes
  - `Position` は 104 bytes
- depth 6 の比較では、C++探索本体はPython通常探索比で概ね10〜55倍程度のNPSを確認
  - 局面により幅が大きい
  - 王手局面・持ち駒多数局面では固定費が目立つ

未実装/次候補:

- C++側 transposition table
  - Zobrist hash
  - `score / depth / bound / bestmove` 再利用
  - iterative deepening の浅い探索結果を深い探索に活かす
- C++側 move ordering
  - TT best move
  - capture first / promotion first
  - killer move
- full PV 復元
- 王手時専用の合法手生成
- guided search のC++ backend連携

### Phase 5: guided search連携

- guided search の最後のverify探索をC++探索へ寄せる
- `ShallowSearchMovePolicy` は最初はPythonのままでもよい
- C++側にroot候補スコアAPIが必要なら別途追加する

## 完了条件

最初の完了条件:

- C++探索が `position startpos` と `go depth N` を処理できる
- `tools/benchmark_positions.py` 相当の局面で全て合法手を返す
- depth 5でPython版より明確に速い
- Python側がC++探索失敗時にPython探索へフォールバックできる

## 注意点

- C++移行中もPython版通常探索は残す
- guided search の実験速度を落とさない
- 合法手生成の自作を避ける
- まず強さより速度と安定性を優先する
- C++側をいきなりモデル推論に接続しない
