#!/bin/bash
export PATH=$HOME/pspdev/bin:/usr/bin:/bin
cd "$(dirname "$0")/.."
python3 tools/me_check.py me_work.o --root me_main --root chain_run
python3 tools/stub_check.py MEBENCH.elf
