# Ru-to-annai-wo-shuuryou-shimasu
自作将棋AI

## 現在の探索

- cshogi
- 自作negamax探索
- USI対応

## 設計メモ

- `docs/guided_search_plan.md`: guided search の現在設計
- `docs/cpp_search_plan.md`: C++探索実装メモ
- `docs/testing_environment.md`: Windows/WSL のテスト環境整理

## テスト環境

環境診断:

```text
python3 tools/check_test_env.py
```

WSL 側で全体テスト:

```text
scripts/setup_wsl_venv.sh
scripts/test_wsl.sh
```

テストは WSL の `.venv-wsl/` を標準にします。詳細は `docs/testing_environment.md` を参照してください。

## C++探索プロトタイプ

```text
cd cpp
make
printf 'position startpos\ngo depth 3\nquit\n' | ./cpp_search
```

現在は合法手生成、material評価、depth指定のnegamax + alpha-betaまで実装しています。

Python版との比較:

```text
.venv/Scripts/python.exe tools/compare_cpp_search.py --depth 3 --time 2.0
```

C++探索の nodes/ns ベンチ:

```text
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 5 --warmups 2 --repeats 9
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 6 --warmups 1 --repeats 5 --csv cpp_nodes.csv
```

WindowsのVSCodeターミナルから実行する場合:

```text
tools\benchmark_cpp_nodes.bat --depth 5 --warmups 2 --repeats 9
tools\benchmark_cpp_nodes.bat --depth 6 --warmups 1 --repeats 5 --csv cpp_nodes.csv
```

C++評価値の確認:

```text
.venv-wsl/bin/python tools/check_cpp_eval.py --random-games 20 --plies 80
.venv-wsl/bin/python tools/check_cpp_eval.py --position "startpos moves 7g7f 3c3d"
```

USIからC++ backendを使う:

```text
setoption name SearchBackend value cpp
position startpos
go depth 3
```

`SearchBackend cpp` ではC++探索プロセスを常駐させ、複数回の `go` で再利用します。

対局用の `run_engine.bat` は `RUTO_SEARCH_BACKEND=cpp` を設定して起動するため、通常対局ではC++ backendが既定になります。
ShogiHome / 将棋所には、この `run_engine.bat` を USI エンジンとして登録してください。
GUI側で切り替える場合は、エンジン設定の `SearchBackend` を `python` または `cpp` に変更してください。
時間制御付きの `go btime ... wtime ...` では、Python adapterがC++側へ `movetime` を渡します。
C++側は iterative deepening で、時間内に完了した最後のdepthの最善手を返します。
明示的な `go depth N` は最大depthとして扱い、時間があればそこまで読みます。

起動時の既定値は環境変数でも指定できます。

```text
set RUTO_SEARCH_BACKEND=cpp
set RUTO_CPP_SEARCH_PATH=C:\path\to\cpp_search.exe
```

Windows の `.venv/Scripts/python.exe` から `SearchBackend cpp` を使う場合、
`cpp/cpp_search.exe` が存在しなければ `engine/cpp_search.py` は `wsl.exe` 経由で
Linux版 `cpp/cpp_search` を起動します。

```text
Windows Python
  -> engine/cpp_search.py
  -> wsl.exe bash -lc "cd '/mnt/c/.../cpp' && ./cpp_search"
```

この経路で WSL 側が不安定な場合、次のようなエラーが出ることがあります。

```text
WSL ERROR: UtilBindVsockAnyPort:307: socket failed 1
```

回避策:

```text
set RUTO_SEARCH_BACKEND=python
```

または Windows ネイティブの `cpp_search.exe` を用意して指定してください。

```text
set RUTO_CPP_SEARCH_PATH=C:\path\to\cpp_search.exe
```
