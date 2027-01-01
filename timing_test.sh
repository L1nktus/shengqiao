#!/bin/bash
set -eu
xcrun clang -O2 -Wall -Wextra -Werror timing.c timing_test.c -o build/timing-test
python3 timing_test.py
