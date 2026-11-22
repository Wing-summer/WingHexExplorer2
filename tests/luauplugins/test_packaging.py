# Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only
"""The production package collector is exercised by scriptproject/test_host.py.
宿主打包服务回归见 scriptproject/test_host.py。
"""
from pathlib import Path
import runpy
if __name__ == '__main__':
    runpy.run_path(str(Path(__file__).resolve().parents[1] / 'scriptproject/test_host.py'), run_name='__main__')
