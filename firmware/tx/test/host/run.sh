#!/bin/sh
# Bygger og kører værtstestene (kræver g++). Kør fra repo-roden eller herfra.
set -e
cd "$(dirname "$0")"
g++ -std=c++17 -O2 -Wall -Wextra -I ../../src -I ../../../common/include \
    test_solver.cpp ../../src/solver.cpp ../../src/processor.cpp -o /tmp/test_solver
/tmp/test_solver
