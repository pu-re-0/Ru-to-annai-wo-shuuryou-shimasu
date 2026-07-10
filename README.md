# Ru-to-annai-wo-shuuryou-shimasu

自作将棋AI。

## 現状

- Python USI engine
- C++ standard search backend
- `SearchBackend` USI option で Python / C++ を切り替え

## よく使うコマンド

環境診断:

```text
python3 tools/check_test_env.py
```

WSL 側のテスト:

```text
scripts/setup_wsl_venv.sh
scripts/test_wsl.sh
```

C++ backend:

```text
cd cpp
make
printf 'position startpos\ngo depth 3\nquit\n' | ./cpp_search
```

ベンチ:

```text
.venv-wsl/bin/python tools/benchmark_cpp_nodes.py --depth 6 --warmups 1 --repeats 5
```

## ドキュメント

- `AGENTS.md`: エージェント向けの短い目次
- `docs/cpp_search_plan.md`: C++探索の現状と次の候補
- `docs/detail/cpp_search_reference.md`: C++探索実装の詳細リファレンス
- `docs/detail/cpp_search_cost_investigation.md`: C++探索部のコスト調査メモ
- `docs/cpp_move_ordering_plan.md`: move ordering の現状サマリ
- `docs/detail/cpp_move_ordering_tuning_log2.md`: move ordering / TT / movegen の測定ログ
- `docs/testing_environment.md`: Windows / WSL テスト環境
