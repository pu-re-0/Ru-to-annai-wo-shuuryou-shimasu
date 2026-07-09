# C++ backend layout

`cpp/` 直下はビルド入口だけを置き、実装は責務ごとにサブディレクトリへ分ける。

- `main.cpp`: USI風プロトコルの入口。
- `Makefile`: `cpp_search` の単純な g++ ビルド定義。
- `position/`: 局面、駒、手、合法手生成、攻撃判定、SFEN/USI入出力。
- `search/`: 探索器、move ordering、静止探索、王周辺安定度評価、置換表。
- `profile/`: 探索プロファイルのカウンタと debug 出力。

実行ファイル `cpp_search` / `cpp_search.exe` は互換性のため `cpp/` 直下に生成する。
