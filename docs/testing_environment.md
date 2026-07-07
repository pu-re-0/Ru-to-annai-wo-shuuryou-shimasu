# Testing Environment

このプロジェクトは Python 側が `cshogi` に依存し、C++ 側は `g++` / `make` に依存します。
Windows Python と WSL Python を混ぜると、`wsl.exe` 経由の C++ backend 起動で vsock 系エラーが出ることがあるため、テスト環境は WSL 側へ寄せます。

## 推奨構成

WSL 側:

- `.venv-wsl/`
- C++ backend 開発、Python adapter、USI protocol、全体 unittest の確認用
- 初回構築: `scripts/setup_wsl_venv.sh`
- 実行コマンド: `scripts/test_wsl.sh`

`.venv/` が残っていても、テスト標準には使いません。WSL シェルから `.venv/Scripts/python.exe` を直接起動しないでください。

## 環境診断

```text
python3 tools/check_test_env.py
.venv-wsl/bin/python tools/check_test_env.py
```

確認する項目:

- 実行中の Python
- `cshogi` / `numpy`
- `g++` / `make`
- `cpp/cpp_search` / `cpp/cpp_search.exe`

## WSL 環境の初回構築

```text
scripts/setup_wsl_venv.sh
scripts/test_wsl.sh
```

`scripts/setup_wsl_venv.sh` はネットワーク経由で `requirements.txt` をインストールします。

WSL から Windows venv を直接呼んで次のエラーが出る場合、その環境では Windows 側テストを WSL 経由で実行しないでください。

```text
WSL ERROR: UtilBindVsockAnyPort:307: socket failed 1
```

## 使い分け

軽い C++ 確認:

```text
python3 -m unittest tests.test_cpp_search_protocol
```

C++ビルドと最小USI確認:

```text
make -C cpp
printf 'usi\nisready\nposition startpos\ngo depth 1\nquit\n' | cpp/cpp_search
```

全体確認:

```text
scripts/test_wsl.sh
```

`python3 -m unittest discover -s tests` を直接実行する場合も、`cshogi` / `numpy` が必要です。
依存が無い環境では Python adapter や `main.py` 経路のテストが import error で失敗します。

Windows 側で `SearchBackend cpp` を使う場合、`cpp/cpp_search.exe` が無いと `wsl.exe` 経由で `cpp/cpp_search` を起動します。
WSL が不安定な場合は、対局時だけ次のどちらかに寄せてください。

```text
set RUTO_SEARCH_BACKEND=python
```

または:

```text
set RUTO_CPP_SEARCH_PATH=C:\path\to\cpp_search.exe
```
