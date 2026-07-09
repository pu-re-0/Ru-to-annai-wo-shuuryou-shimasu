# C++探索実装リファレンス

## 現在の位置づけ

C++探索は、Python版通常探索の高速なバックエンドとして使う。

Python側は引き続き以下を担当する。

- USIエンジンとしての入出力
- `go btime/wtime/byoyomi/movetime/depth/infinite` の時間配分
- `SearchBackend` / `CppSearchPath` などのUSIオプション
- guided search、モデル読み込み、特徴量エンコード
- C++探索失敗時のPython探索フォールバック

C++側は標準探索だけを担当する。

- SFEN / USI move の読み込み
- 合法手生成
- material評価
- 反復深化
- negamax + alpha-beta
- `movetime` による時間停止
- `info ...` と `bestmove ...` の出力

Mate Attraction / PhiOpen 系のroot ordering実験は標準探索から外し、`old/` に退避済み。

## ファイル構成

```text
cpp/
  Makefile
  README.md      C++ backendのサブディレクトリ分類
  main.cpp       標準入力プロトコル、基本debugコマンド、探索呼び出し
  position/
    position.hpp   局面、駒、手、UndoState、MoveList
    position_common.hpp  小さい共通ヘルパ
    position.cpp   局面初期化、make/unmake、material差分、Zobrist hash差分更新
    position_io.cpp   SFEN/USI読み込み、USI move文字列変換
    position_movegen.cpp   擬似合法手生成、合法手フィルタ、打ち歩詰め判定
    position_attack.cpp   王手判定、利き判定、ピン判定、玉位置参照
    position_rules.cpp   昇格、駒種変換、駒価値、盤内判定などのルール小関数
  search/
    move_ordering.hpp  MovePicker / ScoredMove
    move_ordering.cpp  previous best、TT best、historyの探索順スコア
    search.hpp     SearchResult / Searcher
    search.cpp     反復深化、root探索、negamax + alpha-beta
    search_quiescence.cpp  静止探索
    search_stability.cpp   王周辺安定度評価と静止探索quiet extension判定
    search_tt.cpp  置換表 probe/store
    search_ordering.cpp  history更新、quiet move判定
  profile/
    profile.hpp    探索・手生成profileの型定義
    profile.cpp    profile集計値の実体、reset/accessor、時間計測helper
    profile_output.hpp  debug profile出力の宣言
    profile_output.cpp  debug ordering/searchprofileのUSI出力
```

Python接続側:

```text
engine/cpp_search.py   cpp_search常駐プロセスのadapter
main.py                USIのSearchBackend=cppからCppSearcherを呼ぶ
```

検証・ベンチ:

```text
tests/test_cpp_search_protocol.py   C++バイナリ単体プロトコル
tests/test_cpp_search_adapter.py    Python adapter
tests/test_usi_protocol.py          main.pyのUSI経路
tools/compare_cpp_search.py         Python探索とC++探索の比較
tools/benchmark_cpp_nodes.py        C++探索のnodes/nsベンチ
```

## C++バイナリのプロトコル

`cpp_search` は標準入力からUSI風の最小コマンドを読む。

対応コマンド:

```text
usi
isready
position startpos
position startpos moves 7g7f 3c3d
position sfen <board> <side> <hand> <move_number>
go depth N
go depth N movetime M
debug eval
debug moves
debug ordering <depth>       # RUTO_ORDERING_STATS ビルド時
debug searchprofile <depth>  # RUTO_SEARCH_PROFILE ビルド時
setoption ...
quit
```

`setoption` は現在のC++標準探索では何もしない。Python adapterやGUI経路から送られても壊れないように無視する。

出力例:

```text
info depth 3 score cp 200 nodes 1568 time 1 pv 7g7f
info string search_nodes depth=3 nodes=1568 qnodes=1200 total_nodes=2768
bestmove 7g7f
```

現在のPVはrootのbestmoveのみ。full PV復元は未実装。
`nodes` は従来どおり通常探索ノード数を表す。静止探索を含む作業量を見る場合は、
追加の `info string search_nodes` に出る `qnodes` と `total_nodes` を使う。

## 探索

`cpp/search/search.cpp` の `Searcher` が担当する。

現在の探索:

- depth 1から指定depthまでの反復深化
- rootでも内部nodeでも同じ `negamax`
- alpha-beta pruning
- 固定サイズの置換表
- TT best move ordering
- previous iteration best ordering
- history heuristic
- quiescence search entry point
- quiescence search の仮実装は手番側から見た `material_score()`
- 合法手なし局面は詰み負けとして `-MATE_SCORE` を返す
- rootの1手詰みはdepth 1でも `MATE_SCORE` として扱う
- `movetime` 指定時は一定ノードごとに時間確認
- 時間切れ時は探索中depthを捨て、完了済みの最後のdepthを返す
- `nodes` は完了済みdepthの累積値として出す

時間確認は毎nodeではなく `TIME_CHECK_INTERVAL = 2048` ごとのcountdown方式。
探索速度を落とさないため、現時点ではnodeごとの時計確認やログ出力は入れない。

置換表:

- 既定サイズは `RUTO_TT_BITS=22`、つまり `1 << 22` entries
- compile時に `-DRUTO_TT_BITS=N` で変更可能
- entry は `key`, `depth`, `score`, `flag`, `generation`, `best_move` を持つ
- flag は exact / lower bound / upper bound
- 反復深化の各depthで generation を進める
- `Position::hash_key_` は make/unmake で差分更新する

未実装:

- quiescence search 本体
- quiescence search 内の capture / promotion ordering
- mate distance pruning
- full PV復元
- repetition判定
- 王手 ordering

## 局面表現

`cpp/position/position.hpp` と `cpp/position/position*.cpp` が担当する。

現在の表現:

- 盤面は `std::array<Piece, 81>`
- `Piece` は packed `uint8_t code`
- 持ち駒は先後それぞれ `std::array<uint8_t, 8>`
- 玉位置は `black_king_square_` / `white_king_square_` にキャッシュ
- materialは `material_score_` として局面に保持
- hashは `hash_key_` として局面に保持し、Zobrist tableを使って差分更新
- 探索中は `make_move()` / `unmake_move()` と `UndoState` で戻す
- 手リストは固定長 `MoveList`

速度上の方針:

- 探索nodeで `std::vector<Move>` を作らない
- `Position` コピーはrootや特殊判定以外では避ける
- `make_move()` は探索向けに直接盤面と差分情報を更新する
- 王手判定は玉位置キャッシュを使う

## 合法手生成

実装済み:

- 歩、香、桂、銀、金、角、飛、王
- 成り手
- 持ち駒からの打ち手
- 王手放置除外
- 二歩除外
- 行き所のない駒除外
- 打ち歩詰め除外
- 強制成り
- pinを使った非王手時の高速合法手フィルタ

合法手生成の流れ:

```text
generate_pseudo_legal_moves()
  -> king_safety(side_to_move)
  -> 王手中なら is_legal_candidate()
  -> 非王手なら is_legal_candidate_fast()
  -> legal MoveList
```

非王手時はpin情報で多くの手を軽く通す。
王手中や王移動、打ち歩詰め判定では必要に応じて重い確認を行う。

## Python adapter

`engine/cpp_search.py` の `CppSearcher` がC++探索プロセスを常駐させる。

責務:

- C++バイナリの起動コマンド決定
- `position sfen ...` と `go depth ... movetime ...` の送信
- `info` と `bestmove` の解析
- `SearchInfo` callbackへの変換
- illegal bestmove / timeout / process failure の検出
- 失敗時にPython版 `Searcher` へフォールバック

既定コマンド:

- Unix/WSL: `cpp/cpp_search`
- Windows: `cpp/cpp_search.exe` があれば直接起動
- Windowsでexeがない場合: `wsl.exe bash -lc "cd .../cpp && ./cpp_search"`

`SearchBackend cpp` では同じ `CppSearcher` を再利用するため、複数回の `go` でプロセス起動コストを払わない。

## ビルド

```text
cd cpp
make
```

現在の `Makefile` は単純な `g++` ビルド。

```text
g++ -std=c++17 -O3 -Wall -Wextra -pedantic -o cpp_search \
    -Iposition -Isearch -Iprofile \
    main.cpp position/position.cpp position/position_io.cpp position/position_movegen.cpp \
    position/position_attack.cpp position/position_rules.cpp \
    search/move_ordering.cpp search/search.cpp search/search_quiescence.cpp \
    search/search_stability.cpp search/search_tt.cpp search/search_ordering.cpp \
    profile/profile.cpp profile/profile_output.cpp
```

プロファイル用ビルド例:

```text
make clean
make 'CXXFLAGS=-std=c++17 -O2 -Wall -Wextra -pedantic -DRUTO_SEARCH_PROFILE'
```

TTサイズ変更例:

```text
make clean
make 'CXXFLAGS=-std=c++17 -O3 -Wall -Wextra -pedantic -DRUTO_TT_BITS=20'
```

## 実行例

C++単体:

```text
cd cpp
printf 'position startpos\ngo depth 3\nquit\n' | ./cpp_search
```

Python USI経路:

```text
setoption name SearchBackend value cpp
position startpos
go depth 3
```

対局用:

```text
run_engine.bat
```

`run_engine.bat` は `RUTO_SEARCH_BACKEND=cpp` を設定して `main.py` を起動する。

## ベンチマーク

Python版との比較:

```text
.venv-wsl/bin/python tools/compare_cpp_search.py --depth 3 --time 2.0
```

C++探索単体のnodes/ns:

```text
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 5 --warmups 2 --repeats 9
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 6 --warmups 1 --repeats 5 --csv cpp_nodes.csv
```

`benchmark_cpp_nodes.py` は `cpp_search` を常駐起動し、`go` ごとのwall-clockを `perf_counter_ns()` で測る。
プロセス起動時間は測定に含めない。

直近の目安:

```text
depth 5 aggregate: 約17.0M nodes/sec
depth 6 aggregate: 約12.8M nodes/sec
```

局面によりNPSは大きく変わる。
特に王手局面・持ち駒多数局面・合法手生成の重い局面では固定費が目立つ。

## テスト

C++単体:

```text
.venv-wsl/bin/python -m unittest tests.test_cpp_search_protocol
```

全体:

```text
scripts/test_wsl.sh
```

`python3 -m unittest discover -s tests` でも実行できるが、Python側依存の `cshogi` / `numpy` が無い環境では失敗する。
WSLでは `.venv-wsl/` を使うのが標準。

現在の主な確認範囲:

- C++バイナリの `usi` / `isready`
- `position` と `go depth`
- `movetime` 付き反復深化
- 合法手生成の基本
- 二歩、行き所のない駒、打ち歩詰め、pin、強制成り
- material評価
- Python adapterのプロトコル解析
- C++失敗時のPython fallback
- `main.py` のUSI経路

## 次に足す候補

優先度が高い順:

1. quiescence search
   - 葉で捕獲・成り・王手を静止化する
   - material-only評価の水平線効果を減らす
2. 王手 / evasion 専用生成
   - 王手局面で全疑似合法手からフィルタする量を減らす
   - cut node の1手目命中率を上げる
3. full PV復元
   - `info pv` をroot bestmoveだけでなく複数手にする
4. mate distance
   - 詰みスコアに手数差を入れて、短い詰みと長い詰みを区別する
5. repetition判定
   - 千日手や連続王手の扱いを入れる
6. TT調整
   - table size、replace policy、generation policy の再測定
7. guided searchとの連携
   - verify探索だけC++ backendへ寄せる

避けること:

- 手生成ホットパスで不要な動的確保を増やす
- 毎nodeの時計確認や文字列処理を増やす
- Python版探索を消して比較・fallback手段を失う
- 実験的なroot orderingを標準探索に再混入させる

## old に退避したもの

以下は標準探索から外して `old/` に退避済み。

```text
old/cpp/mate_attraction.*
old/tools/benchmark_cpp_ordering.py
old/tools/inspect_cpp_ordering.py
old/tools/audit_opening_ordering.py
old/tools/benchmark_opening_pruning.py
old/docs/mate_attraction_ordering_tuning_log.md
```

必要になった場合は、標準探索へ直接戻す前に別ブランチまたは別オプションとして再検証する。
