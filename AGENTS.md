# AGENTS.md

このファイルだけを最初に読む。詳細は必要になった時だけリンク先を開く。

## 入口

- `README.md`: 人間向けの概要とよく使うコマンド
- `docs/testing_environment.md`: テスト環境、WSL/Windows の使い分け

## C++ backend

- `docs/cpp_search_plan.md`: 現在の探索仕様、未実装、次の候補
- `docs/cpp_search_reference.md`: ファイル構成、プロトコル、探索・局面表現の詳細
- `docs/cpp_move_ordering_plan.md`: move ordering の現在仕様
- `docs/cpp_move_ordering_tuning_log.md`: 長い測定ログ。とても長いので基本は書き込みだけ。読むときは後ろの方から必要な分だけ読む。
## 注意

- 標準テスト環境は WSL の `.venv-wsl/`。
- C++ backend は `cpp/cpp_search` または Windows の `cpp/cpp_search.exe` を使う。
- Mate Attraction / PhiOpen 系の root ordering 実験は `old/` に退避済み。標準探索へ戻す前に再検証する。
- 新規ファイル・ロジックや分離したロジックには、人間が読み始めやすい短いコメントを残す。処理の逐語説明ではなく、ファイルの目的、境界、注意点を優先する。
