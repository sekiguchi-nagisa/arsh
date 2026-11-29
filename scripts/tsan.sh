#!/bin/sh

CC=$1
if [ -z "$CC" ]; then
  CC=/usr/bin/clang++
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd -P)"
ROOT=$SCRIPT_DIR/..

mkdir -p build-tsan/app
cd build-tsan || exit 1
cmake "$ROOT" -G Ninja \
            -DCMAKE_CXX_COMPILER=$CC \
            -DCMAKE_BUILD_TYPE=debug \
            -DSANITIZER=thread \
            -DCMAKE_INSTALL_PREFIX=./app

ninja && ninja install

ctest -j4
